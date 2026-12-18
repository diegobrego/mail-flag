#pragma once
#include <Arduino.h>

// What a press did, decided when the button is released:
//   < 1 s     Short      lower the flag
//   1-2 s     None       (changed your mind)
//   2-5 s     ShowIp
//   5-10 s    WifiSetup  open the setup hotspot without erasing anything
//   10 s +    Reset      factory reset
enum class ButtonEvent : uint8_t { None, Short, ShowIp, WifiSetup, Reset };

class Button {
 public:
  void begin();
  void loop();
  ButtonEvent take();      // returns and clears the last event
  uint32_t heldMs() const; // 0 when not pressed

 private:
  bool raw_ = false;
  bool stable_ = false;
  uint32_t changedAt_ = 0;
  uint32_t pressedAt_ = 0;
  ButtonEvent ev_ = ButtonEvent::None;
};

extern Button button;
