#include "web_ui.h"

#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>

#include <algorithm>

#include "app_state.h"
#include "config.h"
#include "display.h"
#include "log.h"
#include "mail_monitor.h"
#include "ui.h"
#include "web_page.h"
#include "wifi_manager.h"

namespace {

AsyncWebServer server(80);

struct Session {
  String id;
  uint32_t lastUse = 0;
};
Session sessions[4];
uint8_t loginFails = 0;
uint32_t lockUntil = 0;

// ------------------------------------------------------------------ helpers

bool viaAp(AsyncWebServerRequest* r) { return wifiMgr.isApClient(r->client()->localIP()); }

String cookieSid(AsyncWebServerRequest* r) {
  const AsyncWebHeader* h = r->getHeader("Cookie");
  if (!h) return String();
  String c = h->value();
  int p = c.indexOf("mfsid=");
  if (p < 0) return String();
  int e = c.indexOf(';', p);
  return c.substring(p + 6, e < 0 ? c.length() : e);
}

// Two portals:
//  - Setup hotspot (192.168.4.1): only chooses the home Wi-Fi. Its Wi-Fi password, shown on
//    the device, is the key, so hotspot visitors need no login, but they get nothing else.
//  - Home network (http://mailbox.local): everything else, behind the settings password.

// A logged-in browser on the home network.
bool lanAuthed(AsyncWebServerRequest* r) {
  if (viaAp(r)) return false;
  String sid = cookieSid(r);
  if (sid.length() < 16) return false;
  Guard g;
  for (Session& s : sessions) {
    if (s.id == sid) {
      s.lastUse = millis();
      return true;
    }
  }
  return false;
}

void sendJson(AsyncWebServerRequest* r, JsonDocument& d, int code = 200) {
  String s;
  serializeJson(d, s);
  r->send(code, "application/json", s);
}

void sendOk(AsyncWebServerRequest* r) { r->send(200, "application/json", "{\"ok\":true}"); }

void sendErr(AsyncWebServerRequest* r, int code, const String& m) {
  JsonDocument d;
  d["error"] = m;
  sendJson(r, d, code);
}

String arg(AsyncWebServerRequest* r, const char* n, size_t maxLen = 200) {
  if (!r->hasArg(n)) return String();
  String v = r->arg(n);
  if (v.length() > maxLen) v = v.substring(0, maxLen);
  return v;
}

String argTrim(AsyncWebServerRequest* r, const char* n, size_t maxLen = 200) {
  String v = arg(r, n, maxLen);
  v.trim();
  return v;
}

int argInt(AsyncWebServerRequest* r, const char* n, int def) { return r->hasArg(n) ? r->arg(n).toInt() : def; }

bool argBool(AsyncWebServerRequest* r, const char* n) {
  String v = arg(r, n);
  return v == "1" || v == "true" || v == "on";
}

// Home network only, logged in.
#define REQUIRE_AUTH(r)                                                                         \
  do {                                                                                          \
    if (!lanAuthed(r)) {                                                                        \
      sendErr(r, 401, viaAp(r) ? "The settings are on your home Wi-Fi" : "Please log in");      \
      return;                                                                                   \
    }                                                                                           \
  } while (0)

// Wi-Fi functions: the setup hotspot, or logged in on the home network.
#define REQUIRE_WIFI_ACCESS(r)            \
  do {                                    \
    if (!viaAp(r) && !lanAuthed(r)) {     \
      sendErr(r, 401, "Please log in");   \
      return;                             \
    }                                     \
  } while (0)

// Logs this browser in: a new session and its cookie.
void sendNewSession(AsyncWebServerRequest* r) {
  String sid = randomHex(16);
  {
    Guard g;
    Session* slot = &sessions[0];
    for (Session& s : sessions)
      if (s.lastUse < slot->lastUse) slot = &s;
    slot->id = sid;
    slot->lastUse = millis();
  }
  AsyncWebServerResponse* res = r->beginResponse(200, "application/json", "{\"ok\":true}");
  res->addHeader("Set-Cookie", "mfsid=" + sid + "; Path=/; HttpOnly; SameSite=Strict; Max-Age=2592000");
  r->send(res);
}

void clearSessions() {
  Guard g;
  for (Session& s : sessions) s = Session();
}

const char* presetName(const String& p) {
  if (p == "gmail") return "Gmail";
  if (p == "outlook") return "Outlook";
  if (p == "icloud") return "iCloud";
  if (p == "yahoo") return "Yahoo";
  return "IMAP";
}

String accountLabel(int i) {
  const Account& a = cfg.accounts[i];
  if (a.label.length()) return a.label;
  if (a.msEmail.length()) return a.msEmail;
  if (a.user.length()) return a.user;
  return "Account " + String(i + 1);
}

bool validAccount(int i) { return i >= 0 && i < MAX_ACCOUNTS && cfg.accounts[i].used; }

// ------------------------------------------------------------------ pages and session

void handleState(AsyncWebServerRequest* r) {
  JsonDocument d;
  d["auth"] = lanAuthed(r);
  d["viaAp"] = viaAp(r);
  {
    Guard g;
    d["hasAdmin"] = cfg.hasAdminPassword();
  }
  d["connected"] = wifiMgr.staConnected();
  d["ssid"] = wifiMgr.ssid();
  d["ip"] = wifiMgr.ip().toString();
  d["host"] = DEVICE_HOSTNAME ".local";
  d["apSsid"] = wifiMgr.apSsid();
  d["version"] = FW_VERSION;
  sendJson(r, d);
}

void handleLogin(AsyncWebServerRequest* r) {
  if (viaAp(r)) return sendErr(r, 400, "The settings are on your home Wi-Fi");
  if ((int32_t)(millis() - lockUntil) < 0) return sendErr(r, 429, "Too many attempts. Wait a minute.");
  String pw = arg(r, "password", 64);
  bool ok;
  {
    Guard g;
    if (!cfg.hasAdminPassword()) return sendErr(r, 400, "No password has been set yet.");
    ok = cfg.checkAdminPassword(pw);
  }
  if (!ok) {
    if (++loginFails >= 5) {
      loginFails = 0;
      lockUntil = millis() + 60000;
    }
    return sendErr(r, 403, "Wrong password");
  }
  loginFails = 0;
  sendNewSession(r);
}

void handleLogout(AsyncWebServerRequest* r) {
  String sid = cookieSid(r);
  {
    Guard g;
    for (Session& s : sessions)
      if (sid.length() && s.id == sid) s = Session();
  }
  AsyncWebServerResponse* res = r->beginResponse(200, "application/json", "{\"ok\":true}");
  res->addHeader("Set-Cookie", "mfsid=; Path=/; Max-Age=0");
  r->send(res);
}

// ------------------------------------------------------------------ status

void handleStatus(AsyncWebServerRequest* r) {
  REQUIRE_AUTH(r);
  JsonDocument d;
  {
    Guard g;
    int count = 0;
    JsonArray accts = d["accounts"].to<JsonArray>();
    for (int i = 0; i < MAX_ACCOUNTS; i++) {
      const Account& a = cfg.accounts[i];
      if (!a.used) continue;
      count++;
      const AccountStatus& st = app.status[i];
      JsonObject o = accts.add<JsonObject>();
      o["i"] = i;
      o["label"] = accountLabel(i);
      o["ok"] = st.ok && a.enabled;
      o["checked"] = st.checked;
      String text = st.text;
      if (!a.enabled) text = "Disabled";
      else if (!text.length() && a.type == AcctType::Microsoft && !cfg.hasToken(i)) text = "Not signed in yet";
      else if (!text.length()) text = "Waiting for the first check";
      o["text"] = text;
      if (st.checked) o["ago"] = (millis() - st.lastCheckMs) / 1000;
    }
    d["accountCount"] = count;

    std::vector<PendingMail> p = app.pending;
    std::sort(p.begin(), p.end(), [](const PendingMail& x, const PendingMail& y) { return x.seq > y.seq; });
    JsonArray pend = d["pending"].to<JsonArray>();
    for (const PendingMail& m : p) {
      JsonObject o = pend.add<JsonObject>();
      o["from"] = m.from;
      o["subject"] = m.subject;
      o["account"] = accountLabel(m.acct);
    }
    d["flagUp"] = !p.empty();
  }
  JsonObject w = d["wifi"].to<JsonObject>();
  w["connected"] = wifiMgr.staConnected();
  w["ssid"] = wifiMgr.ssid();
  w["ip"] = wifiMgr.ip().toString();
  w["rssi"] = wifiMgr.rssi();
  w["ap"] = wifiMgr.apActive();
  w["apSsid"] = wifiMgr.apSsid();
  JsonObject dev = d["device"].to<JsonObject>();
  dev["version"] = FW_VERSION;
  dev["uptime"] = millis() / 1000;
  dev["heap"] = ESP.getFreeHeap();
  dev["minHeap"] = ESP.getMinFreeHeap();
  dev["screen"] = display.present();
  sendJson(r, d);
}

// ------------------------------------------------------------------ Wi-Fi

void handleWifiScan(AsyncWebServerRequest* r) {
  REQUIRE_WIFI_ACCESS(r);
  wifiMgr.requestScan();
  JsonDocument d;
  d["scanning"] = wifiMgr.scanning();
  JsonArray arr = d["networks"].to<JsonArray>();
  for (const ScanEntry& e : wifiMgr.scanResults()) {
    JsonObject o = arr.add<JsonObject>();
    o["ssid"] = e.ssid;
    o["rssi"] = e.rssi;
    o["secure"] = e.secure;
  }
  sendJson(r, d);
}

bool validWifi(AsyncWebServerRequest* r, String& ssid, String& pass) {
  ssid = arg(r, "ssid", 64);
  pass = arg(r, "pass", 128);
  if (ssid.length() == 0 || ssid.length() > 32) {
    sendErr(r, 400, "The network name must be 1 to 32 characters.");
    return false;
  }
  if (pass.length() > 0 && (pass.length() < 8 || pass.length() > 63)) {
    sendErr(r, 400, "Wi-Fi passwords are 8 to 63 characters.");
    return false;
  }
  return true;
}

// Hotspot only: switching networks from the home network would cut off the page doing it.
void handleWifiConnect(AsyncWebServerRequest* r) {
  if (!viaAp(r))
    return sendErr(r, 400, "Switching networks only works from the setup hotspot. Use Save instead.");
  String ssid, pass;
  if (!validWifi(r, ssid, pass)) return;
  wifiMgr.requestTest(ssid, pass);
  sendOk(r);
}

void handleWifiTest(AsyncWebServerRequest* r) {
  REQUIRE_WIFI_ACCESS(r);
  String msg, ip;
  WifiTest t = wifiMgr.testState(&msg, &ip);
  JsonDocument d;
  d["state"] = t == WifiTest::Connecting ? "connecting"
               : t == WifiTest::Connected ? "connected"
               : t == WifiTest::Failed    ? "failed"
                                          : "idle";
  d["msg"] = msg;
  d["ip"] = ip;
  sendJson(r, d);
}

void handleWifiList(AsyncWebServerRequest* r) {
  REQUIRE_WIFI_ACCESS(r);
  JsonDocument d;
  JsonArray arr = d["networks"].to<JsonArray>();
  {
    Guard g;
    for (const WifiNet& n : cfg.settings.wifi) arr.add<JsonObject>()["ssid"] = n.ssid;
  }
  d["max"] = MAX_WIFI;
  sendJson(r, d);
}

void handleWifiAdd(AsyncWebServerRequest* r) {
  REQUIRE_AUTH(r);
  String ssid, pass;
  if (!validWifi(r, ssid, pass)) return;
  Guard g;
  auto& list = cfg.settings.wifi;
  auto it = std::find_if(list.begin(), list.end(), [&](const WifiNet& n) { return n.ssid == ssid; });
  if (it != list.end()) {
    it->pass = pass;
  } else {
    if (list.size() >= (size_t)MAX_WIFI) return sendErr(r, 400, "Already 3 networks saved. Remove one first.");
    list.push_back({ssid, pass});
  }
  cfg.saveSettings();
  sendOk(r);
}

void handleWifiRemove(AsyncWebServerRequest* r) {
  REQUIRE_AUTH(r);
  int i = argInt(r, "i", -1);
  Guard g;
  auto& list = cfg.settings.wifi;
  if (i < 0 || i >= (int)list.size()) return sendErr(r, 404, "Not found");
  list.erase(list.begin() + i);
  cfg.saveSettings();
  sendOk(r);
}

void handleWifiUp(AsyncWebServerRequest* r) {
  REQUIRE_AUTH(r);
  int i = argInt(r, "i", -1);
  Guard g;
  auto& list = cfg.settings.wifi;
  if (i < 1 || i >= (int)list.size()) return sendErr(r, 404, "Not found");
  std::swap(list[i], list[i - 1]);
  cfg.saveSettings();
  sendOk(r);
}

// ------------------------------------------------------------------ setup and settings

// Sets the settings password. The first one is created by whoever opens the settings page on
// the home network first, and that browser is logged in. After that, changing it needs a login.
void handleAdmin(AsyncWebServerRequest* r) {
  if (viaAp(r)) return sendErr(r, 400, "The settings are on your home Wi-Fi");
  String pw = arg(r, "password", 100);
  if (pw.length() < 6 || pw.length() > 64) return sendErr(r, 400, "Use 6 to 64 characters.");
  bool first;
  {
    Guard g;  // check and set in one step, so two first visitors can't both claim it
    first = !cfg.hasAdminPassword();
    if (!first && !lanAuthed(r)) return sendErr(r, 401, "Please log in");
    cfg.setAdminPassword(pw);
  }
  LOGI("web", "settings password %s", first ? "created" : "changed");
  if (first) return sendNewSession(r);
  sendOk(r);
}

// Hotspot only: "forgot the settings password". Someone on the hotspot has the device in
// reach (its hotspot password is on its screen), the same trust as the reset button.
void handleAdminClear(AsyncWebServerRequest* r) {
  if (!viaAp(r)) return sendErr(r, 403, "This only works from the setup hotspot.");
  cfg.clearAdminPassword();
  clearSessions();
  LOGI("web", "settings password cleared from the hotspot");
  sendOk(r);
}

void handleSettingsGet(AsyncWebServerRequest* r) {
  REQUIRE_AUTH(r);
  JsonDocument d;
  {
    Guard g;
    const Settings& s = cfg.settings;
    d["pollSec"] = s.pollSec;
    d["servoDown"] = s.servoDown;
    d["servoUp"] = s.servoUp;
    d["brightness"] = s.brightness;
    d["msClientId"] = s.msClientId;
    d["msTenant"] = s.msTenant;
  }
  sendJson(r, d);
}

String cleanTenant(const String& t) {
  if (t == "consumers" || t == "organizations") return t;
  // A tenant ID (GUID) or domain is also allowed.
  if (t.length() > 3 && t.length() < 64 && t.indexOf('/') < 0 && t.indexOf(' ') < 0 && t != "common") return t;
  return "common";
}

void handleSettingsPost(AsyncWebServerRequest* r) {
  REQUIRE_AUTH(r);
  {
    Guard g;
    Settings& s = cfg.settings;
    if (r->hasArg("pollSec")) s.pollSec = constrain(argInt(r, "pollSec", 60), 30, 600);
    if (r->hasArg("servoDown")) s.servoDown = constrain(argInt(r, "servoDown", 0), 0, 180);
    if (r->hasArg("servoUp")) s.servoUp = constrain(argInt(r, "servoUp", 90), 0, 180);
    if (r->hasArg("brightness")) s.brightness = constrain(argInt(r, "brightness", 200), 1, 255);
    if (r->hasArg("msClientId")) s.msClientId = argTrim(r, "msClientId", 64);
    if (r->hasArg("msTenant")) s.msTenant = cleanTenant(argTrim(r, "msTenant", 64));
    cfg.saveSettings();
  }
  sendOk(r);
}

void handleServo(AsyncWebServerRequest* r) {
  REQUIRE_AUTH(r);
  uiServoTest(constrain(argInt(r, "angle", 90), 0, 180));
  sendOk(r);
}

// ------------------------------------------------------------------ accounts

void handleAccounts(AsyncWebServerRequest* r) {
  REQUIRE_AUTH(r);
  JsonDocument d;
  {
    Guard g;
    JsonArray arr = d["accounts"].to<JsonArray>();
    for (int i = 0; i < MAX_ACCOUNTS; i++) {
      const Account& a = cfg.accounts[i];
      if (!a.used) continue;
      JsonObject o = arr.add<JsonObject>();
      o["i"] = i;
      o["preset"] = a.preset;
      o["provider"] = presetName(a.preset);
      o["type"] = a.type == AcctType::Microsoft ? "ms" : "imap";
      o["label"] = a.label;
      o["host"] = a.host;
      o["port"] = a.port;
      o["ssl"] = a.ssl;
      o["user"] = a.user;
      o["hasPass"] = a.pass.length() > 0;  // the password itself never leaves the device
      o["enabled"] = a.enabled;
      o["primaryOnly"] = a.primaryOnly;
      o["ignoreNewsletters"] = a.ignoreNewsletters;
      o["ignoreSenders"] = a.ignoreSenders;
      o["alwaysSenders"] = a.alwaysSenders;
      o["msEmail"] = a.msEmail;
      o["signedIn"] = a.type == AcctType::Microsoft && cfg.hasToken(i);
    }
    d["max"] = MAX_ACCOUNTS;
    d["msClientId"] = cfg.settings.msClientId;
    d["msTenant"] = cfg.settings.msTenant;
  }
  sendJson(r, d);
}

struct PresetInfo {
  const char* id;
  const char* host;
};
const PresetInfo kPresets[] = {
    {"gmail", "imap.gmail.com"},
    {"icloud", "imap.mail.me.com"},
    {"yahoo", "imap.mail.yahoo.com"},
    {"outlook", ""},
    {"custom", ""},
};

void handleAccountSave(AsyncWebServerRequest* r) {
  REQUIRE_AUTH(r);
  const String preset = arg(r, "preset", 20);
  const PresetInfo* pi = nullptr;
  for (const PresetInfo& p : kPresets)
    if (preset == p.id) pi = &p;
  if (!pi) return sendErr(r, 400, "Unknown provider");

  Guard g;
  int i = argInt(r, "i", -1);
  if (i < 0) {
    for (int k = 0; k < MAX_ACCOUNTS && i < 0; k++)
      if (!cfg.accounts[k].used) i = k;
    if (i < 0) return sendErr(r, 400, "All account slots are in use.");
  } else if (!validAccount(i)) {
    return sendErr(r, 404, "Account not found");
  }

  const Account old = cfg.accounts[i];
  Account a = old;
  a.used = true;
  a.preset = preset;
  a.type = preset == "outlook" ? AcctType::Microsoft : AcctType::Imap;
  a.label = argTrim(r, "label", 40);
  a.enabled = argBool(r, "enabled");
  a.primaryOnly = argBool(r, "primaryOnly");
  a.ignoreNewsletters = argBool(r, "ignoreNewsletters");
  a.ignoreSenders = argTrim(r, "ignoreSenders", 400);
  a.alwaysSenders = argTrim(r, "alwaysSenders", 400);

  if (a.type == AcctType::Imap) {
    if (preset == "custom") {
      a.host = argTrim(r, "host", 100);
      a.port = constrain(argInt(r, "port", 993), 1, 65535);
      a.ssl = argBool(r, "ssl");
    } else {
      a.host = pi->host;
      a.port = 993;
      a.ssl = true;
    }
    a.user = argTrim(r, "user", 100);
    String pw = arg(r, "pass", 128);
    if (pw.length()) a.pass = pw;
    if (old.type != AcctType::Imap && !pw.length()) a.pass = "";
    a.msEmail = "";
    if (!a.host.length()) return sendErr(r, 400, "Enter the IMAP server.");
    if (!a.user.length()) return sendErr(r, 400, "Enter the email address or username.");
    if (!a.pass.length()) return sendErr(r, 400, "Enter the app password.");
  } else {
    a.host = "";
    a.user = "";
    a.pass = "";
    String cid = argTrim(r, "msClientId", 64);
    if (cid.length()) cfg.settings.msClientId = cid;
    if (r->hasArg("msTenant")) cfg.settings.msTenant = cleanTenant(argTrim(r, "msTenant", 64));
    cfg.saveSettings();
  }

  // A different mailbox starts from scratch: new baseline, nothing pending.
  const bool mailboxChanged = !old.used || old.type != a.type || old.host != a.host || old.port != a.port ||
                              old.user != a.user || old.ssl != a.ssl;
  cfg.accounts[i] = a;
  cfg.saveAccount(i);
  if (old.used && old.type == AcctType::Microsoft && a.type != AcctType::Microsoft) cfg.clearToken(i);
  if (mailboxChanged) {
    cfg.resetTracking(i);
    app.clearAccount(i);
    app.status[i] = AccountStatus();
  } else {
    app.status[i].authError = false;
    app.status[i].failStreak = 0;
  }
  monitorSend(MonCmd::CheckNow);
  LOGI("web", "account %d saved (%s)", i, presetName(preset));

  JsonDocument d;
  d["ok"] = true;
  d["i"] = i;
  sendJson(r, d);
}

void handleAccountDelete(AsyncWebServerRequest* r) {
  REQUIRE_AUTH(r);
  int i = argInt(r, "i", -1);
  Guard g;
  if (!validAccount(i)) return sendErr(r, 404, "Account not found");
  cfg.deleteAccount(i);
  app.clearAccount(i);
  app.status[i] = AccountStatus();
  app.test[i] = TestResult();
  if (app.ms.acct == i) app.ms = MsFlow();
  LOGI("web", "account %d deleted", i);
  sendOk(r);
}

void handleAccountTestStart(AsyncWebServerRequest* r) {
  REQUIRE_AUTH(r);
  int i = argInt(r, "i", -1);
  {
    Guard g;
    if (!validAccount(i)) return sendErr(r, 404, "Save the account first.");
    app.test[i] = TestResult();
    app.test[i].busy = true;
  }
  monitorSend(MonCmd::Test, i);
  sendOk(r);
}

void handleAccountTestResult(AsyncWebServerRequest* r) {
  REQUIRE_AUTH(r);
  int i = argInt(r, "i", -1);
  if (i < 0 || i >= MAX_ACCOUNTS) return sendErr(r, 404, "Account not found");
  JsonDocument d;
  {
    Guard g;
    const TestResult& t = app.test[i];
    d["busy"] = t.busy;
    d["done"] = t.done;
    d["ok"] = t.ok;
    d["msg"] = t.msg;
  }
  sendJson(r, d);
}

void handleMsStart(AsyncWebServerRequest* r) {
  REQUIRE_AUTH(r);
  int i = argInt(r, "i", -1);
  {
    Guard g;
    if (!validAccount(i) || cfg.accounts[i].type != AcctType::Microsoft)
      return sendErr(r, 400, "Save the Outlook account first.");
    if (!cfg.settings.msClientId.length()) return sendErr(r, 400, "Enter the Microsoft app (client) ID first.");
    app.ms = MsFlow();
    app.ms.state = MsState::Starting;
    app.ms.acct = i;
  }
  monitorSend(MonCmd::MsStart, i);
  sendOk(r);
}

void handleMsCancel(AsyncWebServerRequest* r) {
  REQUIRE_AUTH(r);
  monitorSend(MonCmd::MsCancel);
  {
    Guard g;
    app.ms = MsFlow();
  }
  sendOk(r);
}

void handleMsStatus(AsyncWebServerRequest* r) {
  REQUIRE_AUTH(r);
  JsonDocument d;
  {
    Guard g;
    const MsFlow& f = app.ms;
    const char* st = "idle";
    switch (f.state) {
      case MsState::Idle: st = "idle"; break;
      case MsState::Starting: st = "starting"; break;
      case MsState::Waiting: st = "waiting"; break;
      case MsState::Success: st = "success"; break;
      case MsState::Failed: st = "failed"; break;
    }
    d["state"] = st;
    d["acct"] = f.acct;
    d["userCode"] = f.userCode;
    d["uri"] = f.verificationUri;
    d["message"] = f.message;
  }
  sendJson(r, d);
}

// ------------------------------------------------------------------ captive portal

void redirectToPortal(AsyncWebServerRequest* r) { r->redirect("http://192.168.4.1/"); }

void handleNotFound(AsyncWebServerRequest* r) {
  // On the setup hotspot every unknown address leads to the setup page, which is what makes
  // phones pop up the "sign in to network" sheet.
  if (viaAp(r) && r->host() != "192.168.4.1") return redirectToPortal(r);
  r->send(404, "text/plain", "Not found");
}

}  // namespace

void webBegin() {
  // Exact paths only. A plain string would also match everything below it, so
  // "/api/accounts" would answer "/api/accounts/test" and "/api/admin" "/api/admin/clear".
  auto on = [](const char* path, WebRequestMethodComposite method, ArRequestHandlerFunction fn) {
    server.on(AsyncURIMatcher::exact(path), method, fn);
  };

  // Log requests (not the regular polls) so a phone that can't reach the page can be debugged.
  server.addMiddleware([](AsyncWebServerRequest* r, ArMiddlewareNext next) {
    const String& url = r->url();
    if (url != "/api/status" && url != "/api/wifi/test" && url != "/api/ms/status" &&
        url != "/api/wifi/scan" && !url.startsWith("/api/accounts/test")) {
      LOGI("web", "%s http://%s%s from %s via %s", r->methodToString(), r->host().c_str(), url.c_str(),
           r->client()->remoteIP().toString().c_str(), viaAp(r) ? "hotspot" : "home Wi-Fi");
    }
    if (viaAp(r)) wifiMgr.noteApActivity();  // keeps the hotspot on while someone uses it
    next();
  });

  // The same address shows the Wi-Fi page on the hotspot and the settings page at home.
  on("/", HTTP_GET, [](AsyncWebServerRequest* r) {
    const char* page = viaAp(r) ? WIFI_HTML : INDEX_HTML;
    AsyncWebServerResponse* res =
        r->beginResponse(200, "text/html", reinterpret_cast<const uint8_t*>(page), strlen(page));
    res->addHeader("Cache-Control", "no-store");
    r->send(res);
  });
  on("/style.css", HTTP_GET, [](AsyncWebServerRequest* r) {
    AsyncWebServerResponse* res =
        r->beginResponse(200, "text/css", reinterpret_cast<const uint8_t*>(STYLE_CSS), strlen(STYLE_CSS));
    res->addHeader("Cache-Control", "max-age=300");
    r->send(res);
  });

  on("/api/state", HTTP_GET, handleState);
  on("/api/login", HTTP_POST, handleLogin);
  on("/api/logout", HTTP_POST, handleLogout);
  on("/api/status", HTTP_GET, handleStatus);

  on("/api/wifi/scan", HTTP_GET, handleWifiScan);
  on("/api/wifi/connect", HTTP_POST, handleWifiConnect);
  on("/api/wifi/test", HTTP_GET, handleWifiTest);
  on("/api/wifi/list", HTTP_GET, handleWifiList);
  on("/api/wifi/add", HTTP_POST, handleWifiAdd);
  on("/api/wifi/remove", HTTP_POST, handleWifiRemove);
  on("/api/wifi/up", HTTP_POST, handleWifiUp);

  on("/api/admin", HTTP_POST, handleAdmin);
  on("/api/admin/clear", HTTP_POST, handleAdminClear);
  on("/api/settings", HTTP_GET, handleSettingsGet);
  on("/api/settings", HTTP_POST, handleSettingsPost);
  on("/api/servo", HTTP_POST, handleServo);
  on("/api/ack", HTTP_POST, [](AsyncWebServerRequest* r) {
    REQUIRE_AUTH(r);
    uiRequestAck();
    sendOk(r);
  });
  on("/api/testmail", HTTP_POST, [](AsyncWebServerRequest* r) {
    REQUIRE_AUTH(r);
    app.addTestMail();
    sendOk(r);
  });
  on("/api/reset", HTTP_POST, [](AsyncWebServerRequest* r) {
    REQUIRE_AUTH(r);
    sendOk(r);
    uiRequestReset();
  });

  on("/api/accounts", HTTP_GET, handleAccounts);
  on("/api/accounts/save", HTTP_POST, handleAccountSave);
  on("/api/accounts/delete", HTTP_POST, handleAccountDelete);
  on("/api/accounts/test", HTTP_POST, handleAccountTestStart);
  on("/api/accounts/test", HTTP_GET, handleAccountTestResult);

  on("/api/ms/start", HTTP_POST, handleMsStart);
  on("/api/ms/cancel", HTTP_POST, handleMsCancel);
  on("/api/ms/status", HTTP_GET, handleMsStatus);

  // Operating-system "is there internet?" checks. Redirecting them opens the setup page.
  for (const char* path : {"/generate_204", "/gen_204", "/hotspot-detect.html", "/library/test/success.html",
                           "/connecttest.txt", "/ncsi.txt", "/fwlink", "/redirect", "/canonical.html",
                           "/success.txt"}) {
    on(path, HTTP_ANY, [](AsyncWebServerRequest* r) {
      if (viaAp(r)) return redirectToPortal(r);
      r->send(404, "text/plain", "Not found");
    });
  }
  server.onNotFound(handleNotFound);
  server.begin();
  LOGI("web", "web server started on port 80");
}
