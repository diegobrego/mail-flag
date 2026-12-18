#include "display.h"

#include <U8g2lib.h>
#include <Wire.h>
#include <math.h>

#include "log.h"
#include "pins.h"

Display display;

namespace {

// Set when a transfer to the screen fails. From then on transfers are skipped until the screen
// is set up again: the I2C driver waits about a second on every failed transfer, so with a
// loose wire a single redraw would otherwise freeze the device for a minute.
bool i2cFailed = false;

uint8_t oledByte(u8x8_t* u8x8, uint8_t msg, uint8_t arg_int, void* arg_ptr) {
  switch (msg) {
    case U8X8_MSG_BYTE_INIT:
    case U8X8_MSG_BYTE_SET_DC:
      break;  // Wire is set up in Display::begin()
    case U8X8_MSG_BYTE_START_TRANSFER:
      if (!i2cFailed) Wire.beginTransmission(u8x8_GetI2CAddress(u8x8) >> 1);
      break;
    case U8X8_MSG_BYTE_SEND:
      if (!i2cFailed) Wire.write(static_cast<const uint8_t*>(arg_ptr), arg_int);
      break;
    case U8X8_MSG_BYTE_END_TRANSFER:
      if (!i2cFailed && Wire.endTransmission() != 0) i2cFailed = true;
      break;
    default:
      return 0;
  }
  return 1;
}

// SSD1306 128x32 on hardware I2C, with the fail-fast transfer function above.
class Oled : public U8G2 {
 public:
  Oled() : U8G2() {
    u8g2_Setup_ssd1306_i2c_128x32_univision_f(&u8g2, U8G2_R0, oledByte, u8x8_gpio_and_delay_arduino);
  }
};
Oled oled;

const uint32_t kProbeMs = 3000;   // looking for a screen
const uint32_t kRetryMs = 15000;  // after a screen misbehaved

// The I2C address the screen answers on (most use 0x3C, some 0x3D), or 0 if there is none.
// The chip's internal pull-ups keep the bus idle when nothing is connected, so this fails fast.
uint8_t findScreen() {
  for (uint8_t addr : {0x3C, 0x3D}) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) return addr;
  }
  return 0;
}

// _tf fonts contain Latin-1, so accented letters (á é ñ ü ç ...) render correctly.
#define FONT_BOLD u8g2_font_6x13B_tf
#define FONT_TEXT u8g2_font_6x13_tf
#define FONT_SMALL u8g2_font_5x8_tf
#define FONT_BIG u8g2_font_helvB18_tf
#define FONT_MID u8g2_font_helvB14_tf

const int kGap = 30;           // pixels between the end and the restart of scrolling text
const uint32_t kFrameMs = 33;  // ~30 fps while animating
const uint32_t kPauseMs = 1500;

// ------------------------------------------------------------------ start-up animation

const char* const kName = "Mailbox";  // at start-up; new mail uncovers "New Mail"
const float kPi = 3.14159265f;
const uint32_t kFlyMs = 550;        // letter flies in from the right
const uint32_t kSlideStart = 1650;  // after wiggling, it slides to the left...
const uint32_t kSlideEnd = 2350;    // ...uncovering the name; then the last frame holds
const float kHomeX = 64, kHomeY = 16, kEndX = 16;

float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
float easeOut(float p) { p = 1 - p; return 1 - p * p * p; }
float easeInOut(float p) { return p < 0.5f ? 4 * p * p * p : 1 - powf(-2 * p + 2, 3) / 2; }
int px(float v) { return (int)lroundf(v); }

// u8g2 takes unsigned coordinates for lines, so skip the (rare) ones that leave the top/left.
void line(int x0, int y0, int x1, int y1) {
  if (x0 >= 0 && y0 >= 0 && x1 >= 0 && y1 >= 0) oled.drawLine(x0, y0, x1, y1);
}

// Fills a convex four-sided shape row by row: clean edges at any angle, unlike two triangles.
void fillQuad(const float* xs, const float* ys) {
  float top = ys[0], bottom = ys[0];
  for (int i = 1; i < 4; i++) {
    top = fminf(top, ys[i]);
    bottom = fmaxf(bottom, ys[i]);
  }
  for (int y = max(0, (int)ceilf(top - 0.5f)); y <= min(31, (int)floorf(bottom - 0.5f)); y++) {
    const float yc = y + 0.5f;  // pixel centre
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < 4; i++) {
      const int j = (i + 1) % 4;
      const float y0 = ys[i], y1 = ys[j];
      if (y0 == y1 || yc < fminf(y0, y1) || yc > fmaxf(y0, y1)) continue;
      const float x = xs[i] + (yc - y0) * (xs[j] - xs[i]) / (y1 - y0);
      lo = fminf(lo, x);
      hi = fmaxf(hi, x);
    }
    const int a = max(0, (int)ceilf(lo - 0.5f)), b = min(127, (int)floorf(hi - 0.5f));
    if (b >= a) oled.drawHLine(a, y, b - a + 1);
  }
}

// A filled envelope, 27x19, centred on (cx, cy) and turned by `a` radians.
void drawLetter(float cx, float cy, float a) {
  const float hw = 13.5f, hh = 9.5f;
  const float c = cosf(a), s = sinf(a);
  auto X = [&](float x, float y) { return cx + x * c - y * s; };
  auto Y = [&](float x, float y) { return cy + x * s + y * c; };
  const float xs[4] = {X(-hw, -hh), X(hw, -hh), X(hw, hh), X(-hw, hh)};  // TL, TR, BR, BL
  const float ys[4] = {Y(-hw, -hh), Y(hw, -hh), Y(hw, hh), Y(-hw, hh)};
  oled.setDrawColor(1);
  fillQuad(xs, ys);
  // The flap, cut out of the white body; starts one pixel in, so a white rim stays on top.
  const float fx0 = X(-hw + 1, -hh + 1), fy0 = Y(-hw + 1, -hh + 1);
  const float fx1 = X(hw - 1, -hh + 1), fy1 = Y(hw - 1, -hh + 1);
  const float tx = X(0, 2), ty = Y(0, 2);
  oled.setDrawColor(0);
  line(px(fx0 - 0.5f), px(fy0 - 0.5f), px(tx - 0.5f), px(ty - 0.5f));
  line(px(tx - 0.5f), px(ty - 0.5f), px(fx1 - 0.5f), px(fy1 - 0.5f));
  oled.setDrawColor(1);
}

void drawSplash(uint32_t t, const char* text) {
  float cx = kHomeX, cy = kHomeY, a = 0;
  if (t < kFlyMs) {
    // Fly in from the right along a slight arc, nose down, with speed lines behind it.
    const float p = easeOut(clamp01(t / (float)kFlyMs));
    cx = 150 + (kHomeX - 150) * p;
    cy = kHomeY - 3 * (1 - p);
    a = -0.22f * (1 - p);
    const int len = px(16 * (1 - p));
    if (len > 1) {
      oled.drawHLine(px(cx + 17), px(cy - 4), len);
      oled.drawHLine(px(cx + 20), px(cy + 1), len + 4);
      oled.drawHLine(px(cx + 17), px(cy + 6), len);
    }
  } else if (t < kSlideStart) {
    // Land and wiggle, dying out.
    const float w = (t - kFlyMs) / 1000.0f;
    a = 0.30f * sinf(2 * kPi * 3.2f * w) * expf(-3.2f * w);
    cy = kHomeY - 1.5f * fabsf(sinf(2 * kPi * 1.6f * w)) * expf(-5 * w);
  } else {
    // Slide to the left; the name spreads out from behind the letter.
    const float p = easeInOut(clamp01((t - kSlideStart) / (float)(kSlideEnd - kSlideStart)));
    cx = kHomeX + (kEndX - kHomeX) * p;
    // The biggest font that fits beside the letter ("Mailbox" does in 18 px, "New Mail" in 14).
    oled.setFont(FONT_BIG);
    int w = oled.getUTF8Width(text);
    int base = 25;
    if (w > 95) {
      oled.setFont(FONT_MID);
      w = oled.getUTF8Width(text);
      base = 23;
    }
    const int tx = 32 + (96 - w) / 2;
    const float moved = kHomeX - cx;
    const int left = max(px(cx + 14), 0);
    const int right = min(px(kHomeX + 14 + moved * 1.4f), 128);
    if (p >= 1) {
      oled.drawUTF8(tx, base, text);
    } else if (right > left) {
      oled.setClipWindow(left, 0, right, 32);
      oled.drawUTF8(tx, base, text);
      oled.setMaxClipWindow();
    }
  }
  drawLetter(cx, cy, a);
}

}  // namespace

// ------------------------------------------------------------------ Display

void Display::begin() {
  Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
  Wire.setClock(400000);
  checkPresence(millis());
  if (!present_)
    LOGW("oled", "no screen on SDA=GPIO%d SCL=GPIO%d, carrying on without it", PIN_OLED_SDA, PIN_OLED_SCL);
}

void Display::drop(const char* why, uint32_t retryMs) {
  present_ = false;
  missed_ = 0;
  nextProbe_ = millis() + retryMs;
  LOGW("oled", "%s", why);
}

void Display::checkPresence(uint32_t now) {
  const uint32_t t0 = millis();
  const uint8_t addr = findScreen();
  const bool slow = millis() - t0 > 200;  // a stuck bus makes every transfer take ~1 s
  nextProbe_ = millis() + kProbeMs;
  if (addr && !present_) {
    i2cFailed = false;
    oled.setI2CAddress(addr << 1);  // U8g2 wants the 8-bit form
    oled.begin();
    if (i2cFailed) {
      drop("screen answers but drawing fails: check the SDA/SCL wires", kRetryMs);
      return;
    }
    oled.enableUTF8Print();
    oled.setContrast(bright_);
    addr_ = addr;
    dimmed_ = false;
    asleep_ = false;
    have_ = false;  // the next show() draws the current screen
    missed_ = 0;
    present_ = true;
    LOGI("oled", "screen found at 0x%02X", addr);
  } else if (addr) {
    missed_ = 0;
  } else if (present_ && ++missed_ >= 2) {  // two misses in a row, not just a glitch
    drop("screen stopped answering", kProbeMs);
  } else if (!present_ && slow) {
    nextProbe_ = millis() + kRetryMs;  // don't stall the device every few seconds
  }
}

void Display::setBrightness(uint8_t level) {
  if (level == bright_) return;
  bright_ = level;
  if (present_ && !dimmed_) oled.setContrast(bright_);
}

void Display::show(const Screen& s) {
  const uint32_t now = millis();
  if ((int32_t)(now - nextProbe_) >= 0) checkPresence(now);
  if (!present_) return;
  bool redraw = false;
  if (!have_ || !s.sameAs(cur_)) {
    cur_ = s;
    have_ = true;
    off_[0] = off_[1] = 0;
    pauseUntil_[0] = pauseUntil_[1] = now + kPauseMs;
    redraw = true;
  }
  if (s.dim != dimmed_) {
    dimmed_ = s.dim;
    oled.setContrast(dimmed_ ? 1 : bright_);
  }

  if (cur_.kind == Screen::Blank) {
    if (!asleep_) {
      oled.clearBuffer();
      oled.sendBuffer();
      oled.setPowerSave(1);  // panel off: saves power and the OLED
      asleep_ = true;
    }
  } else {
    if (asleep_) {
      oled.setPowerSave(0);
      asleep_ = false;
      redraw = true;
    }
    if (redraw || (animating_ && now - lastFrame_ >= kFrameMs)) {
      render(now);
      lastFrame_ = now;
    }
  }
  if (i2cFailed) drop("screen stopped responding while drawing: check the SDA/SCL wires", kRetryMs);
}

// Draws one line; if it's wider than `avail` it scrolls like a marquee.
void Display::drawLine(int idx, const String& text, const uint8_t* font, int baseline, int avail,
                       uint32_t now) {
  if (!text.length()) return;
  oled.setFont(font);
  const int w = oled.getUTF8Width(text.c_str());
  oled.setClipWindow(0, 0, avail, 32);
  if (w <= avail) {
    oled.drawUTF8(0, baseline, text.c_str());
  } else {
    animating_ = true;
    const int x = -off_[idx];
    oled.drawUTF8(x, baseline, text.c_str());
    oled.drawUTF8(x + w + kGap, baseline, text.c_str());
    if ((int32_t)(now - pauseUntil_[idx]) >= 0) {
      off_[idx] += 1;
      if (off_[idx] >= w + kGap) {
        off_[idx] = 0;
        pauseUntil_[idx] = now + kPauseMs;
      }
    }
  }
  oled.setMaxClipWindow();
}

// Draws cur_ and sends it.
void Display::render(uint32_t now) {
  compose(now);
  oled.sendBuffer();
}

// Draws cur_ into the frame buffer.
void Display::compose(uint32_t now) {
  animating_ = false;
  oled.clearBuffer();
  switch (cur_.kind) {
    case Screen::Big: {
      oled.setFont(FONT_BIG);
      int w = oled.getUTF8Width(cur_.a.c_str());
      oled.drawUTF8(w < 128 ? (128 - w) / 2 : 0, 25, cur_.a.c_str());
      break;
    }
    case Screen::Lines: {
      int badgeW = 0;
      if (cur_.badge.length()) {
        oled.setFont(FONT_BOLD);
        badgeW = oled.getUTF8Width(cur_.badge.c_str()) + 4;
      }
      if (cur_.smallTop) drawLine(0, cur_.a, FONT_SMALL, 8, 128 - badgeW, now);
      else drawLine(0, cur_.a, FONT_BOLD, 12, 128 - badgeW, now);
      if (badgeW) {
        oled.setFont(FONT_BOLD);
        oled.drawUTF8(128 - badgeW + 4, 12, cur_.badge.c_str());
      }
      drawLine(1, cur_.b, cur_.smallTop ? FONT_BOLD : FONT_TEXT, 28, 128, now);
      break;
    }
    case Screen::Hold: {
      oled.setFont(FONT_BOLD);
      int w = oled.getUTF8Width(cur_.a.c_str());
      oled.drawUTF8(w < 128 ? (128 - w) / 2 : 0, 12, cur_.a.c_str());
      oled.drawFrame(0, 20, 128, 10);
      int p = constrain(cur_.progress, 0, 100);
      if (p > 0) oled.drawBox(2, 22, (124 * p) / 100, 6);
      break;
    }
    case Screen::Splash: {
      const uint32_t t = now - cur_.anim;
      drawSplash(t < kSplashMs ? t : kSplashMs, cur_.a.length() ? cur_.a.c_str() : kName);
      animating_ = t < kSplashMs;
      break;
    }
    case Screen::Blank:
      break;
  }
}

// ------------------------------------------------------------------ previews

void Display::dumpBuffer(const char* name, Print& out) {
  static const char hex[] = "0123456789abcdef";
  static char line[1025];
  const uint8_t* b = oled.getBufferPtr();
  for (int i = 0; i < 512; i++) {
    line[2 * i] = hex[b[i] >> 4];
    line[2 * i + 1] = hex[b[i] & 15];
  }
  line[1024] = 0;
  out.print("FRAME ");
  out.print(name);
  out.print(' ');
  out.println(line);
}

void Display::dumpScreen(const Screen& s, const char* name, Print& out) {
  const uint32_t now = millis();
  cur_ = s;
  if (cur_.kind == Screen::Splash) cur_.anim = now - kSplashMs;  // its last frame
  off_[0] = off_[1] = 0;
  pauseUntil_[0] = pauseUntil_[1] = now + 60000;  // long text: show its start
  compose(now);
  dumpBuffer(name, out);
  have_ = false;  // the next show() redraws the real screen
}

void Display::dumpSplash(Print& out, const char* text) {
  char name[24];
  for (uint32_t t = 0; t <= kSplashMs; t += 40) {
    oled.clearBuffer();
    drawSplash(t, text ? text : kName);
    snprintf(name, sizeof(name), "splash_%04u", (unsigned)t);
    dumpBuffer(name, out);
  }
  have_ = false;
}
