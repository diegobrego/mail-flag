#pragma once
#include <Arduino.h>

#include <utility>
#include <vector>

#include "config.h"

// Unfolded mail headers. Names are lower-case, values are raw (not yet MIME-decoded).
struct HeaderMap {
  std::vector<std::pair<String, String>> items;
  String get(const char* lowerName) const;
  bool has(const char* lowerName) const;
};

HeaderMap parseHeaders(const String& raw);

// Makes sure a string is valid UTF-8; if not, it's treated as Windows-1252 and converted.
String ensureUtf8(const String& s);

// Decodes RFC 2047 encoded-words (=?UTF-8?B?...?=, =?ISO-8859-1?Q?...?=) into UTF-8.
String decodeMimeWords(const String& s);

// Splits a raw From header into a decoded display name and a lower-case address.
void splitFrom(const String& rawFrom, String& name, String& address);

// Turns UTF-8 into text the OLED font can show: Latin-1 letters stay, curly quotes and
// dashes become ASCII, emoji are dropped, whitespace is collapsed.
String displayText(const String& utf8, size_t maxChars = 120);

// Sender lists: comma/space separated, each entry a full address, "@domain" or "domain".
std::vector<String> senderTokens(const String& list);
bool senderInList(const String& address, const String& list);

enum class Verdict : uint8_t { Relevant, Spam, Bulk, IgnoredSender };
Verdict classify(const HeaderMap& h, const String& address, const Account& a);
const char* verdictName(Verdict v);
