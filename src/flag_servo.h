#pragma once
#include <Arduino.h>

// Moves the flag smoothly, then switches the PWM off so the servo doesn't buzz or jitter.
class FlagServo {
 public:
  void begin(int angle);
  void moveTo(int angle);
  void loop();

 private:
  void attach();
  void detach();
  void write(int angle);

  int cur_ = 0;
  int target_ = 0;
  bool attached_ = false;
  uint32_t lastStep_ = 0;
  uint32_t arrivedAt_ = 0;
};

extern FlagServo flagServo;
