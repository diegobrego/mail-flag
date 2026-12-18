#include "ms_oauth.h"

#include <ArduinoJson.h>

#include "log.h"
#include "net_util.h"

namespace msauth {

// Read-only mail access plus a refresh token (offline_access).
static const char* kScope =
    "offline_access https://graph.microsoft.com/Mail.Read https://graph.microsoft.com/User.Read";

static String authority(const String& tenant) {
  return "https://login.microsoftonline.com/" + (tenant.length() ? tenant : String("common")) +
         "/oauth2/v2.0/";
}

// Turns a Microsoft error response into one short, useful line.
static String describeError(JsonDocument& d, int httpCode) {
  String code = d["error"] | "";
  String desc = d["error_description"] | "";
  int cut = desc.indexOf("\r\n");
  if (cut < 0) cut = desc.indexOf(" Trace ID");
  if (cut > 0) desc = desc.substring(0, cut);

  if (desc.indexOf("AADSTS7000218") >= 0)
    return "In your app registration, set 'Allow public client flows' to Yes.";
  if (desc.indexOf("AADSTS700016") >= 0)
    return "Microsoft doesn't know this client ID. Check the Application (client) ID.";
  if (desc.indexOf("AADSTS50059") >= 0 || desc.indexOf("AADSTS90002") >= 0)
    return "Tenant not found. Use 'common' unless you know you need something else.";
  if (desc.indexOf("AADSTS50194") >= 0 || desc.indexOf("AADSTS9002331") >= 0)
    return "The app registration doesn't allow this kind of account. Set supported account types to "
           "'any organizational directory and personal Microsoft accounts'.";
  if (desc.indexOf("AADSTS65001") >= 0)
    return "Consent is missing. For a work account, your IT admin may have to approve the app.";

  String out = code.length() ? code : "HTTP " + String(httpCode);
  if (desc.length()) out += ": " + desc.substring(0, 160);
  return out;
}

bool startDeviceCode(const String& clientId, const String& tenant, DeviceCode& out, String& err) {
  HttpResult r;
  String body = "client_id=" + urlEncode(clientId) + "&scope=" + urlEncode(kScope);
  if (!httpPostForm(authority(tenant) + "devicecode", body, r)) {
    err = r.error;
    return false;
  }
  JsonDocument d;
  if (deserializeJson(d, r.body)) {
    err = "Unexpected answer from Microsoft (HTTP " + String(r.code) + ")";
    return false;
  }
  if (r.code != 200) {
    err = describeError(d, r.code);
    return false;
  }
  out.userCode = d["user_code"] | "";
  out.deviceCode = d["device_code"] | "";
  out.verificationUri = d["verification_uri"] | "https://microsoft.com/devicelogin";
  out.message = d["message"] | "";
  out.expiresIn = d["expires_in"] | 900;
  out.interval = d["interval"] | 5;
  if (!out.userCode.length() || !out.deviceCode.length()) {
    err = "Microsoft didn't return a code";
    return false;
  }
  return true;
}

static void readTokens(JsonDocument& d, Tokens& t) {
  t.access = d["access_token"] | "";
  t.refresh = d["refresh_token"] | "";
  t.expiresIn = d["expires_in"] | 3600;
}

PollResult pollToken(const String& clientId, const String& tenant, const String& deviceCode, Tokens& t,
                     String& err) {
  HttpResult r;
  String body = "grant_type=urn%3Aietf%3Aparams%3Aoauth%3Agrant-type%3Adevice_code&client_id=" +
                urlEncode(clientId) + "&device_code=" + urlEncode(deviceCode);
  if (!httpPostForm(authority(tenant) + "token", body, r)) {
    err = r.error;
    return PollResult::NetError;
  }
  JsonDocument d;
  if (deserializeJson(d, r.body)) {
    err = "Unexpected answer from Microsoft (HTTP " + String(r.code) + ")";
    return PollResult::NetError;
  }
  if (r.code == 200) {
    readTokens(d, t);
    if (!t.access.length() || !t.refresh.length()) {
      err = "Microsoft didn't return a refresh token (is offline_access allowed?)";
      return PollResult::Error;
    }
    return PollResult::Success;
  }
  String e = d["error"] | "";
  if (e == "authorization_pending") return PollResult::Pending;
  if (e == "slow_down") return PollResult::SlowDown;
  if (e == "authorization_declined") return PollResult::Declined;
  if (e == "expired_token" || e == "code_expired") return PollResult::Expired;
  err = describeError(d, r.code);
  return PollResult::Error;
}

RefreshResult refresh(const String& clientId, const String& tenant, const String& refreshToken, Tokens& t,
                      String& err) {
  HttpResult r;
  String body = "grant_type=refresh_token&client_id=" + urlEncode(clientId) +
                "&refresh_token=" + urlEncode(refreshToken) + "&scope=" + urlEncode(kScope);
  if (!httpPostForm(authority(tenant) + "token", body, r)) {
    err = r.error;
    return RefreshResult::Error;
  }
  JsonDocument d;
  if (deserializeJson(d, r.body)) {
    err = "Unexpected answer from Microsoft (HTTP " + String(r.code) + ")";
    return RefreshResult::Error;
  }
  if (r.code == 200) {
    readTokens(d, t);
    if (!t.refresh.length()) t.refresh = refreshToken;
    return t.access.length() ? RefreshResult::Ok : RefreshResult::Error;
  }
  String e = d["error"] | "";
  err = describeError(d, r.code);
  // invalid_grant: password changed, access revoked or the token expired. A new sign-in is needed.
  if (e == "invalid_grant" || e == "interaction_required") return RefreshResult::NeedSignIn;
  return RefreshResult::Error;
}

}  // namespace msauth
