#pragma once
#include <Arduino.h>
#include <WiFiClientSecure.h>

#include <utility>
#include <vector>

// Verifies server certificates with the ESP32's built-in root CA bundle. Never insecure.
void tlsSetup(WiFiClientSecure& c);

// True once NTP has set the clock (needed for certificate date checks).
bool timeIsValid();

String urlEncode(const String& s);

struct HttpResult {
  int code = 0;
  String body;
  String error;
};
using HttpHeaders = std::vector<std::pair<String, String>>;

// HTTPS helpers. Return false only on network errors; check r.code for HTTP errors.
bool httpPostForm(const String& url, const String& body, HttpResult& r);
bool httpGet(const String& url, const HttpHeaders& headers, HttpResult& r);
