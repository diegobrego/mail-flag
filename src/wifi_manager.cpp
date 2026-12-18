#include "wifi_manager.h"

#include <DNSServer.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <esp_wifi.h>

#include <algorithm>

#include "log.h"

WifiManager wifiMgr;

namespace {
DNSServer dns;
const IPAddress kApIp(192, 168, 4, 1);
const IPAddress kApMask(255, 255, 255, 0);
const char* kHostname = DEVICE_HOSTNAME;

// Set from the Wi-Fi event task, read by loop().
volatile bool evGotIp = false;
volatile bool evDisconnected = false;
volatile bool evAssociated = false;
volatile uint8_t evReason = 0;

volatile bool logEvents = false;  // "events" serial command
// Set when the driver says a scan finished. The Arduino library gives up on a scan after
// 6 s (20x the time per channel), but with the hotspot on, an ESP32-S3 takes about 8 s, so
// the library would report an empty list. This flag waits for the real end instead.
volatile bool evScanDone = false;

void onWifiEvent(arduino_event_id_t event, arduino_event_info_t info) {
  switch (event) {
    case ARDUINO_EVENT_WIFI_STA_CONNECTED: evAssociated = true; break;
    case ARDUINO_EVENT_WIFI_STA_GOT_IP: evGotIp = true; break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
      evReason = info.wifi_sta_disconnected.reason;
      evDisconnected = true;
      break;
    // Setup hotspot clients, logged to help when a phone can't reach the setup page.
    case ARDUINO_EVENT_WIFI_AP_STACONNECTED: {
      const uint8_t* m = info.wifi_ap_staconnected.mac;
      LOGI("wifi", "a device joined the hotspot (%02x:%02x:%02x:%02x:%02x:%02x)", m[0], m[1], m[2], m[3], m[4],
           m[5]);
      break;
    }
    case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED: {
      const uint8_t* m = info.wifi_ap_stadisconnected.mac;
      LOGI("wifi", "a device left the hotspot (%02x:%02x:%02x:%02x:%02x:%02x)", m[0], m[1], m[2], m[3], m[4],
           m[5]);
      break;
    }
    case ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED:
      LOGI("wifi", "hotspot gave address %s to a device",
           IPAddress(info.wifi_ap_staipassigned.ip.addr).toString().c_str());
      break;
    case ARDUINO_EVENT_WIFI_SCAN_DONE: evScanDone = true; break;
    default:
      if (logEvents) LOGI("wifi", "event %d", (int)event);
      break;
  }
}

String reasonText(uint8_t r) {
  switch (r) {
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE:
      return "Wrong password";
    case WIFI_REASON_NO_AP_FOUND:
    case 210:  // no AP with compatible security (newer ESP-IDF)
    case 211:
    case 212:
      return "Network not found (is it 2.4 GHz and in range?)";
    case WIFI_REASON_AUTH_EXPIRE:
    case WIFI_REASON_ASSOC_EXPIRE:
    case WIFI_REASON_BEACON_TIMEOUT:
      return "No answer from the router (weak signal?)";
    default:
      return "Could not connect (reason " + String(r) + ")";
  }
}

// Many ESP32-C3 SuperMini boards have a badly tuned antenna: at full power they barely transmit,
// so their hotspot is invisible and they can't join a router. Capping the power fixes those boards.
// Set per board type in platformio.ini (WIFI_TX_POWER). The driver can reset it when the Wi-Fi
// mode changes, so it's applied again after every mode change and connect.
#ifdef WIFI_TX_POWER
constexpr wifi_power_t kTxPower = WIFI_TX_POWER;
#else
constexpr wifi_power_t kTxPower = WIFI_POWER_19_5dBm;
#endif
int8_t txOverride = 0;  // set by the "tx" serial test command; 0 = use kTxPower

void applyTxPower() { WiFi.setTxPower(txOverride ? (wifi_power_t)txOverride : kTxPower); }

bool reached(uint32_t t) { return (int32_t)(millis() - t) >= 0; }

// Milliseconds since t, read fresh. Timestamps here are also set mid-loop and from other tasks,
// so t can be a moment newer than an earlier clock reading; plain "now - t" would then wrap
// around to ~49 days and fire every timeout at once. Negative gaps count as 0.
uint32_t elapsed(uint32_t t) {
  const int32_t d = (int32_t)(millis() - t);
  return d > 0 ? (uint32_t)d : 0;
}
}  // namespace

// ------------------------------------------------------------------ public

void WifiManager::begin() {
  uint64_t mac = ESP.getEfuseMac();
  char ssid[20];
  snprintf(ssid, sizeof(ssid), "MailFlag-%02X%02X", (unsigned)((mac >> 32) & 0xFF),
           (unsigned)((mac >> 40) & 0xFF));
  apSsid_ = ssid;

  WiFi.persistent(false);  // credentials live in our own config, not in the Wi-Fi driver
  WiFi.setAutoReconnect(false);
  WiFi.setHostname(kHostname);
  WiFi.onEvent(onWifiEvent);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(true);
  applyTxPower();
#ifdef WIFI_TX_POWER
  LOGI("wifi", "transmit power capped at %.1f dBm", WiFi.getTxPower() / 4.0f);
#endif

  bool haveNets;
  {
    Guard g;
    haveNets = !cfg.settings.wifi.empty();
  }
  // No home Wi-Fi yet: open the setup hotspot. Its page only chooses the Wi-Fi; everything
  // else is set up on the home network afterwards.
  if (!haveNets) startAp(ApReason::FirstSetup);
  lostSince_ = millis();
  if (haveNets) {
    sta_ = Sta::Waiting;
    nextAttempt_ = millis();
  }
}

void WifiManager::requestScan() {
  if (!scanRunning_ && elapsed(lastScanDone_) > 8000) scanReq_ = true;
}

void WifiManager::requestTest(const String& ssid, const String& pass) {
  {
    Guard g;
    testReqNet_.ssid = ssid;
    testReqNet_.pass = pass;
    testState_ = WifiTest::Connecting;
    testMsg_ = "Connecting...";
    testIp_ = "";
  }
  testReq_ = true;
}

void WifiManager::requestSetupAp() { setupReq_ = true; }
void WifiManager::noteApActivity() { apActivity_ = millis(); }

uint32_t WifiManager::connectedForMs() const { return staUp_ ? elapsed(connectedAt_) : 0; }
uint32_t WifiManager::offlineForMs() const { return staUp_ ? 0 : elapsed(lostSince_); }

String WifiManager::ssid() {
  Guard g;
  return curSsid_;
}

IPAddress WifiManager::ip() {
  Guard g;
  return curIp_;
}

std::vector<ScanEntry> WifiManager::scanResults() {
  Guard g;
  return scan_;
}

WifiTest WifiManager::testState(String* msg, String* ip) {
  Guard g;
  if (msg) *msg = testMsg_;
  if (ip) *ip = testIp_;
  return testState_;
}

bool WifiManager::isApClient(const IPAddress& localIp) const { return apActive() && localIp == kApIp; }

void WifiManager::printInfo() {
  if (apActive()) {
    String pass;
    {
      Guard g;
      pass = cfg.settings.apPass;
    }
    Serial.printf("\n==== Setup hotspot ====\n"
                  "  Wi-Fi network: %s\n"
                  "  Password:      %s\n"
                  "  Then open:     http://%s\n",
                  apSsid_.c_str(), pass.c_str(), kApIp.toString().c_str());
  }
  if (staUp_) {
    Serial.printf("==== Settings page: http://%s.local (or http://%s) ====\n", kHostname,
                  ip().toString().c_str());
  } else if (!apActive()) {
    Serial.println("==== Not connected to Wi-Fi. Hold the button 5 s for the setup hotspot. ====");
  }
}

// ------------------------------------------------------------------ loop

void WifiManager::loop() {
  const uint32_t now = millis();
  if (apActive()) dns.processNextRequest();

  if (setupReq_) {
    setupReq_ = false;
    startAp(ApReason::Manual);
  }
  if (finishAt_ && reached(finishAt_)) {
    finishAt_ = 0;
    if (apActive()) stopAp();
  }
  if (testReq_) {
    testReq_ = false;
    {
      Guard g;
      testNet_ = testReqNet_;
    }
    testing_ = true;
    cand_ = {testNet_};
    candIdx_ = 0;
    if (scanRunning_) {
      WiFi.scanDelete();
      scanRunning_ = false;
    }
    if (sta_ == Sta::Connected) {
      staUp_ = false;
      lostSince_ = now;
    }
    tryNext();
  }
  if (scanReq_ && sta_ != Sta::Connecting && sta_ != Sta::Scanning && !scanRunning_) {
    scanReq_ = false;
    startScan();
  }

  // A scan finished (started by the web page or by the connect cycle).
  if (scanRunning_) {
    if (evScanDone) {
      evScanDone = false;
      collectScan(WiFi.scanComplete());
    } else if (elapsed(scanStarted_) > 20000) {
      collectScan(WIFI_SCAN_FAILED);
    }
  }

  // Wi-Fi events.
  if (evDisconnected) {
    evDisconnected = false;
    uint8_t reason = evReason;
    if (sta_ == Sta::Connecting) {
      if (reason != WIFI_REASON_ASSOC_LEAVE) failAttempt(reasonText(reason));  // 8 = our own disconnect()
    } else if (sta_ == Sta::Connected) {
      onLost();
    }
  }
  if (evGotIp) {
    evGotIp = false;
    if (sta_ == Sta::Connecting) onConnected();
  }

  switch (sta_) {
    case Sta::Idle:
      // Nothing saved yet. Wake up once a network is added from the web page.
      if (elapsed(lastRssi_) > 3000) {
        lastRssi_ = now;
        Guard g;
        if (!cfg.settings.wifi.empty()) {
          sta_ = Sta::Waiting;
          nextAttempt_ = now;
        }
      }
      break;
    case Sta::Waiting:
      if (reached(nextAttempt_) && !scanRunning_) {
        sta_ = Sta::Scanning;
        startScan();
      }
      break;
    case Sta::Scanning:
      if (!scanRunning_) {
        buildCandidates();
        tryNext();
      }
      break;
    case Sta::Connecting:
      if (elapsed(attemptStart_) > 20000)
        failAttempt(evAssociated ? "Connected, but the router gave no IP address (DHCP)" : "Timed out");
      break;
    case Sta::Connected:
      if (!WiFi.isConnected()) onLost();
      else if (elapsed(lastRssi_) > 5000) {
        lastRssi_ = now;
        rssi_ = WiFi.RSSI();
      }
      break;
  }

  apHousekeeping();
}

// ------------------------------------------------------------------ serial tests

void WifiManager::testTxPower(int quarterDbm) {
  txOverride = (int8_t)constrain(quarterDbm, 0, 84);
  applyTxPower();
  printRadio();
}

void WifiManager::testRejoin() {
  if (testing_) return;
  LOGI("wifi", "test: rejoining");
  WiFi.disconnect(false);
  staUp_ = false;
  lostSince_ = millis();
  sta_ = Sta::Waiting;
  backoffMs_ = 5000;
  nextAttempt_ = millis();
}

void WifiManager::testHotspot(bool on) {
  if (on) startAp(ApReason::Manual);
  else if (apActive()) stopAp();
}

void WifiManager::testLogEvents() { logEvents = !logEvents; }

void WifiManager::testScanDirect(bool passive) {
  wifi_scan_config_t sc = {};
  sc.show_hidden = true;
  sc.scan_type = passive ? WIFI_SCAN_TYPE_PASSIVE : WIFI_SCAN_TYPE_ACTIVE;
  if (passive) sc.scan_time.passive = 300;
  else {
    sc.scan_time.active.min = 100;
    sc.scan_time.active.max = 300;
  }
  const uint32_t t = millis();
  esp_err_t e = esp_wifi_scan_start(&sc, true);  // blocks until done
  uint16_t n = 0;
  esp_wifi_scan_get_ap_num(&n);
  Serial.printf("SCANTEST %s err=%d found=%u in %lu ms, psram=%u\n", passive ? "passive" : "active", (int)e, n,
                (unsigned long)(millis() - t), (unsigned)ESP.getPsramSize());
  uint16_t max = n > 20 ? 20 : n;
  wifi_ap_record_t rec[20];
  if (max && esp_wifi_scan_get_ap_records(&max, rec) == ESP_OK)
    for (int i = 0; i < max; i++) Serial.printf("  %4d dBm  ch %2d  %s\n", rec[i].rssi, rec[i].primary, (const char*)rec[i].ssid);
}

void WifiManager::printRadio() {
  Serial.printf("RADIO name=%s.local tx=%.2f sta=%s rssi=%d ch=%d ap=%s\n", kHostname, WiFi.getTxPower() / 4.0f,
                staUp_ ? "up" : "down", staUp_ ? (int)WiFi.RSSI() : 0, (int)WiFi.channel(), apActive() ? "on" : "off");
}

// ------------------------------------------------------------------ station

void WifiManager::startScan() {
  evScanDone = false;
  int r = WiFi.scanNetworks(true, false);
  scanStarted_ = millis();
  scanRunning_ = (r == WIFI_SCAN_RUNNING);
  if (!scanRunning_) collectScan(r);
}

void WifiManager::collectScan(int n) {
  std::vector<ScanEntry> list;
  if (n < 0) LOGW("wifi", "scan failed (%d) after %lu ms", n, (unsigned long)elapsed(scanStarted_));
  else LOGI("wifi", "scan found %d network(s) in %lu ms", n, (unsigned long)elapsed(scanStarted_));
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    LOGI("wifi", "  %4d dBm  ch %2d  %s", (int)WiFi.RSSI(i), (int)WiFi.channel(i), s.length() ? s.c_str() : "(hidden)");
    if (!s.length()) continue;
    int32_t rssi = WiFi.RSSI(i);
    bool secure = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    auto it = std::find_if(list.begin(), list.end(), [&](const ScanEntry& e) { return e.ssid == s; });
    if (it == list.end()) list.push_back({s, rssi, secure});
    else if (rssi > it->rssi) it->rssi = rssi;
  }
  std::sort(list.begin(), list.end(), [](const ScanEntry& a, const ScanEntry& b) { return a.rssi > b.rssi; });
  WiFi.scanDelete();
  {
    Guard g;
    scan_ = list;
  }
  scanRunning_ = false;
  lastScanDone_ = millis();
}

// Known networks that are visible, strongest first, then the rest (they may be hidden).
void WifiManager::buildCandidates() {
  std::vector<WifiNet> known;
  std::vector<ScanEntry> seen;
  {
    Guard g;
    known = cfg.settings.wifi;
    seen = scan_;
  }
  cand_.clear();
  for (const ScanEntry& e : seen)
    for (const WifiNet& k : known)
      if (k.ssid == e.ssid) cand_.push_back(k);
  for (const WifiNet& k : known) {
    bool in = std::any_of(cand_.begin(), cand_.end(), [&](const WifiNet& c) { return c.ssid == k.ssid; });
    if (!in) cand_.push_back(k);
  }
  candIdx_ = 0;
}

void WifiManager::tryNext() {
  if (candIdx_ >= cand_.size()) {
    // Everything failed: wait and start over. Slow down while a phone is on the hotspot,
    // because every attempt makes the hotspot hop channels.
    bool phoneOnAp = apActive() && WiFi.softAPgetStationNum() > 0;
    uint32_t cap = phoneOnAp ? 120000 : 60000;
    sta_ = cand_.empty() && !testing_ ? Sta::Idle : Sta::Waiting;
    nextAttempt_ = millis() + backoffMs_;
    backoffMs_ = std::min<uint32_t>(backoffMs_ * 2, cap);
    return;
  }
  startConnect(cand_[candIdx_++]);
}

void WifiManager::startConnect(const WifiNet& net) {
  evGotIp = false;
  evAssociated = false;
  WiFi.disconnect(false);
  evDisconnected = false;
  trying_ = net.ssid;
  LOGI("wifi", "connecting to \"%s\"", net.ssid.c_str());
  WiFi.begin(net.ssid.c_str(), net.pass.length() ? net.pass.c_str() : nullptr);
  applyTxPower();
  attemptStart_ = millis();
  sta_ = Sta::Connecting;
}

void WifiManager::failAttempt(const String& why) {
  LOGW("wifi", "\"%s\": %s", trying_.c_str(), why.c_str());
  WiFi.disconnect(false);
  if (testing_) {
    testing_ = false;
    {
      Guard g;
      testState_ = WifiTest::Failed;
      testMsg_ = why;
    }
    // Go back to the saved networks, if there are any.
    bool have;
    {
      Guard g;
      have = !cfg.settings.wifi.empty();
    }
    sta_ = have ? Sta::Waiting : Sta::Idle;
    nextAttempt_ = millis() + 1000;
    backoffMs_ = 5000;
    return;
  }
  tryNext();
}

void WifiManager::onConnected() {
  connectedAt_ = millis();  // before staUp_, so other tasks never pair "up" with an old time
  staUp_ = true;
  backoffMs_ = 5000;
  sta_ = Sta::Connected;
  rssi_ = WiFi.RSSI();
  lastRssi_ = millis();
  {
    Guard g;
    curSsid_ = WiFi.SSID();
    curIp_ = WiFi.localIP();
  }
  LOGI("wifi", "connected to \"%s\", IP %s", trying_.c_str(), WiFi.localIP().toString().c_str());

  if (testing_) {
    testing_ = false;
    Guard g;
    // Save it first in the list (replacing an older entry with the same name).
    auto& list = cfg.settings.wifi;
    list.erase(std::remove_if(list.begin(), list.end(), [&](const WifiNet& n) { return n.ssid == testNet_.ssid; }),
               list.end());
    list.insert(list.begin(), testNet_);
    if (list.size() > (size_t)MAX_WIFI) list.resize(MAX_WIFI);
    cfg.saveSettings();
    testState_ = WifiTest::Connected;
    testMsg_ = "Connected";
    testIp_ = WiFi.localIP().toString();
    // The hotspot's job is done. Give the phone a minute to show the new address first.
    if (apActive()) finishAt_ = millis() + 60000;
  }
  if (!mdnsStarted_) {
    if (MDNS.begin(kHostname)) {
      MDNS.addService("http", "tcp", 80);
      mdnsStarted_ = true;
    }
  }
  if (!ntpStarted_) {
    configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
    ntpStarted_ = true;
  }
  printInfo();
}

void WifiManager::onLost() {
  LOGW("wifi", "connection lost");
  staUp_ = false;
  lostSince_ = millis();
  sta_ = Sta::Waiting;
  backoffMs_ = 5000;
  nextAttempt_ = millis() + 2000;
}

// ------------------------------------------------------------------ setup hotspot

void WifiManager::startAp(ApReason reason) {
  apActivity_ = millis();
  finishAt_ = 0;  // asked for again: cancel a pending switch-off
  if (apActive()) {
    if (apReason_ == ApReason::Fallback && reason != ApReason::Fallback) apReason_ = reason;
    return;
  }
  String pass;
  {
    Guard g;
    pass = cfg.settings.apPass;
  }
  WiFi.mode(WIFI_AP_STA);
  WiFi.setSleep(false);  // the hotspot must stay awake to answer phones
  WiFi.softAPConfig(kApIp, kApIp, kApMask);
  WiFi.softAP(apSsid_.c_str(), pass.c_str());
  applyTxPower();
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.start(53, "*", kApIp);
  apReason_ = reason;
  LOGI("wifi", "setup hotspot \"%s\" is on", apSsid_.c_str());
  printInfo();
}

void WifiManager::stopAp() {
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(true);
  applyTxPower();
  apReason_ = ApReason::None;
  LOGI("wifi", "setup hotspot is off");
}

void WifiManager::apHousekeeping() {
  bool haveNets;
  {
    Guard g;
    haveNets = !cfg.settings.wifi.empty();
  }
  if (!apActive()) {
    // Offline for 5 minutes: open the hotspot so the Wi-Fi settings can be fixed,
    // while still retrying the saved networks in the background.
    if (haveNets && !staUp_ && elapsed(lostSince_) > 5UL * 60 * 1000) startAp(ApReason::Fallback);
    return;
  }
  switch (apReason_) {
    case ApReason::Fallback:
      if (staUp_ && WiFi.softAPgetStationNum() == 0) stopAp();
      break;
    case ApReason::Manual:
    case ApReason::FirstSetup:
      // On the home Wi-Fi and nobody has used the hotspot page for 10 minutes.
      if (staUp_ && elapsed(apActivity_) > 10UL * 60 * 1000) stopAp();
      break;
    case ApReason::None:
      break;
  }
}
