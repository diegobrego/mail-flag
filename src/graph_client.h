#pragma once
#include <Arduino.h>

#include <vector>

// Microsoft Graph, read-only (Mail.Read). Used for Outlook / Hotmail / Microsoft 365.
namespace graph {

struct Message {
  String id;
  String subject;
  String fromName;
  String fromAddr;
  String received;        // "2026-12-17T10:23:45Z"
  String classification;  // "focused" or "other"
};

// All calls return false on failure; httpCode is 401 when the access token must be refreshed.
bool getMe(const String& token, String& email, int& httpCode, String& err);
bool newestReceived(const String& token, String& received, int& httpCode, String& err);
// Unread inbox mail received at or after `since`, newest first. `truncated` = there was more.
bool listUnread(const String& token, const String& since, std::vector<Message>& out, bool& truncated,
                int& httpCode, String& err);
// Returns the anti-newsletter headers of one message as "Name: value" lines.
bool getFilterHeaders(const String& token, const String& id, String& raw, int& httpCode, String& err);

}  // namespace graph
