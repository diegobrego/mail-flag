#include "button.h"

#include "pins.h"

Button button;

static const uint32_t kDebounceMs = 30;

void Button::begin() {
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  raw_ = stable_ = digitalRead(PIN_BUTTON) == LOW;
  // Held down at power-on: ignore until it's released once.
  pressedAt_ = stable_ ? UINT32_MAX : 0;
}

void Button::loop() {
  const uint32_t now = millis();
  const bool pressed = digitalRead(PIN_BUTTON) == LOW;
  if (pressed != raw_) {
    raw_ = pressed;
    changedAt_ = now;
  }
  if (raw_ == stable_ || now - changedAt_ < kDebounceMs) return;
  stable_ = raw_;
  if (stable_) {
    pressedAt_ = now;
    return;
  }
  if (pressedAt_ == UINT32_MAX) return;  // was held at power-on
  const uint32_t held = now - pressedAt_;
  if (held < 1000) ev_ = ButtonEvent::Short;
  else if (held < 2000) ev_ = ButtonEvent::None;
  else if (held < 5000) ev_ = ButtonEvent::ShowIp;
  else if (held < 10000) ev_ = ButtonEvent::WifiSetup;
  else ev_ = ButtonEvent::Reset;
}

ButtonEvent Button::take() {
  ButtonEvent e = ev_;
  ev_ = ButtonEvent::None;
  return e;
}

uint32_t Button::heldMs() const {
  if (!stable_ || pressedAt_ == UINT32_MAX) return 0;
  return millis() - pressedAt_;
}
