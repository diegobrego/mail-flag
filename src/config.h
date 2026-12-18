#pragma once
#include <Arduino.h>
#include <vector>

// The device's name on the home network: http://<name>.local (mDNS), and <name> in the
// router's device list, which many routers also answer as http://<name>/. Each board type
// gets its own name in platformio.ini, so several boards can run on one network.
#ifndef DEVICE_HOSTNAME
#define DEVICE_HOSTNAME "mailbox"
#endif

constexpr int MAX_ACCOUNTS = 3;
constexpr int MAX_WIFI = 3;
constexpr int MAX_PENDING_PER_ACCOUNT = 10;

// One global recursive lock protects the config, the tracking data and the shared runtime
// state (AppState). Hold it only for quick copies, never during a network call.
void lockInit();
class Guard {
 public:
  Guard();
  ~Guard();
  Guard(const Guard&) = delete;
  Guard& operator=(const Guard&) = delete;
};

enum class AcctType : uint8_t { Imap = 0, Microsoft = 1 };

struct WifiNet {
  String ssid;
  String pass;
};

struct Account {
  bool used = false;
  bool enabled = true;
  AcctType type = AcctType::Imap;
  String label;
  String preset = "custom";  // gmail, icloud, yahoo, outlook, custom
  String host;
  uint16_t port = 993;
  bool ssl = true;
  String user;
  String pass;                    // IMAP app password. Never sent back to the browser.
  bool primaryOnly = true;        // Gmail: Primary tab only. Outlook: Focused Inbox only.
  bool ignoreNewsletters = true;  // skip mail with List-Unsubscribe / List-ID headers
  String ignoreSenders;           // comma separated: name@x.com, @domain.com
  String alwaysSenders;           // overrides every filter
  String msEmail;                 // Microsoft: signed-in address
};

// Per-account position in the mailbox. Saved separately because it changes often.
struct Tracking {
  uint32_t uidValidity = 0;
  uint32_t lastUid = 0;  // IMAP: highest UID already handled
  bool baselined = false;
  String msBaseline;     // Graph: newest receivedDateTime already handled
};

struct Settings {
  String adminHash;  // "salt:sha256hex", empty = not set yet
  String apPass;     // 8 digits, shown on the OLED
  uint16_t pollSec = 60;
  uint8_t servoDown = 0;
  uint8_t servoUp = 90;
  uint8_t brightness = 200;
  String msClientId;
  String msTenant = "common";
  std::vector<WifiNet> wifi;  // empty = the setup hotspot opens at start-up
};

class ConfigStore {
 public:
  Settings settings;
  Account accounts[MAX_ACCOUNTS];
  Tracking tracking[MAX_ACCOUNTS];
  // Bumped whenever an account is edited, deleted or re-signed-in, so a mail check that
  // started before the change knows its results are stale.
  uint32_t generation[MAX_ACCOUNTS] = {0};

  void begin();
  void saveSettings();
  void saveAccount(int i);
  void deleteAccount(int i);
  void saveTracking(int i);
  void resetTracking(int i);

  String loadToken(int i);
  void saveToken(int i, const String& token);
  void clearToken(int i);
  bool hasToken(int i);

  String loadPendingJson();
  void savePendingJson(const String& json);

  void setAdminPassword(const String& pw);
  bool checkAdminPassword(const String& pw) const;
  bool hasAdminPassword() const { return settings.adminHash.length() > 0; }
  void clearAdminPassword();  // "forgot password": the next visitor on the home Wi-Fi sets a new one

  void factoryReset();  // wipes everything; the caller reboots
};

extern ConfigStore cfg;

String randomHex(size_t bytes);
