#include "app_state.h"

#include <ArduinoJson.h>

#include <algorithm>

#include "log.h"

AppState app;

void AppState::load() {
  Guard g;
  pending.clear();
  String js = cfg.loadPendingJson();
  if (!js.length()) return;
  JsonDocument d;
  if (deserializeJson(d, js)) return;
  for (JsonObject o : d.as<JsonArray>()) {
    PendingMail p;
    p.acct = o["a"] | 0;
    p.id = o["id"] | "";
    p.from = o["f"] | "";
    p.subject = o["s"] | "";
    p.received = o["r"] | "";
    p.seq = o["q"].as<uint32_t>();
    if (p.acct < MAX_ACCOUNTS && cfg.accounts[p.acct].used && p.id.length()) pending.push_back(p);
    nextSeq = std::max(nextSeq, p.seq + 1);
  }
  pendingVersion++;
  LOGI("state", "restored %u pending mail(s)", (unsigned)pending.size());
}

void AppState::persist() {
  JsonDocument d;
  JsonArray arr = d.to<JsonArray>();
  for (const PendingMail& p : pending) {
    JsonObject o = arr.add<JsonObject>();
    o["a"] = p.acct;
    o["id"] = p.id;
    o["f"] = p.from;
    o["s"] = p.subject;
    if (p.received.length()) o["r"] = p.received;
    o["q"] = p.seq;
  }
  String s;
  if (!pending.empty()) serializeJson(d, s);
  cfg.savePendingJson(s);
}

void AppState::applyCheck(int acct, const std::vector<NewMail>& fresh,
                          const std::vector<String>* stillUnread, bool reset) {
  Guard g;
  bool changed = false;
  bool added = false;

  auto erasePending = [&](auto pred) {
    size_t before = pending.size();
    pending.erase(std::remove_if(pending.begin(), pending.end(), pred), pending.end());
    if (pending.size() != before) changed = true;
  };

  if (reset) erasePending([&](const PendingMail& p) { return p.acct == acct; });

  // Mails read (or moved out of the inbox) on another device leave the pending list.
  if (stillUnread) {
    erasePending([&](const PendingMail& p) {
      return p.acct == acct &&
             std::find(stillUnread->begin(), stillUnread->end(), p.id) == stillUnread->end();
    });
  }

  for (const NewMail& m : fresh) {
    bool known = std::any_of(pending.begin(), pending.end(),
                             [&](const PendingMail& p) { return p.acct == acct && p.id == m.id; });
    if (known) continue;
    PendingMail p;
    p.acct = acct;
    p.id = m.id;
    p.from = m.from;
    p.subject = m.subject;
    p.received = m.received;
    p.seq = nextSeq++;
    pending.push_back(p);
    changed = added = true;
    LOGI("state", "new mail on account %d", acct);
  }

  // Keep at most MAX_PENDING_PER_ACCOUNT per account, dropping the oldest.
  while (true) {
    int count = 0;
    auto oldest = pending.end();
    for (auto it = pending.begin(); it != pending.end(); ++it) {
      if (it->acct != acct) continue;
      count++;
      if (oldest == pending.end() || it->seq < oldest->seq) oldest = it;
    }
    if (count <= MAX_PENDING_PER_ACCOUNT) break;
    pending.erase(oldest);
    changed = true;
  }

  if (changed) {
    pendingVersion++;
    persist();
  }
  if (added) newMailEvents++;
}

void AppState::clearAll() {
  Guard g;
  if (pending.empty()) return;
  pending.clear();
  pendingVersion++;
  persist();
}

void AppState::addTestMail() {
  Guard g;
  PendingMail p;
  p.acct = 0;
  p.id = "test-" + String(nextSeq);
  p.from = "Mailbox test";
  p.subject = "It works! Press the button to clear me.";
  p.seq = nextSeq++;
  pending.push_back(p);
  pendingVersion++;
  newMailEvents++;
  LOGI("state", "test mail added");
}

void AppState::clearAccount(int acct) {
  Guard g;
  size_t before = pending.size();
  pending.erase(std::remove_if(pending.begin(), pending.end(),
                               [&](const PendingMail& p) { return p.acct == acct; }),
                pending.end());
  if (pending.size() != before) {
    pendingVersion++;
    persist();
  }
}

std::vector<String> AppState::pendingIds(int acct, String* oldestReceived) {
  Guard g;
  std::vector<String> ids;
  if (oldestReceived) *oldestReceived = "";
  for (const PendingMail& p : pending) {
    if (p.acct != acct) continue;
    ids.push_back(p.id);
    if (oldestReceived && p.received.length() &&
        (oldestReceived->isEmpty() || p.received < *oldestReceived))
      *oldestReceived = p.received;
  }
  return ids;
}
