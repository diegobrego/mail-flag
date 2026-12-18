#include "ui.h"

#include <algorithm>

#include "app_state.h"
#include "button.h"
#include "config.h"
#include "display.h"
#include "flag_servo.h"
#include "log.h"
#include "wifi_manager.h"

namespace {

volatile bool ackReq = false;
volatile bool resetReq = false;
volatile int servoTestReq = -1;
uint32_t servoTestUntil = 0;

uint32_t splashStart = 0;    // start-up animation
uint32_t infoUntil = 0;      // address screen (long press, or right after connecting)
uint32_t newMailStart = 0;   // letter animation uncovering "New Mail"
uint32_t newMailUntil = 0;
uint32_t allSetUntil = 0;    // "All set" after the accounts check out
uint32_t mailSince = 0;
bool wasConnected = false;
bool wasReady = false;

// Cached copies, refreshed when they change, so the loop doesn't copy strings every 5 ms.
uint32_t seenEvents = 0;
uint32_t seenVersion = UINT32_MAX;
std::vector<PendingMail> mails;  // newest first

struct Cache {
  uint8_t servoDown = 0, servoUp = 90, brightness = 200;
  bool haveWifi = false;  // a home network is saved
  String homeSsid;        // the first saved one
  String apPass;
  int accounts = 0;          // used and enabled
  bool allChecked = false;   // every one of them checked at least once
  MsState msState = MsState::Idle;
  String msCode;
  String errTop, errBottom;  // the first account with a problem
} c;
uint32_t lastSlowRefresh = 0;

// 0 means "not set". The signed difference keeps working when millis() wraps after 49 days.
bool before(uint32_t t) { return t != 0 && (int32_t)(millis() - t) < 0; }

void refreshSlow(uint32_t now, bool force = false) {
  if (!force && now - lastSlowRefresh < 500) return;
  lastSlowRefresh = now;
  Guard g;
  c.servoDown = cfg.settings.servoDown;
  c.servoUp = cfg.settings.servoUp;
  c.brightness = cfg.settings.brightness;
  c.haveWifi = !cfg.settings.wifi.empty();
  c.homeSsid = c.haveWifi ? cfg.settings.wifi[0].ssid : String();
  c.apPass = cfg.settings.apPass;
  c.msState = app.ms.state;
  c.msCode = app.ms.userCode;
  c.accounts = 0;
  c.allChecked = true;
  c.errTop = c.errBottom = "";
  for (int i = 0; i < MAX_ACCOUNTS; i++) {
    const Account& a = cfg.accounts[i];
    const AccountStatus& s = app.status[i];
    if (!a.used || !a.enabled) continue;
    c.accounts++;
    if (!s.checked) c.allChecked = false;
    const char* problem = s.needSignIn ? "Sign in again"
                          : s.authError ? "Login failed"
                          : s.failStreak >= 3 ? "Can't connect"
                                              : nullptr;
    if (problem && !c.errTop.length()) {
      c.errTop = (a.label.length() ? a.label : String("Account ") + (i + 1)) + ":";
      c.errBottom = problem;
    }
  }
}

void refreshMail(uint32_t now) {
  Guard g;
  if (app.newMailEvents != seenEvents) {
    seenEvents = app.newMailEvents;
    if (!app.pending.empty()) {
      newMailStart = now ? now : 1;
      newMailUntil = newMailStart + kSplashMs;
    }
  }
  if (app.pendingVersion == seenVersion) return;
  seenVersion = app.pendingVersion;
  mails = app.pending;
  std::sort(mails.begin(), mails.end(), [](const PendingMail& x, const PendingMail& y) { return x.seq > y.seq; });
  mailSince = now;
}

void acknowledge() {
  app.clearAll();
  newMailUntil = 0;
  infoUntil = 0;
  LOGI("ui", "flag lowered by button");
}

void factoryReset() {
  Screen s;
  s.kind = Screen::Lines;
  s.a = "Factory reset";
  s.b = "Restarting...";
  display.show(s);
  Guard g;  // held until the restart, so the mail task can't write anything back
  cfg.factoryReset();
  delay(500);
  ESP.restart();
}

// ------------------------------------------------------------------ status pages
// Each situation has up to three pages shown in turn, each for its own number of seconds,
// starting with the first whenever the situation changes. They are built from plain values,
// so the preview (uiDumpPreview) draws exactly what the device shows.

Screen lines(const String& a, const String& b) {
  Screen s;
  s.kind = Screen::Lines;
  s.a = a;
  s.b = b;
  return s;
}

struct Pages {
  Screen page[3];
  uint8_t secs[3] = {0, 0, 0};
  uint8_t n = 0;
  Pages& add(const String& a, const String& b, uint8_t s) {
    if (n < 3) {
      page[n] = lines(a, b);
      secs[n++] = s;
    }
    return *this;
  }
  const Screen& at(uint32_t ms) const {
    uint32_t total = 0;
    for (int i = 0; i < n; i++) total += secs[i] * 1000UL;
    uint32_t t = total ? ms % total : 0;
    for (int i = 0; i < n; i++) {
      if (t < secs[i] * 1000UL) return page[i];
      t -= secs[i] * 1000UL;
    }
    return page[0];
  }
};

// The setup hotspot is on: how to join it, and why it's on.
Pages hotspotPages(ApReason reason, const String& apSsid, const String& apPass, const String& home) {
  Pages p;
  if (reason == ApReason::Fallback) p.add("WiFi lost:", home, 3);
  p.add("WiFi: " + apSsid, "Pass: " + apPass, 6);
  p.add("Then open", "192.168.4.1", 3);
  if (reason == ApReason::FirstSetup) p.add("Config missing", "Home WiFi (SSID)", 3);
  return p;
}

Pages connectingPages(const String& ssid) {
  return Pages().add("Connecting WiFi", ssid.length() ? ssid : String("..."), 3);
}

// Wi-Fi dropped; after 5 minutes offline the setup hotspot opens (wifi_manager.cpp).
Pages wifiLostPages(const String& ssid, uint32_t offlineMs) {
  const uint32_t left = offlineMs < 300000 ? 300000 - offlineMs : 0;
  const uint32_t mins = (left + 59999) / 60000;
  Pages p;
  p.add("WiFi lost:", ssid, 3);
  p.add("Retrying...", mins > 0 ? "Hotspot in " + String(mins) + " min" : String("Hotspot soon"), 3);
  return p;
}

Pages needsAccountPages(const IPAddress& ip) {
  return Pages()
      .add("Config missing", "No mail account", 3)
      .add("Set up at", DEVICE_HOSTNAME ".local", 4)
      .add("or open", "http://" + ip.toString(), 3);
}

Pages accountErrorPages(const String& top, const String& bottom) {
  return Pages().add(top, bottom, 4).add("Fix it at", DEVICE_HOSTNAME ".local", 3);
}

Pages checkingPages(int accounts) {
  return Pages().add("Checking mail...", String(accounts) + (accounts == 1 ? " account" : " accounts"), 3);
}

Pages allSetPages(int accounts) {
  return Pages().add("All set!", "Watching " + String(accounts) + (accounts == 1 ? " inbox" : " inboxes"), 5);
}

Screen addressScreen(const IPAddress& ip) { return lines(DEVICE_HOSTNAME ".local", ip.toString()); }

Screen mailScreen(const PendingMail& m, size_t count) {
  Screen s = lines(m.from, m.subject);
  if (count > 1) s.badge = "+" + String(count - 1);
  return s;
}

// The letter animation: flies in, wiggles, slides aside and uncovers `text`.
Screen letterScreen(uint32_t start, const char* text) {
  Screen s;
  s.kind = Screen::Splash;
  s.anim = start;
  s.a = text;
  return s;
}

Screen holdScreen(uint32_t held) {
  Screen s;
  s.kind = Screen::Hold;
  if (held < 5000) {
    s.a = "Release: show IP";
    s.progress = (held - 2000) * 100 / 3000;
  } else if (held < 10000) {
    s.a = "Release: WiFi setup";
    s.progress = (held - 5000) * 100 / 5000;
  } else {
    s.a = "Release: RESET ALL";
    s.progress = 100;
  }
  return s;
}

Screen msScreen(const String& code) {
  Screen s = lines("microsoft.com/devicelogin", "Code: " + code);
  s.smallTop = true;
  return s;
}

// What's going on, for the rotating status pages.
enum class Situation : uint8_t { Quiet, Hotspot, Connecting, WifiLost, NeedsAccount, AccountError, Checking };
Situation lastSituation = Situation::Quiet;
uint32_t situationSince = 0;

Screen buildScreen(uint32_t now) {
  // 1. Button held: tell what letting go will do.
  const uint32_t held = button.heldMs();
  if (held >= 2000) return holdScreen(held);

  // 2. Start-up animation.
  if (before(splashStart + kSplashMs)) return letterScreen(splashStart, "Mailbox");

  // 3. Address (long press, or right after connecting).
  const bool connected = wifiMgr.staConnected();
  if (before(infoUntil) && connected) return addressScreen(wifiMgr.ip());

  // 4. Microsoft sign-in waiting for the code to be entered.
  if (c.msState == MsState::Waiting && c.msCode.length()) return msScreen(c.msCode);

  // 5. New mail.
  if (!mails.empty()) {
    if (before(newMailUntil)) return letterScreen(newMailStart, "New Mail");
    const size_t idx = mails.size() > 1 ? ((now - mailSince) / 8000) % mails.size() : 0;
    Screen s = mailScreen(mails[idx], mails.size());
    s.dim = now - mailSince > 10UL * 60 * 1000;  // be gentle with the OLED
    return s;
  }

  // 6. What's going on, and what's missing. Problems are never silent.
  // The hotspot pages matter while offline, or when the hotspot was opened by hand to change
  // the Wi-Fi. Right after a successful setup it stays on a minute longer: show the next step.
  const bool hotspot = wifiMgr.apActive() && (!connected || wifiMgr.apReason() == ApReason::Manual);
  Situation sit = Situation::Quiet;
  if (hotspot) sit = Situation::Hotspot;
  else if (c.haveWifi && !connected) sit = wifiMgr.offlineForMs() > 60000 ? Situation::WifiLost : Situation::Connecting;
  else if (connected && c.accounts == 0) sit = Situation::NeedsAccount;
  else if (connected && c.errTop.length()) sit = Situation::AccountError;
  else if (connected && !c.allChecked) sit = Situation::Checking;
  if (sit != lastSituation) {
    lastSituation = sit;
    situationSince = now;
  }
  const uint32_t t = now - situationSince;
  switch (sit) {
    case Situation::Hotspot: {
      // "Config missing" only while no home Wi-Fi is saved.
      const ApReason why = !c.haveWifi ? ApReason::FirstSetup
                           : wifiMgr.apReason() == ApReason::Fallback ? ApReason::Fallback
                                                                      : ApReason::Manual;
      return hotspotPages(why, wifiMgr.apSsid(), c.apPass, c.homeSsid).at(t);
    }
    case Situation::Connecting: {
      const String tried = wifiMgr.triedSsid();
      return connectingPages(tried.length() ? tried : c.homeSsid).at(t);
    }
    case Situation::WifiLost: return wifiLostPages(c.homeSsid, wifiMgr.offlineForMs()).at(t);
    case Situation::NeedsAccount: return needsAccountPages(wifiMgr.ip()).at(t);
    case Situation::AccountError: return accountErrorPages(c.errTop, c.errBottom).at(t);
    case Situation::Checking: return checkingPages(c.accounts).at(t);
    case Situation::Quiet: break;
  }

  // 7. Everything works: say so briefly, then a dark screen.
  if (before(allSetUntil)) return allSetPages(c.accounts).at(0);
  return Screen();
}

}  // namespace

void uiRequestAck() { ackReq = true; }
void uiRequestReset() { resetReq = true; }
void uiServoTest(int angle) { servoTestReq = constrain(angle, 0, 180); }

void uiBegin() {
  refreshSlow(millis(), true);
  display.begin();
  display.setBrightness(c.brightness);
  refreshMail(millis());
  newMailUntil = 0;  // no "New Mail" for mail restored after a reboot
  flagServo.begin(mails.empty() ? c.servoDown : c.servoUp);
  button.begin();
}

void uiLoop() {
  const uint32_t now = millis();
  // The animation starts with the first loop, after the slow parts of start-up, so it runs smoothly.
  if (!splashStart) splashStart = now ? now : 1;
  refreshSlow(now);
  display.setBrightness(c.brightness);
  button.loop();

  ButtonEvent ev = button.take();
  if (ackReq) {
    ackReq = false;
    ev = ButtonEvent::Short;
  }
  if (resetReq) {
    resetReq = false;
    ev = ButtonEvent::Reset;
  }
  switch (ev) {
    case ButtonEvent::Short: acknowledge(); break;
    case ButtonEvent::ShowIp: infoUntil = now + 10000; break;
    case ButtonEvent::WifiSetup:
      wifiMgr.requestSetupAp();
      LOGI("ui", "setup hotspot requested by button");
      break;
    case ButtonEvent::Reset: factoryReset(); break;
    case ButtonEvent::None: break;
  }

  refreshMail(now);

  // Show the address for a few seconds whenever Wi-Fi (re)connects.
  const bool conn = wifiMgr.staConnected();
  if (conn && !wasConnected) infoUntil = now + 5000;
  wasConnected = conn;

  // "All set" once every account has been checked without problems.
  const bool ready = conn && c.accounts > 0 && c.allChecked && !c.errTop.length();
  if (ready && !wasReady) allSetUntil = now + 5000;
  wasReady = ready;

  // Flag: up while there is pending mail. A servo test from the web page wins for 3 s.
  const int test = servoTestReq;
  if (test >= 0) {
    servoTestReq = -1;
    servoTestUntil = now + 3000;
    flagServo.moveTo(test);
  }
  if (!before(servoTestUntil)) flagServo.moveTo(mails.empty() ? c.servoDown : c.servoUp);
  flagServo.loop();

  display.show(buildScreen(now));
}

void uiDumpPreview(Print& out) {
  char name[32];
  auto dump = [&](const char* base, const Pages& p) {
    for (int i = 0; i < p.n; i++) {
      snprintf(name, sizeof(name), "%s_%d", base, i + 1);
      display.dumpScreen(p.page[i], name, out);
    }
  };
  const IPAddress ip(192, 168, 1, 50);
  display.dumpScreen(letterScreen(1, "Mailbox"), "start_up_end", out);
  dump("first_setup", hotspotPages(ApReason::FirstSetup, "MailFlag-1A2B", "12345678", ""));
  dump("connecting", connectingPages("MyHomeWiFi"));
  display.dumpScreen(addressScreen(ip), "connected", out);
  dump("no_account", needsAccountPages(ip));
  dump("checking", checkingPages(1));
  dump("all_set", allSetPages(1));
  dump("account_error", accountErrorPages("Gmail:", "Login failed"));
  dump("wifi_lost", wifiLostPages("MyHomeWiFi", 120000));
  dump("wifi_lost_hotspot", hotspotPages(ApReason::Fallback, "MailFlag-1A2B", "12345678", "MyHomeWiFi"));
  display.dumpScreen(letterScreen(1, "New Mail"), "new_mail_end", out);
  PendingMail m;
  m.from = "Anna Schmidt";
  m.subject = "Dinner on Friday?";
  display.dumpScreen(mailScreen(m, 2), "mail", out);
  display.dumpScreen(msScreen("A1B2C3D4"), "microsoft_code", out);
  display.dumpScreen(holdScreen(3500), "hold_2s", out);
}
