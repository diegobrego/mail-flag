#pragma once
#include <Arduino.h>

// Small logging helpers: "[  12345] I wifi  message".
// Never pass passwords or tokens to these.
#define LOG_LINE(lvl, tag, fmt, ...) \
  Serial.printf("[%7lu] %c %-5s " fmt "\n", (unsigned long)millis(), lvl, tag, ##__VA_ARGS__)
#define LOGI(tag, fmt, ...) LOG_LINE('I', tag, fmt, ##__VA_ARGS__)
#define LOGW(tag, fmt, ...) LOG_LINE('W', tag, fmt, ##__VA_ARGS__)
#define LOGE(tag, fmt, ...) LOG_LINE('E', tag, fmt, ##__VA_ARGS__)
