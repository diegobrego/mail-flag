#include "mail_monitor.h"

#include <esp_task_wdt.h>
#include <freertos/queue.h>

#include <algorithm>

#include "app_state.h"
#include "config.h"
#include "graph_client.h"
#include "imap_client.h"
#include "log.h"
#include "mail_filter.h"
#include "ms_oauth.h"
#include "net_util.h"
#include "wifi_manager.h"

namespace {

struct MonMsg {
  MonCmd cmd;
  int8_t acct;
};

QueueHandle_t queue = nullptr;
volatile bool checkNowFlag = false;

const char* kImapHeaderFields =
    "FROM SUBJECT DATE LIST-UNSUBSCRIBE LIST-ID PRECEDENCE AUTO-SUBMITTED X-SPAM-FLAG X-SPAM-STATUS";
const uint32_t kAuthBackoffS[] = {60, 120, 300, 900, 1800};  // 1, 2, 5, 15, 30 min

struct AcctRuntime {
  String accessToken;  // Microsoft access token, RAM only
  uint32_t tokenExpMs = 0;
  uint32_t backoffUntilMs = 0;
  uint8_t authFails = 0;
};
AcctRuntime rt[MAX_ACCOUNTS];

struct CheckOutcome {
  bool ok = false;
  bool authError = false;
  bool needSignIn = false;
  bool reset = false;  // drop this account's pending list (mailbox was rebuilt)
  String msg;
  std::vector<NewMail> fresh;
  bool pendingKnown = false;
  std::vector<String> stillUnread;
};

// 0 means "no wait". The signed difference keeps working when millis() wraps after 49 days.
bool timeReached(uint32_t t) { return t == 0 || (int32_t)(millis() - t) >= 0; }

String shorten(const String& s, size_t n = 90) { return s.length() > n ? s.substring(0, n) + "..." : s; }

// ------------------------------------------------------------------ IMAP

void imapCheck(int i, const Account& a, Tracking& t, bool& trackingChanged, CheckOutcome& o) {
  ImapClient im;
  if (!im.connect(a.host, a.port, a.ssl)) {
    o.msg = im.error();
    return;
  }
  if (!im.login(a.user, a.pass)) {
    o.authError = im.authFailed();
    o.msg = o.authError ? "Login failed: " + shorten(im.error(), 70) : im.error();
    return;
  }
  uint32_t uidValidity = 0, uidNext = 0;
  if (!im.examine("INBOX", uidValidity, uidNext)) {
    o.msg = "Can't open INBOX: " + im.error();
    return;
  }
  const bool gmail = im.hasCapability("X-GM-EXT-1");
  const bool gmailPrimary = gmail && a.primaryOnly;
  const String unseen = gmailPrimary ? "UNSEEN X-GM-RAW \"category:primary\"" : "UNSEEN";

  // First check (or the server rebuilt the mailbox): start from "now" so old mail is ignored.
  if (!t.baselined || t.uidValidity != uidValidity) {
    if (t.baselined) o.reset = true;
    uint32_t base = uidNext > 0 ? uidNext - 1 : 0;
    if (uidNext == 0) {
      std::vector<uint32_t> last;
      if (im.uidSearch("UID *", last) && !last.empty()) base = *std::max_element(last.begin(), last.end());
    }
    t.uidValidity = uidValidity;
    t.lastUid = base;
    t.baselined = true;
    trackingChanged = true;
    LOGI("imap", "account %d: baseline at UID %u", i, (unsigned)base);
  }

  // 1. Unread mail newer than the last one handled.
  const String range = "UID " + String(t.lastUid + 1) + ":*";
  std::vector<uint32_t> cand, extra;
  if (!im.uidSearch(range + " " + unseen, cand)) {
    o.msg = "Search failed: " + im.error();
    return;
  }
  // Gmail's Primary filter happens on the server, so "always notify" senders need their own search.
  if (gmailPrimary) {
    for (const String& tok : senderTokens(a.alwaysSenders)) {
      if (im.uidSearch(range + " UNSEEN FROM " + ImapClient::quote(tok), extra))
        cand.insert(cand.end(), extra.begin(), extra.end());
    }
  }
  // "n:*" always matches the newest message, even below n, so filter again.
  cand.erase(std::remove_if(cand.begin(), cand.end(), [&](uint32_t u) { return u <= t.lastUid; }), cand.end());
  std::sort(cand.begin(), cand.end());
  cand.erase(std::unique(cand.begin(), cand.end()), cand.end());
  if (cand.size() > (size_t)MAX_PENDING_PER_ACCOUNT)
    cand.erase(cand.begin(), cand.end() - MAX_PENDING_PER_ACCOUNT);  // keep the newest

  uint32_t maxUid = t.lastUid;
  for (uint32_t uid : cand) {
    String raw;
    if (!im.fetchHeaders(uid, kImapHeaderFields, raw)) {
      o.msg = "Fetch failed: " + im.error();
      return;
    }
    maxUid = std::max(maxUid, uid);
    if (!raw.length()) continue;  // the message vanished meanwhile
    HeaderMap h = parseHeaders(raw);
    String name, addr;
    splitFrom(h.get("from"), name, addr);
    Verdict v = classify(h, addr, a);
    if (v != Verdict::Relevant) {
      LOGI("imap", "account %d: UID %u skipped (%s)", i, (unsigned)uid, verdictName(v));
      continue;
    }
    NewMail m;
    m.id = String(uid);
    m.from = displayText(name.length() ? name : addr, 80);
    m.subject = displayText(decodeMimeWords(ensureUtf8(h.get("subject"))));
    if (!m.subject.length()) m.subject = "(no subject)";
    o.fresh.push_back(m);
  }
  if (maxUid != t.lastUid) {
    t.lastUid = maxUid;
    trackingChanged = true;
  }

  // 2. Which pending mails are still unread? (read on the phone = flag goes down)
  if (!o.reset) {
    std::vector<String> ids = app.pendingIds(i);
    if (ids.empty()) {
      o.pendingKnown = true;
    } else {
      String set;
      for (const String& id : ids) set += (set.length() ? "," : "") + id;
      std::vector<uint32_t> still;
      if (im.uidSearch("UID " + set + " UNSEEN", still)) {
        o.pendingKnown = true;
        for (uint32_t u : still) o.stillUnread.push_back(String(u));
      }
    }
  }
  im.logout();
  o.ok = true;
  o.msg = gmailPrimary ? "OK (Primary tab)" : "OK";
}

void imapTest(const Account& a, TestResult& res) {
  ImapClient im;
  if (!im.connect(a.host, a.port, a.ssl)) {
    res.msg = im.error();
    return;
  }
  if (!im.login(a.user, a.pass)) {
    res.msg = "Login failed: " + im.error();
    return;
  }
  uint32_t unseen = 0;
  bool haveCount = im.statusUnseen("INBOX", unseen);
  uint32_t uv, un;
  if (!im.examine("INBOX", uv, un)) {
    res.msg = "Logged in, but can't open INBOX: " + im.error();
    return;
  }
  bool gmail = im.hasCapability("X-GM-EXT-1");
  im.logout();
  res.ok = true;
  res.msg = "Login OK.";
  if (haveCount) res.msg += " " + String(unseen) + " unread in Inbox.";
  if (gmail && a.primaryOnly) res.msg += " Only the Primary tab will raise the flag.";
}

// ------------------------------------------------------------------ Microsoft

bool ensureToken(int i, const Settings& s, CheckOutcome& o) {
  if (rt[i].accessToken.length() && (int32_t)(rt[i].tokenExpMs - millis()) > 300000) return true;
  String refresh = cfg.loadToken(i);
  if (!refresh.length()) {
    o.needSignIn = true;
    o.msg = "Not signed in";
    return false;
  }
  msauth::Tokens tk;
  String err;
  auto r = msauth::refresh(s.msClientId, s.msTenant, refresh, tk, err);
  if (r == msauth::RefreshResult::NeedSignIn) {
    o.needSignIn = true;
    o.msg = "Sign in again (" + shorten(err, 60) + ")";
    LOGW("ms", "account %d: refresh token rejected", i);
    return false;
  }
  if (r != msauth::RefreshResult::Ok) {
    o.msg = err;
    return false;
  }
  rt[i].accessToken = tk.access;
  rt[i].tokenExpMs = millis() + tk.expiresIn * 1000UL;
  // Microsoft rotates refresh tokens: always keep the newest one.
  if (tk.refresh.length() && tk.refresh != refresh) cfg.saveToken(i, tk.refresh);
  return true;
}

void msCheck(int i, const Account& a, Tracking& t, bool& trackingChanged, CheckOutcome& o,
             const Settings& s) {
  if (!s.msClientId.length()) {
    o.msg = "Microsoft client ID missing (Settings)";
    return;
  }
  for (int attempt = 0; attempt < 2; attempt++) {
    if (!ensureToken(i, s, o)) return;
    const String token = rt[i].accessToken;
    int code = 0;
    String err;
    auto retryOn401 = [&]() {
      if (code == 401 && attempt == 0) {
        rt[i].accessToken = "";
        return true;
      }
      o.msg = err;
      return false;
    };

    if (!t.baselined) {
      String newest;
      if (!graph::newestReceived(token, newest, code, err)) {
        if (retryOn401()) continue;
        return;
      }
      t.msBaseline = newest.length() ? newest : "2000-01-01T00:00:00Z";
      t.baselined = true;
      trackingChanged = true;
      LOGI("ms", "account %d: baseline at %s", i, t.msBaseline.c_str());
    }

    // Look back far enough to see every pending mail, so we notice when it gets read.
    String oldestPending;
    app.pendingIds(i, &oldestPending);
    String since = t.msBaseline;
    if (oldestPending.length() && oldestPending < since) since = oldestPending;

    std::vector<graph::Message> msgs;
    bool truncated = false;
    if (!graph::listUnread(token, since, msgs, truncated, code, err)) {
      if (retryOn401()) continue;
      return;
    }
    std::sort(msgs.begin(), msgs.end(),
              [](const graph::Message& x, const graph::Message& y) { return x.received < y.received; });

    String newBaseline = t.msBaseline;
    for (const graph::Message& m : msgs) {
      if (m.received <= t.msBaseline) continue;
      if (m.received > newBaseline) newBaseline = m.received;
      bool always = senderInList(m.fromAddr, a.alwaysSenders);
      if (!always) {
        if (senderInList(m.fromAddr, a.ignoreSenders)) continue;
        if (a.primaryOnly && m.classification != "focused") {
          LOGI("ms", "account %d: skipped (not Focused)", i);
          continue;
        }
        if (a.ignoreNewsletters) {
          String raw;
          int c2 = 0;
          String e2;
          if (graph::getFilterHeaders(token, m.id, raw, c2, e2)) {
            Verdict v = classify(parseHeaders(raw), m.fromAddr, a);
            if (v != Verdict::Relevant) {
              LOGI("ms", "account %d: skipped (%s)", i, verdictName(v));
              continue;
            }
          }
        }
      }
      NewMail nm;
      nm.id = m.id;
      nm.from = displayText(m.fromName.length() ? m.fromName : m.fromAddr, 80);
      nm.subject = displayText(m.subject);
      if (!nm.subject.length()) nm.subject = "(no subject)";
      nm.received = m.received;
      o.fresh.push_back(nm);
    }
    if (o.fresh.size() > (size_t)MAX_PENDING_PER_ACCOUNT)
      o.fresh.erase(o.fresh.begin(), o.fresh.end() - MAX_PENDING_PER_ACCOUNT);
    if (newBaseline != t.msBaseline) {
      t.msBaseline = newBaseline;
      trackingChanged = true;
    }
    if (!truncated) {
      o.pendingKnown = true;
      for (const graph::Message& m : msgs) o.stillUnread.push_back(m.id);
    }
    o.ok = true;
    o.msg = a.primaryOnly ? "OK (Focused Inbox)" : "OK";
    return;
  }
}

void msTest(int i, const Settings& s, TestResult& res) {
  CheckOutcome o;
  if (!s.msClientId.length()) {
    res.msg = "Enter the Microsoft app client ID first.";
    return;
  }
  if (!ensureToken(i, s, o)) {
    res.msg = o.msg;
    return;
  }
  String email, err;
  int code;
  if (!graph::getMe(rt[i].accessToken, email, code, err)) {
    res.msg = err;
    return;
  }
  std::vector<graph::Message> msgs;
  bool truncated;
  if (!graph::listUnread(rt[i].accessToken, "2000-01-01T00:00:00Z", msgs, truncated, code, err)) {
    res.msg = "Signed in as " + email + ", but reading the inbox failed: " + err;
    return;
  }
  int focused = std::count_if(msgs.begin(), msgs.end(),
                              [](const graph::Message& m) { return m.classification == "focused"; });
  res.ok = true;
  res.msg = "Signed in as " + email + ". " + String(msgs.size()) + (truncated ? "+" : "") +
            " unread in Inbox (" + String(focused) + " Focused).";
}

// ------------------------------------------------------------------ device code sign-in

void msFail(const String& m) {
  Guard g;
  app.ms.state = MsState::Failed;
  app.ms.message = m;
  app.ms.deviceCode = "";
  app.ms.userCode = "";
  app.ms.finishedAtMs = millis();
  LOGW("ms", "sign-in failed: %s", m.c_str());
}

void msStart(int i) {
  Settings s;
  {
    Guard g;
    s = cfg.settings;
    app.ms = MsFlow();
    app.ms.state = MsState::Starting;
    app.ms.acct = i;
  }
  if (!s.msClientId.length()) return msFail("Enter the Microsoft app client ID first.");
  msauth::DeviceCode dc;
  String err;
  if (!msauth::startDeviceCode(s.msClientId, s.msTenant, dc, err)) return msFail(err);
  Guard g;
  if (app.ms.acct != i || app.ms.state != MsState::Starting) return;  // cancelled meanwhile
  app.ms.state = MsState::Waiting;
  app.ms.userCode = dc.userCode;
  app.ms.deviceCode = dc.deviceCode;
  app.ms.verificationUri = dc.verificationUri;
  app.ms.message = dc.message;
  app.ms.intervalS = dc.interval;
  app.ms.expiresAtMs = millis() + dc.expiresIn * 1000UL;
  app.ms.nextPollMs = millis() + dc.interval * 1000UL;
  LOGI("ms", "device code issued, waiting for the user");
}

void msPoll() {
  MsFlow f;
  Settings s;
  {
    Guard g;
    if (app.ms.state == MsState::Waiting) {
      f = app.ms;
      s = cfg.settings;
    } else if ((app.ms.state == MsState::Success || app.ms.state == MsState::Failed) &&
               millis() - app.ms.finishedAtMs > 300000) {
      app.ms = MsFlow();  // forget old results after 5 minutes
    }
  }
  if (f.state != MsState::Waiting || !timeReached(f.nextPollMs)) return;
  if (timeReached(f.expiresAtMs)) return msFail("The code expired. Please try again.");

  msauth::Tokens tk;
  String err;
  switch (msauth::pollToken(s.msClientId, s.msTenant, f.deviceCode, tk, err)) {
    case msauth::PollResult::Pending:
    case msauth::PollResult::NetError: {
      Guard g;
      app.ms.nextPollMs = millis() + app.ms.intervalS * 1000UL;
      return;
    }
    case msauth::PollResult::SlowDown: {
      Guard g;
      app.ms.intervalS += 5;
      app.ms.nextPollMs = millis() + app.ms.intervalS * 1000UL;
      return;
    }
    case msauth::PollResult::Declined: return msFail("Sign-in was declined.");
    case msauth::PollResult::Expired: return msFail("The code expired. Please try again.");
    case msauth::PollResult::Error: return msFail(err);
    case msauth::PollResult::Success: break;
  }

  const int i = f.acct;
  String email, e2;
  int code;
  graph::getMe(tk.access, email, code, e2);
  {
    Guard g;
    if (i < 0 || i >= MAX_ACCOUNTS || !cfg.accounts[i].used) {
      app.ms.state = MsState::Failed;
      app.ms.message = "The account was deleted during sign-in.";
      app.ms.finishedAtMs = millis();
      return;
    }
    cfg.saveToken(i, tk.refresh);
    cfg.accounts[i].msEmail = email;
    if (!cfg.accounts[i].label.length()) cfg.accounts[i].label = email.length() ? email : "Outlook";
    cfg.saveAccount(i);
    cfg.resetTracking(i);  // fresh baseline: mail already in the inbox won't raise the flag
    app.clearAccount(i);
    app.status[i] = AccountStatus();
    app.status[i].text = "Signed in, checking...";
    rt[i] = AcctRuntime();
    rt[i].accessToken = tk.access;
    rt[i].tokenExpMs = millis() + tk.expiresIn * 1000UL;
    app.ms.state = MsState::Success;
    app.ms.message = "Signed in as " + email;
    app.ms.userCode = "";
    app.ms.deviceCode = "";
    app.ms.finishedAtMs = millis();
  }
  LOGI("ms", "account %d signed in", i);
  checkNowFlag = true;
}

// ------------------------------------------------------------------ checks

void checkAccount(int i) {
  Account a;
  Tracking t;
  Settings s;
  uint32_t gen;
  {
    Guard g;
    a = cfg.accounts[i];
    t = cfg.tracking[i];
    s = cfg.settings;
    gen = cfg.generation[i];
  }
  CheckOutcome o;
  bool trackingChanged = false;
  if (a.type == AcctType::Imap) imapCheck(i, a, t, trackingChanged, o);
  else msCheck(i, a, t, trackingChanged, o, s);

  {
    Guard g;
    if (cfg.generation[i] != gen || !cfg.accounts[i].used) return;  // edited meanwhile: discard
    AccountStatus& st = app.status[i];
    st.checked = true;
    st.lastCheckMs = millis();
    st.ok = o.ok;
    st.authError = o.authError;
    st.needSignIn = o.needSignIn;
    st.failStreak = o.ok ? 0 : std::min<int>(st.failStreak + 1, 99);
    st.text = o.msg;
    if (trackingChanged) {
      cfg.tracking[i] = t;
      cfg.saveTracking(i);
    }
  }
  if (o.ok) {
    app.applyCheck(i, o.fresh, o.pendingKnown ? &o.stillUnread : nullptr, o.reset);
    rt[i].authFails = 0;
  } else {
    LOGW("mail", "account %d: %s", i, o.msg.c_str());
    if (o.authError) {
      uint8_t n = std::min<uint8_t>(rt[i].authFails, 4);
      rt[i].backoffUntilMs = millis() + kAuthBackoffS[n] * 1000UL;
      rt[i].authFails++;
      LOGW("mail", "account %d: next login attempt in %u s", i, (unsigned)kAuthBackoffS[n]);
    }
  }
}

bool accountReady(int i) {
  Guard g;
  const Account& a = cfg.accounts[i];
  if (!a.used || !a.enabled) return false;
  if (app.status[i].needSignIn) return false;  // waits for a new Microsoft sign-in
  if (a.type == AcctType::Imap) return a.host.length() && a.user.length() && a.pass.length();
  return cfg.hasToken(i);
}

void checkAll() {
  for (int i = 0; i < MAX_ACCOUNTS; i++) {
    esp_task_wdt_reset();
    if (!accountReady(i)) continue;
    if (!timeReached(rt[i].backoffUntilMs)) continue;
    checkAccount(i);
  }
}

void runTest(int i) {
  Account a;
  Settings s;
  {
    Guard g;
    if (i < 0 || i >= MAX_ACCOUNTS || !cfg.accounts[i].used) return;
    a = cfg.accounts[i];
    s = cfg.settings;
    app.test[i] = TestResult();
    app.test[i].busy = true;
  }
  TestResult res;
  if (a.type == AcctType::Imap) imapTest(a, res);
  else msTest(i, s, res);
  res.done = true;
  res.busy = false;
  Guard g;
  app.test[i] = res;
  if (res.ok) {
    app.status[i].authError = false;
    rt[i].backoffUntilMs = 0;
    rt[i].authFails = 0;
  }
}

void failTest(int i, const char* msg) {
  if (i < 0 || i >= MAX_ACCOUNTS) return;
  Guard g;
  app.test[i] = TestResult();
  app.test[i].done = true;
  app.test[i].msg = msg;
}

void task(void*) {
  esp_task_wdt_add(nullptr);
  uint32_t nextPoll = millis() + 3000;
  for (;;) {
    esp_task_wdt_reset();
    // Online = Wi-Fi up and the clock set (certificates are checked against the date).
    // If NTP is slow, carry on after 20 s anyway.
    const bool online =
        wifiMgr.staConnected() && (timeIsValid() || wifiMgr.connectedForMs() > 20000);

    MonMsg m;
    while (xQueueReceive(queue, &m, 0) == pdTRUE) {
      switch (m.cmd) {
        case MonCmd::CheckNow:
          checkNowFlag = true;
          break;
        case MonCmd::Test:
          if (online) runTest(m.acct);
          else failTest(m.acct, "The device has no internet connection yet.");
          break;
        case MonCmd::MsStart:
          if (online) msStart(m.acct);
          else msFail("The device has no internet connection yet. Connect it to Wi-Fi first.");
          break;
        case MonCmd::MsCancel: {
          Guard g;
          app.ms = MsFlow();
          break;
        }
      }
      esp_task_wdt_reset();
    }

    if (online) msPoll();

    uint32_t pollMs;
    {
      Guard g;
      pollMs = cfg.settings.pollSec * 1000UL;
    }
    if (online && (checkNowFlag || timeReached(nextPoll))) {
      checkNowFlag = false;
      checkAll();
      nextPoll = millis() + pollMs;
      LOGI("mail", "check done, free heap %u (lowest %u)", (unsigned)ESP.getFreeHeap(),
           (unsigned)ESP.getMinFreeHeap());
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

}  // namespace

void monitorBegin() {
  queue = xQueueCreate(8, sizeof(MonMsg));
  xTaskCreate(task, "mail", 16384, nullptr, 1, nullptr);
}

void monitorSend(MonCmd cmd, int acct) {
  if (cmd == MonCmd::CheckNow) {
    checkNowFlag = true;
    return;
  }
  MonMsg m{cmd, (int8_t)acct};
  xQueueSend(queue, &m, 0);
}
