#include "net_util.h"

#include <HTTPClient.h>
#include <time.h>

#include "log.h"

// The root certificate bundle that ESP-IDF builds into the firmware
// (CONFIG_MBEDTLS_CERTIFICATE_BUNDLE, the same list Mozilla ships).
extern const uint8_t x509_crt_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t x509_crt_bundle_end[] asm("_binary_x509_crt_bundle_end");

void tlsSetup(WiFiClientSecure& c) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  c.setCACertBundle(x509_crt_bundle_start, x509_crt_bundle_end - x509_crt_bundle_start);
#else
  c.setCACertBundle(x509_crt_bundle_start);
#endif
  c.setHandshakeTimeout(20);  // seconds
}

bool timeIsValid() { return time(nullptr) > 1704067200; }  // after 2024-01-01

String urlEncode(const String& s) {
  static const char* hex = "0123456789ABCDEF";
  String out;
  out.reserve(s.length() * 3 / 2);
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = s[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += char(c);
    } else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 15];
    }
  }
  return out;
}

static bool request(bool post, const String& url, const String& body, const HttpHeaders& headers,
                    HttpResult& r) {
  r = HttpResult();
  WiFiClientSecure client;
  tlsSetup(client);
  HTTPClient http;
  http.setConnectTimeout(15000);
  http.setTimeout(15000);
  http.setReuse(false);
  if (!http.begin(client, url)) {
    r.error = "Bad URL";
    return false;
  }
  for (const auto& h : headers) http.addHeader(h.first, h.second);
  if (post) http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  int code = post ? http.POST(body) : http.GET();
  if (code <= 0) {
    r.error = "Network error: " + HTTPClient::errorToString(code);
    char buf[96];
    if (client.lastError(buf, sizeof(buf)) != 0) r.error += String(" (") + buf + ")";
    http.end();
    return false;
  }
  r.code = code;
  r.body = http.getString();
  http.end();
  return true;
}

bool httpPostForm(const String& url, const String& body, HttpResult& r) {
  return request(true, url, body, {}, r);
}

bool httpGet(const String& url, const HttpHeaders& headers, HttpResult& r) {
  return request(false, url, String(), headers, r);
}
