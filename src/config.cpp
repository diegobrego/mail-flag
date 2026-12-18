#include "config.h"

#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_random.h>
#include <mbedtls/sha256.h>

#include <memory>

#include "log.h"

ConfigStore cfg;

static Preferences prefs;
static SemaphoreHandle_t gLock = nullptr;

void lockInit() {
  if (!gLock) gLock = xSemaphoreCreateRecursiveMutex();
}
Guard::Guard() { xSemaphoreTakeRecursive(gLock, portMAX_DELAY); }
Guard::~Guard() { xSemaphoreGiveRecursive(gLock); }

static String key(const char* prefix, int i) { return String(prefix) + i; }

String randomHex(size_t bytes) {
  String s;
  s.reserve(bytes * 2);
  for (size_t i = 0; i < bytes; i++) {
    char b[3];
    snprintf(b, sizeof(b), "%02x", (unsigned)(esp_random() & 0xFF));
    s += b;
  }
  return s;
}

static String randomDigits(int n) {
  String s;
  for (int i = 0; i < n; i++) s += char('0' + esp_random() % 10);
  return s;
}

static String sha256Hex(const String& in) {
  uint8_t out[32];
  mbedtls_sha256(reinterpret_cast<const unsigned char*>(in.c_str()), in.length(), out, 0);
  String hex;
  hex.reserve(64);
  for (uint8_t b : out) {
    char h[3];
    snprintf(h, sizeof(h), "%02x", b);
    hex += h;
  }
  return hex;
}

// ---------------------------------------------------------------- load

static void loadSettings(Settings& s) {
  String js = prefs.getString("settings", "");
  if (!js.length()) return;
  JsonDocument d;
  if (deserializeJson(d, js)) {
    LOGE("cfg", "settings are corrupt, using defaults");
    return;
  }
  s.adminHash = d["admin"] | "";
  s.apPass = d["ap"] | "";
  s.pollSec = d["poll"] | 60;
  s.servoDown = d["sd"] | 0;
  s.servoUp = d["su"] | 90;
  s.brightness = d["br"] | 200;
  s.msClientId = d["cid"] | "";
  s.msTenant = d["ten"] | "common";
  s.wifi.clear();
  for (JsonObject w : d["wifi"].as<JsonArray>()) {
    WifiNet n;
    n.ssid = w["s"] | "";
    n.pass = w["p"] | "";
    if (n.ssid.length()) s.wifi.push_back(n);
  }
}

static void loadAccount(int i, Account& a) {
  String k = key("acc", i);
  if (!prefs.isKey(k.c_str())) return;
  JsonDocument d;
  if (deserializeJson(d, prefs.getString(k.c_str(), ""))) return;
  a.used = true;
  a.enabled = d["en"] | true;
  a.type = static_cast<AcctType>(d["t"] | 0);
  a.label = d["l"] | "";
  a.preset = d["pr"] | "custom";
  a.host = d["h"] | "";
  a.port = d["po"] | 993;
  a.ssl = d["ssl"] | true;
  a.user = d["u"] | "";
  a.pass = d["pw"] | "";
  a.primaryOnly = d["prim"] | true;
  a.ignoreNewsletters = d["nl"] | true;
  a.ignoreSenders = d["ign"] | "";
  a.alwaysSenders = d["alw"] | "";
  a.msEmail = d["me"] | "";
}

static void loadTracking(int i, Tracking& t) {
  String k = key("trk", i);
  if (!prefs.isKey(k.c_str())) return;
  JsonDocument d;
  if (deserializeJson(d, prefs.getString(k.c_str(), ""))) return;
  t.uidValidity = d["uv"] | 0u;
  t.lastUid = d["lu"] | 0u;
  t.baselined = d["b"] | false;
  t.msBaseline = d["mb"] | "";
}

void ConfigStore::begin() {
  Guard g;
  prefs.begin("mailflag", false);
  loadSettings(settings);
  if (settings.apPass.length() != 8) {
    settings.apPass = randomDigits(8);
    saveSettings();
  }
  if (settings.pollSec < 30 || settings.pollSec > 600) settings.pollSec = 60;
  for (int i = 0; i < MAX_ACCOUNTS; i++) {
    loadAccount(i, accounts[i]);
    loadTracking(i, tracking[i]);
  }
  LOGI("cfg", "loaded: %u wifi network(s), settings password %s", (unsigned)settings.wifi.size(),
       hasAdminPassword() ? "set" : "not set");
}

// ---------------------------------------------------------------- save

void ConfigStore::saveSettings() {
  Guard g;
  JsonDocument d;
  d["admin"] = settings.adminHash;
  d["ap"] = settings.apPass;
  d["poll"] = settings.pollSec;
  d["sd"] = settings.servoDown;
  d["su"] = settings.servoUp;
  d["br"] = settings.brightness;
  d["cid"] = settings.msClientId;
  d["ten"] = settings.msTenant;
  JsonArray w = d["wifi"].to<JsonArray>();
  for (const WifiNet& n : settings.wifi) {
    JsonObject o = w.add<JsonObject>();
    o["s"] = n.ssid;
    o["p"] = n.pass;
  }
  String s;
  serializeJson(d, s);
  prefs.putString("settings", s);
}

void ConfigStore::saveAccount(int i) {
  Guard g;
  const Account& a = accounts[i];
  String k = key("acc", i);
  if (!a.used) {
    if (prefs.isKey(k.c_str())) prefs.remove(k.c_str());
    return;
  }
  JsonDocument d;
  d["en"] = a.enabled;
  d["t"] = static_cast<int>(a.type);
  d["l"] = a.label;
  d["pr"] = a.preset;
  d["h"] = a.host;
  d["po"] = a.port;
  d["ssl"] = a.ssl;
  d["u"] = a.user;
  d["pw"] = a.pass;
  d["prim"] = a.primaryOnly;
  d["nl"] = a.ignoreNewsletters;
  d["ign"] = a.ignoreSenders;
  d["alw"] = a.alwaysSenders;
  d["me"] = a.msEmail;
  String s;
  serializeJson(d, s);
  prefs.putString(k.c_str(), s);
  generation[i]++;
}

void ConfigStore::deleteAccount(int i) {
  Guard g;
  accounts[i] = Account();
  tracking[i] = Tracking();
  for (const char* p : {"acc", "trk", "tok"}) {
    String k = key(p, i);
    if (prefs.isKey(k.c_str())) prefs.remove(k.c_str());
  }
  generation[i]++;
}

void ConfigStore::saveTracking(int i) {
  Guard g;
  const Tracking& t = tracking[i];
  JsonDocument d;
  d["uv"] = t.uidValidity;
  d["lu"] = t.lastUid;
  d["b"] = t.baselined;
  d["mb"] = t.msBaseline;
  String s;
  serializeJson(d, s);
  prefs.putString(key("trk", i).c_str(), s);
}

void ConfigStore::resetTracking(int i) {
  Guard g;
  tracking[i] = Tracking();
  saveTracking(i);
  generation[i]++;
}

// ---------------------------------------------------------------- tokens and blobs
// Refresh tokens can be a few KB, more than an NVS string allows, so they are stored as blobs.

static String loadBlob(const String& k) {
  if (!prefs.isKey(k.c_str())) return String();
  size_t n = prefs.getBytesLength(k.c_str());
  if (n == 0) return String();
  std::unique_ptr<char[]> buf(new char[n + 1]);
  prefs.getBytes(k.c_str(), buf.get(), n);
  buf[n] = 0;
  return String(buf.get());
}

static void saveBlob(const String& k, const String& v) {
  if (!v.length()) {
    if (prefs.isKey(k.c_str())) prefs.remove(k.c_str());
    return;
  }
  prefs.putBytes(k.c_str(), v.c_str(), v.length());
}

String ConfigStore::loadToken(int i) {
  Guard g;
  return loadBlob(key("tok", i));
}
void ConfigStore::saveToken(int i, const String& token) {
  Guard g;
  saveBlob(key("tok", i), token);
}
void ConfigStore::clearToken(int i) {
  Guard g;
  saveBlob(key("tok", i), String());
}
bool ConfigStore::hasToken(int i) {
  Guard g;
  return prefs.isKey(key("tok", i).c_str());
}

String ConfigStore::loadPendingJson() {
  Guard g;
  return loadBlob("pend");
}
void ConfigStore::savePendingJson(const String& json) {
  Guard g;
  saveBlob("pend", json);
}

// ---------------------------------------------------------------- admin password

void ConfigStore::setAdminPassword(const String& pw) {
  Guard g;
  String salt = randomHex(8);
  settings.adminHash = salt + ":" + sha256Hex(salt + pw);
  saveSettings();
}

bool ConfigStore::checkAdminPassword(const String& pw) const {
  int c = settings.adminHash.indexOf(':');
  if (c < 0) return false;
  String salt = settings.adminHash.substring(0, c);
  return sha256Hex(salt + pw) == settings.adminHash.substring(c + 1);
}

void ConfigStore::clearAdminPassword() {
  Guard g;
  settings.adminHash = "";
  saveSettings();
}

void ConfigStore::factoryReset() {
  Guard g;
  prefs.clear();
  LOGW("cfg", "factory reset: all settings erased");
}
