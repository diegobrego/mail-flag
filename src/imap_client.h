#pragma once
#include <Arduino.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>

#include <functional>
#include <vector>

// A small IMAP client that only does what the mail flag needs, and is read-only on purpose:
// mailboxes are opened with EXAMINE and headers are fetched with BODY.PEEK, so nothing
// is ever marked as read.
class ImapClient {
 public:
  ImapClient() = default;
  ~ImapClient();
  ImapClient(const ImapClient&) = delete;
  ImapClient& operator=(const ImapClient&) = delete;

  bool connect(const String& host, uint16_t port, bool ssl);
  bool login(const String& user, const String& pass);
  bool statusUnseen(const char* mailbox, uint32_t& unseen);
  bool examine(const char* mailbox, uint32_t& uidValidity, uint32_t& uidNext);
  bool uidSearch(const String& criteria, std::vector<uint32_t>& out);
  bool fetchHeaders(uint32_t uid, const char* fields, String& headers);
  void logout();

  bool hasCapability(const char* cap) const;
  bool authFailed() const { return authFailed_; }
  const String& error() const { return err_; }

  static String quote(const String& s);

 private:
  using Untagged = std::function<void(const String& line, const String& literal)>;
  bool command(const String& cmd, Untagged onUntagged = nullptr);
  bool readLine(String& line);
  bool readLiteral(size_t n, String& out);
  int readByte();
  void parseCaps(const String& line);

  Client* client_ = nullptr;
  WiFiClientSecure* tls_ = nullptr;
  WiFiClient* plain_ = nullptr;
  uint32_t tag_ = 0;
  String caps_;
  String err_;
  bool authFailed_ = false;

  uint8_t buf_[512];
  size_t bufLen_ = 0;
  size_t bufPos_ = 0;

  static constexpr size_t kMaxLine = 16384;
  static constexpr size_t kMaxLiteral = 16384;
  static constexpr uint32_t kTimeoutMs = 15000;
};
