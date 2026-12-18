#pragma once
#include <Arduino.h>

#include <vector>

#include "config.h"

// A mail that raised the flag and hasn't been read or acknowledged yet.
struct PendingMail {
  uint8_t acct = 0;
  String id;        // IMAP UID or Graph message id
  String from;      // display-ready sender name
  String subject;   // display-ready subject
  String received;  // Graph receivedDateTime (empty for IMAP)
  uint32_t seq = 0; // arrival order, higher = newer
};

// A new relevant mail found by a check, before it joins the pending list.
struct NewMail {
  String id, from, subject, received;
};

struct AccountStatus {
  bool checked = false;
  bool ok = false;
  bool authError = false;
  bool needSignIn = false;
  uint8_t failStreak = 0;
  String text = "Not checked yet";
  uint32_t lastCheckMs = 0;
};

struct TestResult {
  bool busy = false;
  bool done = false;
  bool ok = false;
  String msg;
};

enum class MsState : uint8_t { Idle, Starting, Waiting, Success, Failed };

// Microsoft device code sign-in in progress (only one at a time).
struct MsFlow {
  MsState state = MsState::Idle;
  int acct = -1;
  String userCode, verificationUri, message, deviceCode;
  uint32_t intervalS = 5;
  uint32_t expiresAtMs = 0;
  uint32_t nextPollMs = 0;
  uint32_t finishedAtMs = 0;
};

// Runtime state shared between the UI loop, the web server and the mail task.
// Every field is protected by Guard (see config.h).
class AppState {
 public:
  std::vector<PendingMail> pending;
  uint32_t pendingVersion = 0;  // bumped on every change to `pending`
  uint32_t newMailEvents = 0;   // bumped when new mail joins `pending`
  uint32_t nextSeq = 1;
  AccountStatus status[MAX_ACCOUNTS];
  TestResult test[MAX_ACCOUNTS];
  MsFlow ms;

  void load();

  // Applies the result of one account check. Takes the lock itself.
  //  fresh        new relevant mails, oldest first
  //  stillUnread  ids of this account's mails that are still unread (nullptr = unknown)
  //  reset        drop everything pending for this account first
  void applyCheck(int acct, const std::vector<NewMail>& fresh, const std::vector<String>* stillUnread,
                  bool reset);
  void clearAll();
  void clearAccount(int acct);
  // A made-up mail, as if it had just arrived: raises the flag and plays the animation, for
  // trying the device out. Not saved, so a restart forgets it. Takes the lock itself.
  void addTestMail();
  std::vector<String> pendingIds(int acct, String* oldestReceived = nullptr);

 private:
  void persist();
};

extern AppState app;
