#include "flag_servo.h"

#include "pins.h"

FlagServo flagServo;

// 50 Hz with 14-bit resolution: one step = 20000 us / 16384 = ~1.22 us.
static const int kFreq = 50;
static const int kBits = 14;
static const int kMinUs = 500;   // 0 degrees
static const int kMaxUs = 2400;  // 180 degrees
static const uint32_t kStepMs = 15;
static const int kStepDeg = 2;
static const uint32_t kHoldMs = 500;  // keep driving this long after arriving, then let go

#if ESP_ARDUINO_VERSION_MAJOR < 3
static const int kChannel = 0;
#endif

void FlagServo::attach() {
  if (attached_) return;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PIN_SERVO, kFreq, kBits);
#else
  ledcSetup(kChannel, kFreq, kBits);
  ledcAttachPin(PIN_SERVO, kChannel);
#endif
  attached_ = true;
}

void FlagServo::detach() {
  if (!attached_) return;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcDetach(PIN_SERVO);
#else
  ledcDetachPin(PIN_SERVO);
#endif
  pinMode(PIN_SERVO, OUTPUT);
  digitalWrite(PIN_SERVO, LOW);
  attached_ = false;
}

void FlagServo::write(int angle) {
  uint32_t us = kMinUs + (uint32_t)angle * (kMaxUs - kMinUs) / 180;
  uint32_t duty = us * ((1UL << kBits) - 1) / (1000000UL / kFreq);
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(PIN_SERVO, duty);
#else
  ledcWrite(kChannel, duty);
#endif
}

void FlagServo::begin(int angle) {
  cur_ = target_ = constrain(angle, 0, 180);
  attach();
  write(cur_);
  arrivedAt_ = millis();
}

void FlagServo::moveTo(int angle) { target_ = constrain(angle, 0, 180); }

void FlagServo::loop() {
  const uint32_t now = millis();
  if (cur_ != target_) {
    if (!attached_) {
      attach();
      write(cur_);
      lastStep_ = now;
      return;
    }
    if (now - lastStep_ < kStepMs) return;
    lastStep_ = now;
    int diff = target_ - cur_;
    cur_ += diff > kStepDeg ? kStepDeg : diff < -kStepDeg ? -kStepDeg : diff;
    write(cur_);
    if (cur_ == target_) arrivedAt_ = now;
  } else if (attached_ && now - arrivedAt_ > kHoldMs) {
    detach();
  }
}
