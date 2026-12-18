#pragma once
#include <Arduino.h>

// Length of the letter animation: a letter flies in, wiggles, then slides aside and uncovers a
// text ("Mailbox" at start-up, "New Mail" when mail arrives).
constexpr uint32_t kSplashMs = 3800;

// What the 128x32 OLED should show. The UI builds one of these every loop; the display
// only redraws when it changes (or when text scrolls or the splash animates).
struct Screen {
  enum Kind : uint8_t { Blank, Big, Lines, Hold, Splash };
  Kind kind = Blank;
  String a;              // Big: the text. Lines/Hold: top line. Splash: the text it uncovers.
  String b;              // Lines: bottom line.
  String badge;          // Lines: small text at the right of the top line, e.g. "+2"
  bool smallTop = false; // Lines: smaller font for the top line
  int progress = -1;     // Hold: 0..100
  uint32_t anim = 0;     // Splash: millis() when it started
  bool dim = false;

  bool sameAs(const Screen& o) const {
    return kind == o.kind && a == o.a && b == o.b && badge == o.badge && smallTop == o.smallTop &&
           progress == o.progress && anim == o.anim;
  }
};

// The screen is optional: the device works and can be set up without it. It is looked for
// at start-up and every few seconds after, so it can also be plugged in later. A screen with
// a bad connection is dropped at its first failed transfer and tried again later, so a loose
// wire can't freeze the device.
class Display {
 public:
  void begin();
  void setBrightness(uint8_t level);
  void show(const Screen& s);
  bool present() const { return present_; }

  // For previews on a PC: draws a screen (or every frame of the splash) into the frame buffer
  // and prints it as hex, one "FRAME <name> <1024 hex digits>" line each. Works without a screen.
  void dumpScreen(const Screen& s, const char* name, Print& out);
  void dumpSplash(Print& out, const char* text = nullptr);

 private:
  void checkPresence(uint32_t now);
  void drop(const char* why, uint32_t retryMs);
  void render(uint32_t now);
  void compose(uint32_t now);
  void drawLine(int idx, const String& text, const uint8_t* font, int baseline, int avail, uint32_t now);
  void dumpBuffer(const char* name, Print& out);

  volatile bool present_ = false;
  uint8_t addr_ = 0;
  uint8_t missed_ = 0;
  uint32_t nextProbe_ = 0;
  Screen cur_;
  bool have_ = false;
  bool asleep_ = false;
  bool animating_ = false;
  bool dimmed_ = false;
  uint8_t bright_ = 200;
  int16_t off_[2] = {0, 0};
  uint32_t pauseUntil_[2] = {0, 0};
  uint32_t lastFrame_ = 0;
};

extern Display display;
