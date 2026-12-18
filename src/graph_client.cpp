#include "graph_client.h"

#include <ArduinoJson.h>

#include "log.h"
#include "net_util.h"

namespace graph {

static const char* kBase = "https://graph.microsoft.com/v1.0";
static const int kTop = 25;

static bool call(const String& token, const String& url, HttpResult& r, int& httpCode, String& err) {
  HttpHeaders h = {
      {"Authorization", "Bearer " + token},
      {"Prefer", "IdType=\"ImmutableId\""},  // ids stay the same if a mail is moved
      {"Accept", "application/json"},
  };
  if (!httpGet(url, h, r)) {
    httpCode = 0;
    err = r.error;
    return false;
  }
  httpCode = r.code;
  if (r.code == 200) return true;
  if (r.code == 401) {
    err = "Access token expired";
  } else if (r.code == 429) {
    err = "Microsoft is throttling requests, will retry later";
  } else {
    JsonDocument d;
    String msg;
    if (!deserializeJson(d, r.body)) msg = d["error"]["message"] | "";
    err = "Graph error " + String(r.code) + (msg.length() ? ": " + msg.substring(0, 120) : String());
  }
  return false;
}

bool getMe(const String& token, String& email, int& httpCode, String& err) {
  HttpResult r;
  if (!call(token, String(kBase) + "/me?$select=mail,userPrincipalName", r, httpCode, err)) return false;
  JsonDocument d;
  if (deserializeJson(d, r.body)) {
    err = "Bad JSON from Graph";
    return false;
  }
  email = d["mail"] | "";
  if (!email.length()) email = d["userPrincipalName"] | "";
  return true;
}

bool newestReceived(const String& token, String& received, int& httpCode, String& err) {
  HttpResult r;
  String url = String(kBase) +
               "/me/mailFolders/inbox/messages?$top=1&$select=receivedDateTime&$orderby=" +
               urlEncode("receivedDateTime desc");
  if (!call(token, url, r, httpCode, err)) return false;
  JsonDocument d;
  if (deserializeJson(d, r.body)) {
    err = "Bad JSON from Graph";
    return false;
  }
  received = d["value"][0]["receivedDateTime"] | "";
  return true;
}

bool listUnread(const String& token, const String& since, std::vector<Message>& out, bool& truncated,
                int& httpCode, String& err) {
  out.clear();
  truncated = false;
  // Graph rejects $orderby on a property that isn't also first in $filter ("InefficientFilter"),
  // so receivedDateTime leads the filter.
  String filter = "receivedDateTime ge " + since + " and isRead eq false";
  String url = String(kBase) + "/me/mailFolders/inbox/messages?$filter=" + urlEncode(filter) +
               "&$orderby=" + urlEncode("receivedDateTime desc") +
               "&$select=id,subject,from,receivedDateTime,inferenceClassification&$top=" + String(kTop);
  HttpResult r;
  if (!call(token, url, r, httpCode, err)) return false;

  JsonDocument filterDoc;
  JsonObject item = filterDoc["value"].add<JsonObject>();
  item["id"] = true;
  item["subject"] = true;
  item["receivedDateTime"] = true;
  item["inferenceClassification"] = true;
  item["from"]["emailAddress"]["name"] = true;
  item["from"]["emailAddress"]["address"] = true;
  filterDoc["@odata.nextLink"] = true;

  JsonDocument d;
  if (deserializeJson(d, r.body, DeserializationOption::Filter(filterDoc))) {
    err = "Bad JSON from Graph";
    return false;
  }
  r.body = String();  // free the raw response early
  for (JsonObject m : d["value"].as<JsonArray>()) {
    Message msg;
    msg.id = m["id"] | "";
    msg.subject = m["subject"] | "";
    msg.fromName = m["from"]["emailAddress"]["name"] | "";
    msg.fromAddr = m["from"]["emailAddress"]["address"] | "";
    msg.fromAddr.toLowerCase();
    msg.received = m["receivedDateTime"] | "";
    msg.classification = m["inferenceClassification"] | "";
    if (msg.id.length()) out.push_back(msg);
  }
  truncated = d["@odata.nextLink"].is<const char*>();
  return true;
}

// Finds {"name":"<name>","value":"..."} in Graph's internetMessageHeaders without building a
// JSON tree (some mails have 20+ KB of headers). Names are compared case-insensitively.
static bool findHeader(const String& json, const char* name, String& value) {
  const char* s = json.c_str();
  const size_t nameLen = strlen(name);
  const char* p = s;
  while ((p = strstr(p, "\"name\":\"")) != nullptr) {
    p += 8;
    if (strncasecmp(p, name, nameLen) == 0 && p[nameLen] == '"') {
      const char* v = strstr(p, "\"value\":\"");
      if (!v) return false;
      v += 9;
      value = "";
      while (*v && *v != '"') {
        if (*v == '\\' && v[1]) {
          v++;
          if (*v == 'n' || *v == 'r' || *v == 't') value += ' ';
          else if (*v == 'u') v += 4;  // drop \uXXXX escapes, not needed for filtering
          else value += *v;
        } else {
          value += *v;
        }
        v++;
      }
      return true;
    }
  }
  return false;
}

bool getFilterHeaders(const String& token, const String& id, String& raw, int& httpCode, String& err) {
  HttpResult r;
  String url = String(kBase) + "/me/messages/" + urlEncode(id) + "?$select=internetMessageHeaders";
  if (!call(token, url, r, httpCode, err)) return false;
  raw = "";
  static const char* names[] = {"List-Unsubscribe", "List-Id",     "Precedence",
                                "Auto-Submitted",   "X-Spam-Flag", "X-Spam-Status"};
  for (const char* n : names) {
    String v;
    if (findHeader(r.body, n, v)) raw += String(n) + ": " + v + "\r\n";
  }
  return true;
}

}  // namespace graph
