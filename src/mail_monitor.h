#pragma once
#include <Arduino.h>

// The mail task: checks every account in turn on its own FreeRTOS task, so TLS handshakes
// never freeze the button, servo or display. It also runs connection tests and the
// Microsoft sign-in, so only one TLS connection is open at a time.
enum class MonCmd : uint8_t { CheckNow, Test, MsStart, MsCancel };

void monitorBegin();
void monitorSend(MonCmd cmd, int acct = -1);
