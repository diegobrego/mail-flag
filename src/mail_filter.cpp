#include "mail_filter.h"

#include <string>

// ---------------------------------------------------------------- headers

String HeaderMap::get(const char* lowerName) const {
  for (const auto& kv : items)
    if (kv.first == lowerName) return kv.second;
  return String();
}

bool HeaderMap::has(const char* lowerName) const {
  for (const auto& kv : items)
    if (kv.first == lowerName) return true;
  return false;
}

HeaderMap parseHeaders(const String& raw) {
  HeaderMap h;
  int pos = 0;
  const int len = raw.length();
  while (pos < len) {
    int nl = raw.indexOf('\n', pos);
    if (nl < 0) nl = len;
    String line = raw.substring(pos, nl);
    pos = nl + 1;
    if (line.endsWith("\r")) line.remove(line.length() - 1);
    if (!line.length()) continue;
    if ((line[0] == ' ' || line[0] == '\t') && !h.items.empty()) {
      // Folded header: continuation of the previous one.
      line.trim();
      h.items.back().second += " ";
      h.items.back().second += line;
      continue;
    }
    int colon = line.indexOf(':');
    if (colon <= 0) continue;
    String name = line.substring(0, colon);
    name.trim();
    name.toLowerCase();
    String value = line.substring(colon + 1);
    value.trim();
    h.items.emplace_back(name, value);
  }
  return h;
}

// ---------------------------------------------------------------- character sets

static void appendUtf8(std::string& out, uint32_t cp) {
  if (cp < 0x80) {
    out += char(cp);
  } else if (cp < 0x800) {
    out += char(0xC0 | (cp >> 6));
    out += char(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += char(0xE0 | (cp >> 12));
    out += char(0x80 | ((cp >> 6) & 0x3F));
    out += char(0x80 | (cp & 0x3F));
  } else {
    out += char(0xF0 | (cp >> 18));
    out += char(0x80 | ((cp >> 12) & 0x3F));
    out += char(0x80 | ((cp >> 6) & 0x3F));
    out += char(0x80 | (cp & 0x3F));
  }
}

// Windows-1252 bytes 0x80-0x9F (the rest of the upper half is identical to Latin-1).
static const uint16_t kCp1252[32] = {
    0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD, 0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178};

static std::string cp1252ToUtf8(const std::string& in) {
  std::string out;
  out.reserve(in.size() + 8);
  for (unsigned char c : in) {
    if (c < 0x80) out += char(c);
    else if (c < 0xA0) appendUtf8(out, kCp1252[c - 0x80]);
    else appendUtf8(out, c);
  }
  return out;
}

// Decodes one UTF-8 code point at s[i]. Returns its length, or 0 if the sequence is invalid.
static int utf8Next(const unsigned char* s, size_t len, size_t i, uint32_t& cp) {
  unsigned char c = s[i];
  if (c < 0x80) {
    cp = c;
    return 1;
  }
  int n = (c >= 0xF0 && c < 0xF8) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC2 && c < 0xE0) ? 2 : 0;
  if (!n || i + n > len) return 0;
  cp = c & (0x7F >> n);
  for (int k = 1; k < n; k++) {
    if ((s[i + k] & 0xC0) != 0x80) return 0;
    cp = (cp << 6) | (s[i + k] & 0x3F);
  }
  return n;
}

static bool isValidUtf8(const std::string& s) {
  const auto* p = reinterpret_cast<const unsigned char*>(s.data());
  for (size_t i = 0; i < s.size();) {
    uint32_t cp;
    int n = utf8Next(p, s.size(), i, cp);
    if (!n) return false;
    i += n;
  }
  return true;
}

String ensureUtf8(const String& s) {
  std::string in(s.c_str(), s.length());
  if (isValidUtf8(in)) return s;
  return String(cp1252ToUtf8(in).c_str());
}

static std::string charsetToUtf8(const std::string& bytes, const String& charset) {
  if (charset.indexOf("utf-8") >= 0 || charset.indexOf("utf8") >= 0) {
    return isValidUtf8(bytes) ? bytes : cp1252ToUtf8(bytes);
  }
  // Latin-1 family, Windows-1252 and ASCII all map through the 1252 table.
  // Unknown charsets: keep valid UTF-8, otherwise best effort.
  if (charset.indexOf("8859") >= 0 || charset.indexOf("1252") >= 0 || charset.indexOf("latin") >= 0 ||
      charset.indexOf("ascii") >= 0 || !isValidUtf8(bytes))
    return cp1252ToUtf8(bytes);
  return bytes;
}

// ---------------------------------------------------------------- RFC 2047

static int b64Value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+' || c == '-') return 62;
  if (c == '/' || c == '_') return 63;
  return -1;
}

static std::string base64Decode(const String& in) {
  std::string out;
  uint32_t buf = 0;
  int bits = 0;
  for (size_t i = 0; i < in.length(); i++) {
    int v = b64Value(in[i]);
    if (v < 0) continue;  // skips '=' padding and whitespace
    buf = (buf << 6) | v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out += char((buf >> bits) & 0xFF);
    }
  }
  return out;
}

static int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

static std::string qDecode(const String& in) {
  std::string out;
  for (size_t i = 0; i < in.length(); i++) {
    char c = in[i];
    if (c == '_') {
      out += ' ';
    } else if (c == '=' && i + 2 < in.length() && hexValue(in[i + 1]) >= 0 && hexValue(in[i + 2]) >= 0) {
      out += char(hexValue(in[i + 1]) * 16 + hexValue(in[i + 2]));
      i += 2;
    } else {
      out += c;
    }
  }
  return out;
}

// Tries to decode an encoded-word starting at s[start] ("=?charset?X?text?=").
static bool decodeWord(const String& s, int start, std::string& out, int& next) {
  int q1 = s.indexOf('?', start + 2);
  if (q1 < 0 || q1 + 2 >= (int)s.length() || s[q1 + 2] != '?') return false;
  char enc = toupper(s[q1 + 1]);
  if (enc != 'B' && enc != 'Q') return false;
  int end = s.indexOf("?=", q1 + 3);
  if (end < 0) return false;
  String charset = s.substring(start + 2, q1);
  int star = charset.indexOf('*');  // RFC 2231 language suffix: utf-8*en
  if (star >= 0) charset = charset.substring(0, star);
  charset.toLowerCase();
  String text = s.substring(q1 + 3, end);
  std::string bytes = enc == 'B' ? base64Decode(text) : qDecode(text);
  out = charsetToUtf8(bytes, charset);
  next = end + 2;
  return true;
}

String decodeMimeWords(const String& s) {
  std::string out;
  std::string pendingSpace;
  bool lastEncoded = false;
  int i = 0;
  const int len = s.length();
  while (i < len) {
    if (s[i] == '=' && i + 1 < len && s[i + 1] == '?') {
      std::string word;
      int next;
      if (decodeWord(s, i, word, next)) {
        // Whitespace between two encoded-words is not part of the text (RFC 2047 6.2).
        if (!lastEncoded) out += pendingSpace;
        pendingSpace.clear();
        out += word;
        lastEncoded = true;
        i = next;
        continue;
      }
    }
    char c = s[i++];
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      pendingSpace += ' ';
      continue;
    }
    out += pendingSpace;
    pendingSpace.clear();
    out += c;
    lastEncoded = false;
  }
  return String(out.c_str());
}

// ---------------------------------------------------------------- From

void splitFrom(const String& rawFrom, String& name, String& address) {
  String s = rawFrom;
  s.trim();
  name = "";
  address = "";
  int lt = s.lastIndexOf('<');
  int gt = s.lastIndexOf('>');
  if (lt >= 0 && gt > lt) {
    address = s.substring(lt + 1, gt);
    name = s.substring(0, lt);
  } else {
    int lp = s.indexOf('(');
    int rp = s.lastIndexOf(')');
    if (lp >= 0 && rp > lp) {
      name = s.substring(lp + 1, rp);
      address = s.substring(0, lp);
    } else {
      address = s;
    }
  }
  name.trim();
  if (name.length() >= 2 && name[0] == '"' && name[name.length() - 1] == '"')
    name = name.substring(1, name.length() - 1);
  name.replace("\\\"", "\"");
  name.replace("\\\\", "\\");
  name = decodeMimeWords(ensureUtf8(name));
  name.trim();
  if (name.length() >= 2 && name[0] == '"' && name[name.length() - 1] == '"')
    name = name.substring(1, name.length() - 1);
  address.trim();
  address.toLowerCase();
}

// ---------------------------------------------------------------- display text

static const char* asciiFor(uint32_t cp) {
  switch (cp) {
    case 0x2018: case 0x2019: case 0x201A: case 0x2032: case 0x2039: case 0x203A: return "'";
    case 0x201C: case 0x201D: case 0x201E: case 0x2033: return "\"";
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015: case 0x2212: return "-";
    case 0x2026: return "...";
    case 0x2022: case 0x2023: case 0x25CF: return "*";
    case 0x20AC: return "EUR";
    case 0x2122: return "TM";
    case 0x0152: return "OE";
    case 0x0153: return "oe";
    case 0x0160: return "S";
    case 0x0161: return "s";
    case 0x017D: return "Z";
    case 0x017E: return "z";
    case 0x0178: return "Y";
    case 0x0192: return "f";
    case 0x02C6: return "^";
    case 0x02DC: return "~";
    default: return nullptr;
  }
}

static bool isInvisibleOrEmoji(uint32_t cp) {
  return (cp >= 0x200B && cp <= 0x200F) || (cp >= 0x2060 && cp <= 0x206F) ||
         (cp >= 0xFE00 && cp <= 0xFE0F) || cp == 0xFEFF || (cp >= 0x2190 && cp <= 0x2BFF) ||
         cp >= 0x1F000;
}

String displayText(const String& utf8, size_t maxChars) {
  std::string out;
  const auto* p = reinterpret_cast<const unsigned char*>(utf8.c_str());
  const size_t len = utf8.length();
  bool space = false;
  size_t chars = 0;
  for (size_t i = 0; i < len && chars < maxChars;) {
    uint32_t cp;
    int n = utf8Next(p, len, i, cp);
    if (!n) {  // invalid byte, skip it
      i++;
      continue;
    }
    i += n;
    if (cp < 0x20 || cp == 0x7F || cp == 0xA0 || cp == 0x3000) {
      space = true;
      continue;
    }
    if (cp == ' ') {
      space = true;
      continue;
    }
    if (isInvisibleOrEmoji(cp)) continue;
    if (space && !out.empty()) {
      out += ' ';
      chars++;
    }
    space = false;
    if (cp < 0x100) {
      appendUtf8(out, cp);  // ASCII and Latin-1: the OLED font has these
    } else if (const char* a = asciiFor(cp)) {
      out += a;
    } else {
      out += '?';
    }
    chars++;
  }
  return String(out.c_str());
}

// ---------------------------------------------------------------- filtering

std::vector<String> senderTokens(const String& list) {
  std::vector<String> out;
  String cur;
  for (size_t i = 0; i <= list.length(); i++) {
    char c = i < list.length() ? list[i] : ',';
    if (c == ',' || c == ';' || c == ' ' || c == '\n' || c == '\r' || c == '\t') {
      cur.trim();
      cur.toLowerCase();
      if (cur.length()) out.push_back(cur);
      cur = "";
    } else {
      cur += c;
    }
  }
  return out;
}

bool senderInList(const String& address, const String& list) {
  if (!address.length() || !list.length()) return false;
  String addr = address;
  addr.toLowerCase();
  for (const String& t : senderTokens(list)) {
    if (t[0] == '@') {
      if (addr.endsWith(t)) return true;
    } else if (t.indexOf('@') >= 0) {
      if (addr == t) return true;
    } else if (addr.endsWith("@" + t) || addr.endsWith("." + t)) {
      return true;
    }
  }
  return false;
}

static bool startsWithNoCase(String v, const char* prefix) {
  v.trim();
  v.toLowerCase();
  return v.startsWith(prefix);
}

Verdict classify(const HeaderMap& h, const String& address, const Account& a) {
  if (senderInList(address, a.alwaysSenders)) return Verdict::Relevant;
  if (senderInList(address, a.ignoreSenders)) return Verdict::IgnoredSender;

  if (startsWithNoCase(h.get("x-spam-flag"), "yes")) return Verdict::Spam;
  if (startsWithNoCase(h.get("x-spam-status"), "yes")) return Verdict::Spam;

  String prec = h.get("precedence");
  prec.trim();
  prec.toLowerCase();
  if (prec == "bulk" || prec == "list" || prec == "junk") return Verdict::Bulk;

  if (h.has("auto-submitted") && !startsWithNoCase(h.get("auto-submitted"), "no")) return Verdict::Bulk;

  if (a.ignoreNewsletters && (h.has("list-unsubscribe") || h.has("list-id"))) return Verdict::Bulk;

  return Verdict::Relevant;
}

const char* verdictName(Verdict v) {
  switch (v) {
    case Verdict::Relevant: return "relevant";
    case Verdict::Spam: return "spam";
    case Verdict::Bulk: return "bulk/newsletter";
    case Verdict::IgnoredSender: return "ignored sender";
  }
  return "?";
}
