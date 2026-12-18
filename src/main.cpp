// Mail Flag: an ESP32-C3 mailbox whose servo flag goes up when real email arrives.
//
// Tasks:
//   loop task   Wi-Fi manager, button, servo and display (ui.cpp)
//   async_tcp   setup / config web page (web_ui.cpp)
//   mail        IMAP and Microsoft Graph checks, one TLS connection at a time (mail_monitor.cpp)

#include <Arduino.h>
#include <esp_task_wdt.h>

#include "app_state.h"
#include "config.h"
#include "display.h"
#include "log.h"
#include "mail_monitor.h"
#include "ui.h"
#include "web_ui.h"
#include "wifi_manager.h"

static const uint32_t kWatchdogS = 30;

// Why the chip last started, for the log: tells a power dip from a crash.
static const char* resetReasonText() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "restart by the firmware";
    case ESP_RST_PANIC: return "CRASH (see the lines before this one)";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "WATCHDOG (the firmware hung)";
    case ESP_RST_BROWNOUT: return "BROWNOUT (the supply voltage dipped)";
    case ESP_RST_DEEPSLEEP: return "wake from deep sleep";
    case ESP_RST_EXT: return "reset pin";
    default: return "other";
  }
}

static void setupWatchdog() {
#if ESP_IDF_VERSION_MAJOR >= 5
  esp_task_wdt_config_t wdt = {};
  wdt.timeout_ms = kWatchdogS * 1000;
  wdt.idle_core_mask = 0;
  wdt.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&wdt) != ESP_OK) esp_task_wdt_init(&wdt);
#else
  esp_task_wdt_init(kWatchdogS, true);  // reconfigures if already running
#endif
  esp_task_wdt_add(nullptr);  // the loop task
}

void setup() {
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
  Serial.setTxTimeoutMs(0);  // don't stall when no computer is reading the USB serial port
#endif
  delay(300);
  LOGI("main", "Mail Flag %s, started by: %s", FW_VERSION, resetReasonText());

  lockInit();
  cfg.begin();
  app.load();
  uiBegin();
  wifiMgr.begin();
  webBegin();
  setupWatchdog();
  monitorBegin();
}

// Without a screen, the serial monitor is where the hotspot password shows up. A serial
// monitor usually connects after the start-up messages are gone, so they are repeated, and
// pressing Enter in the monitor prints them again.
static void serialInfo() {
  static uint32_t last = 0;
  static String cmd;
  bool asked = false;
  while (Serial.available()) {
    const char ch = Serial.read();
    if (ch != '\n' && ch != '\r') {
      if (cmd.length() < 16) cmd += ch;
      continue;
    }
    // Screen previews for a PC: every frame of the start-up or new-mail animation, or every
    // status screen.
    if (cmd == "splash" || cmd == "newmail" || cmd == "screens") {
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
      Serial.setTxTimeoutMs(200);  // wait for the PC instead of dropping preview data
#endif
      if (cmd == "splash") display.dumpSplash(Serial);
      else if (cmd == "newmail") display.dumpSplash(Serial, "New Mail");
      else uiDumpPreview(Serial);
      Serial.println("FRAMES DONE");
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
      Serial.setTxTimeoutMs(0);
#endif
    } else if (cmd == "testmail") {
      app.addTestMail();
    } else if (cmd.startsWith("tx ")) {
      wifiMgr.testTxPower(cmd.substring(3).toInt());
    } else if (cmd == "radio") {
      wifiMgr.printRadio();
    } else if (cmd == "events") {
      wifiMgr.testLogEvents();
    } else if (cmd == "scan") {
      wifiMgr.requestScan();
    } else if (cmd == "scantest" || cmd == "scantest p") {
      wifiMgr.testScanDirect(cmd == "scantest p");
    } else if (cmd == "rejoin") {
      wifiMgr.testRejoin();
    } else if (cmd == "ap on" || cmd == "ap off") {
      wifiMgr.testHotspot(cmd == "ap on");
    } else {
      asked = true;
    }
    cmd = "";
  }
  const bool repeat = wifiMgr.apActive() && !display.present() && millis() - last >= 10000;
  if (asked || repeat) {
    last = millis();
    wifiMgr.printInfo();
  }
}

void loop() {
  wifiMgr.loop();
  uiLoop();
  serialInfo();
  esp_task_wdt_reset();
  delay(5);
}
