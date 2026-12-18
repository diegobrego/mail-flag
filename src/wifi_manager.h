#pragma once
#include <Arduino.h>
#include <IPAddress.h>

#include <vector>

#include "config.h"

// Why the setup hotspot is on.
enum class ApReason : uint8_t { None, FirstSetup, Manual, Fallback };
enum class WifiTest : uint8_t { Idle, Connecting, Connected, Failed };

struct ScanEntry {
  String ssid;
  int32_t rssi;
  bool secure;
};

// Owns the Wi-Fi radio. loop() runs on the Arduino loop task; every other public method is
// safe to call from the web server or the mail task.
class WifiManager {
 public:
  void begin();
  void loop();

  // Requests (picked up by loop()).
  void requestScan();
  void requestTest(const String& ssid, const String& pass);
  void requestSetupAp();
  void noteApActivity();

  // Prints the setup hotspot's name and password (or the settings page address) on the
  // serial port, for setting the device up without a screen. Call from the loop task.
  void printInfo();

  // Radio tests from the serial port, for finding the best transmit power. Loop task only.
  void testTxPower(int quarterDbm);  // in 0.25 dBm steps; 0 = back to the built-in setting
  void testRejoin();                 // drop the Wi-Fi and join again
  void testHotspot(bool on);
  void testLogEvents();              // toggle logging of every Wi-Fi event
  void testScanDirect(bool passive);  // blocking scan straight through the Wi-Fi driver
  void printRadio();              // one "RADIO ..." line: power, link, signal, channel

  // Status.
  bool staConnected() const { return staUp_; }
  uint32_t connectedForMs() const;
  uint32_t offlineForMs() const;
  bool apActive() const { return apReason_ != ApReason::None; }
  ApReason apReason() const { return apReason_; }
  String apSsid() const { return apSsid_; }
  String triedSsid() const { return trying_; }  // network of the latest attempt; loop task only
  String ssid();
  IPAddress ip();
  int rssi() const { return rssi_; }
  bool scanning() const { return scanRunning_ || scanReq_; }
  std::vector<ScanEntry> scanResults();
  WifiTest testState(String* msg = nullptr, String* ip = nullptr);
  bool isApClient(const IPAddress& localIp) const;

 private:
  enum class Sta : uint8_t { Idle, Waiting, Scanning, Connecting, Connected };

  void startAp(ApReason reason);
  void stopAp();
  void startScan();
  void collectScan(int n);
  void buildCandidates();
  void tryNext();
  void startConnect(const WifiNet& net);
  void failAttempt(const String& why);
  void onConnected();
  void onLost();
  void apHousekeeping();

  Sta sta_ = Sta::Idle;
  std::vector<WifiNet> cand_;
  size_t candIdx_ = 0;
  String trying_;
  bool testing_ = false;
  WifiNet testNet_;
  uint32_t attemptStart_ = 0;
  uint32_t nextAttempt_ = 0;
  uint32_t backoffMs_ = 5000;
  uint32_t lostSince_ = 0;
  uint32_t connectedAt_ = 0;
  volatile bool staUp_ = false;

  volatile ApReason apReason_ = ApReason::None;
  String apSsid_;
  uint32_t apActivity_ = 0;
  uint32_t finishAt_ = 0;

  volatile bool scanReq_ = false;
  volatile bool scanRunning_ = false;
  uint32_t scanStarted_ = 0;
  uint32_t lastScanDone_ = 0;
  std::vector<ScanEntry> scan_;

  volatile bool testReq_ = false;
  volatile bool setupReq_ = false;
  WifiNet testReqNet_;
  WifiTest testState_ = WifiTest::Idle;
  String testMsg_, testIp_;

  String curSsid_;
  IPAddress curIp_;
  int rssi_ = 0;
  uint32_t lastRssi_ = 0;
  bool mdnsStarted_ = false;
  bool ntpStarted_ = false;
};

extern WifiManager wifiMgr;
