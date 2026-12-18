#pragma once
#include <Arduino.h>

// Microsoft identity platform, OAuth2 device authorization grant ("device code flow").
// The device shows a short code, you enter it at microsoft.com/devicelogin on any phone or PC.
namespace msauth {

struct DeviceCode {
  String userCode;
  String deviceCode;
  String verificationUri;
  String message;
  uint32_t expiresIn = 900;
  uint32_t interval = 5;
};

struct Tokens {
  String access;
  String refresh;
  uint32_t expiresIn = 3600;
};

enum class PollResult : uint8_t { Pending, SlowDown, Success, Declined, Expired, NetError, Error };
enum class RefreshResult : uint8_t { Ok, NeedSignIn, Error };

bool startDeviceCode(const String& clientId, const String& tenant, DeviceCode& out, String& err);
PollResult pollToken(const String& clientId, const String& tenant, const String& deviceCode, Tokens& t,
                     String& err);
RefreshResult refresh(const String& clientId, const String& tenant, const String& refreshToken, Tokens& t,
                      String& err);

}  // namespace msauth
