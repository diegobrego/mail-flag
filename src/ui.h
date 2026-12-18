#pragma once
#include <Arduino.h>

// The device's behavior: button, flag and screen. Runs on the Arduino loop task.
void uiBegin();
void uiLoop();

// Safe to call from the web server.
void uiRequestAck();    // same as a short button press
void uiRequestReset();  // factory reset
void uiServoTest(int angle);

// Prints every status screen with sample data as "FRAME <name> <hex>" lines, for a preview on
// a PC (serial command "screens"). Loop task only.
void uiDumpPreview(Print& out);
