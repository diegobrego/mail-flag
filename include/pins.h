#pragma once
// Pin map. The same GPIO numbers work on every supported board; only the printed labels differ.
// See README.md for the wiring tables.
//
//   GPIO   use          XIAO ESP32S3   XIAO ESP32C3   C3 SuperMini / DevKitM
//   4      servo        D3             D2             4
//   5      OLED SDA     D4             D3             5
//   6      OLED SCL     D5             D4             6
//   7      button       D8             D5             7
//
// Avoided on purpose:
//   ESP32-C3  GPIO2, GPIO8, GPIO9 (strapping; GPIO8 = LED, GPIO9 = BOOT on the SuperMini),
//             GPIO18/19 (native USB), GPIO20/21 (UART0), GPIO11-17 (SPI flash)
//   ESP32-S3  GPIO0, GPIO3, GPIO45, GPIO46 (strapping), GPIO19/20 (native USB),
//             GPIO26-37 (flash and PSRAM)

constexpr int PIN_SERVO = 4;     // servo signal (LEDC PWM, 50 Hz). Servo power goes to 5V, not 3V3.
constexpr int PIN_OLED_SDA = 5;  // SSD1306 128x32, I2C data
constexpr int PIN_OLED_SCL = 6;  // SSD1306 128x32, I2C clock
constexpr int PIN_BUTTON = 7;    // push button to GND, internal pull-up, active LOW
