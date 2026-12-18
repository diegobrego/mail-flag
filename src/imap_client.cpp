#include "imap_client.h"

#include <esp_task_wdt.h>

#include "log.h"
#include "net_util.h"

ImapClient::~ImapClient() {
  if (client_) client_->stop();
  delete tls_;
  delete plain_;
}

String ImapClient::quote(const String& s) {
  String out = "\"";
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '\r' || c == '\n') continue;
    if (c == '\\' || c == '"') out += '\\';
    out += c;
  }
  out += '"';
  return out;
}

bool ImapClient::connect(const String& host, uint16_t port, bool ssl) {
  if (ssl) {
    tls_ = new WiFiClientSecure();
    tlsSetup(*tls_);
    client_ = tls_;
  } else {
    plain_ = new WiFiClient();
    client_ = plain_;
  }
  if (!client_->connect(host.c_str(), port)) {
    err_ = "Can't connect to " + host + ":" + String(port);
    if (tls_) {
      char buf[96];
      if (tls_->lastError(buf, sizeof(buf)) != 0) err_ += String(" (") + buf + ")";
    }
    return false;
  }
  String line;
  if (!readLine(line)) return false;
  if (!line.startsWith("* OK") && !line.startsWith("* PREAUTH")) {
    err_ = "Unexpected greeting: " + line.substring(0, 60);
    return false;
  }
  if (line.indexOf("[CAPABILITY") >= 0) parseCaps(line);
  return true;
}

int ImapClient::readByte() {
  if (bufPos_ < bufLen_) return buf_[bufPos_++];
  int avail = client_->available();
  if (avail <= 0) return -1;
  int n = client_->read(buf_, avail < (int)sizeof(buf_) ? avail : sizeof(buf_));
  if (n <= 0) return -1;
  bufLen_ = n;
  bufPos_ = 1;
  return buf_[0];
}

bool ImapClient::readLine(String& line) {
  line = "";
  uint32_t last = millis();
  while (true) {
    int c;
    while ((c = readByte()) >= 0) {
      if (c == '\n') {
        if (line.endsWith("\r")) line.remove(line.length() - 1);
        return true;
      }
      if (line.length() < kMaxLine) line += char(c);
      last = millis();
    }
    if (!client_->connected()) {
      err_ = "Connection closed by the server";
      return false;
    }
    if (millis() - last > kTimeoutMs) {
      err_ = "The server stopped answering";
      return false;
    }
    esp_task_wdt_reset();
    delay(5);
  }
}

bool ImapClient::readLiteral(size_t n, String& out) {
  out = "";
  out.reserve(n < kMaxLiteral ? n : kMaxLiteral);
  uint32_t last = millis();
  while (n > 0) {
    int c = readByte();
    if (c >= 0) {
      if (out.length() < kMaxLiteral) out += char(c);
      n--;
      last = millis();
      continue;
    }
    if (!client_->connected()) {
      err_ = "Connection closed by the server";
      return false;
    }
    if (millis() - last > kTimeoutMs) {
      err_ = "The server stopped answering";
      return false;
    }
    esp_task_wdt_reset();
    delay(5);
  }
  return true;
}

void ImapClient::parseCaps(const String& line) {
  int p = line.indexOf("CAPABILITY");
  if (p < 0) return;
  String caps = line.substring(p + 10);
  int end = caps.indexOf(']');
  if (end >= 0) caps = caps.substring(0, end);
  caps.toUpperCase();
  caps_ = " " + caps + " ";
}

bool ImapClient::hasCapability(const char* cap) const {
  return caps_.indexOf(String(" ") + cap + " ") >= 0;
}

// Returns true if `line` ends with an IMAP literal marker like {123}; sets n.
static bool literalSize(const String& line, size_t& n) {
  if (!line.endsWith("}")) return false;
  int lb = line.lastIndexOf('{');
  if (lb < 0) return false;
  for (int i = lb + 1; i < (int)line.length() - 1; i++)
    if (!isdigit((unsigned char)line[i])) return false;
  n = strtoul(line.c_str() + lb + 1, nullptr, 10);
  return true;
}

bool ImapClient::command(const String& cmd, Untagged onUntagged) {
  String tag = "A" + String(++tag_);
  client_->print(tag + " " + cmd + "\r\n");
  String line;
  while (true) {
    if (!readLine(line)) return false;

    if (line.startsWith(tag + " ")) {
      String rest = line.substring(tag.length() + 1);
      if (rest.indexOf("[CAPABILITY") >= 0) parseCaps(rest);
      if (rest.startsWith("OK")) return true;
      err_ = rest.substring(0, 120);  // "NO [AUTHENTICATIONFAILED] Invalid credentials"
      return false;
    }

    // Untagged response, possibly with literals ({n} then n raw bytes, then more of the line).
    String literal;
    size_t n;
    while (literalSize(line, n)) {
      String part, more;
      if (!readLiteral(n, part)) return false;
      literal += part;
      if (!readLine(more)) return false;
      line += more;
    }
    if (line.startsWith("* ")) {
      if (line.startsWith("* CAPABILITY")) parseCaps(line);
      if (onUntagged) onUntagged(line, literal);
    } else if (line.startsWith("+")) {
      err_ = "Unexpected continuation request";
      return false;
    }
  }
}

bool ImapClient::login(const String& user, const String& pass) {
  if (caps_.length() == 0) command("CAPABILITY");
  // The LOGIN line is never logged: it contains the password.
  if (!command("LOGIN " + quote(user) + " " + quote(pass))) {
    authFailed_ = err_.startsWith("NO");
    return false;
  }
  // Servers often advertise more capabilities after login (Gmail adds X-GM-EXT-1).
  if (!hasCapability("X-GM-EXT-1")) command("CAPABILITY");
  return true;
}

bool ImapClient::statusUnseen(const char* mailbox, uint32_t& unseen) {
  unseen = 0;
  bool got = false;
  bool ok = command(String("STATUS ") + quote(mailbox) + " (UNSEEN)", [&](const String& l, const String&) {
    if (!l.startsWith("* STATUS")) return;
    int p = l.lastIndexOf("UNSEEN ");
    if (p >= 0) {
      unseen = strtoul(l.c_str() + p + 7, nullptr, 10);
      got = true;
    }
  });
  return ok && got;
}

bool ImapClient::examine(const char* mailbox, uint32_t& uidValidity, uint32_t& uidNext) {
  uidValidity = 0;
  uidNext = 0;
  return command(String("EXAMINE ") + quote(mailbox), [&](const String& l, const String&) {
    int p = l.indexOf("[UIDVALIDITY ");
    if (p >= 0) uidValidity = strtoul(l.c_str() + p + 13, nullptr, 10);
    p = l.indexOf("[UIDNEXT ");
    if (p >= 0) uidNext = strtoul(l.c_str() + p + 9, nullptr, 10);
  });
}

bool ImapClient::uidSearch(const String& criteria, std::vector<uint32_t>& out) {
  out.clear();
  return command("UID SEARCH " + criteria, [&](const String& l, const String&) {
    if (!l.startsWith("* SEARCH")) return;
    const char* p = l.c_str() + 8;
    while (*p) {
      while (*p == ' ') p++;
      if (isdigit((unsigned char)*p)) {
        char* end;
        out.push_back(strtoul(p, &end, 10));
        p = end;
      } else {
        while (*p && *p != ' ') p++;  // skip things like (MODSEQ 123)
      }
    }
  });
}

bool ImapClient::fetchHeaders(uint32_t uid, const char* fields, String& headers) {
  headers = "";
  return command("UID FETCH " + String(uid) + " (BODY.PEEK[HEADER.FIELDS (" + fields + ")])",
                 [&](const String& l, const String& lit) {
                   if (l.indexOf(" FETCH ") >= 0 && lit.length()) headers = lit;
                 });
}

void ImapClient::logout() {
  if (client_ && client_->connected()) command("LOGOUT");
  if (client_) client_->stop();
}
