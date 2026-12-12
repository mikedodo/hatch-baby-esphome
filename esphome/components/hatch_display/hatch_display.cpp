#include "hatch_display.h"

#include <cstdio>
#include <cstring>

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::hatch_display {

static const char *const TAG = "hatch_display";

static const uint8_t FRAME_DIGITS = 0x08, FRAME_BRIGHTNESS = 0x18;
static const uint8_t MISC_COLON = 0x01;
static const uint8_t SEG_DP = 0x80;
// Stock waits for TX done plus 10 ticks after every frame; 100 ms covers a 100 Hz tick.
static const uint32_t FRAME_GAP_MS = 100;
// How often what is shown is sent again unchanged (see last_brightness_ms_).
static const uint32_t REFRESH_MS = 30000;
static const uint32_t SCROLL_STEP_MS = 500;
static const uint32_t SCROLL_START_PAUSE_MS = 2000;
static const uint32_t SCROLL_END_PAUSE_MS = 2000;

// Stock font, ASCII 0x20..0x7E (firmware table at 0x3f486910).
static const uint8_t FONT[95] = {
    0x00, 0x86, 0x22, 0x7e, 0x6d, 0xd2, 0x46, 0x20, 0x29, 0x0b, 0x21, 0x70, 0x10, 0x40, 0x80, 0x52,  // ' '../
    0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f, 0x09, 0x0d, 0x61, 0x48, 0x43, 0xd3,  // 0..?
    0x5f, 0x77, 0x7c, 0x39, 0x5e, 0x79, 0x71, 0x3d, 0x76, 0x30, 0x1e, 0x75, 0x38, 0x15, 0x37, 0x3f,  // @..O
    0x73, 0x6b, 0x33, 0x6d, 0x78, 0x3e, 0x3e, 0x2a, 0x76, 0x6e, 0x5b, 0x39, 0x64, 0x0f, 0x23, 0x08,  // P.._
    0x02, 0x5f, 0x7c, 0x58, 0x5e, 0x7b, 0x71, 0x6f, 0x74, 0x10, 0x0c, 0x75, 0x30, 0x14, 0x54, 0x5c,  // `..o
    0x73, 0x67, 0x50, 0x6d, 0x78, 0x1c, 0x1c, 0x14, 0x76, 0x6e, 0x5b, 0x46, 0x30, 0x70, 0x01,        // p..~
};
// Brightness bytes for level 0..15 (stock table at 0x3f432e0c). Level 0 is brightest, 15 is off.
static const uint8_t BRIGHTNESS[16] = {0xfe, 0x7e, 0xbe, 0x3e, 0xde, 0x5e, 0x9e, 0x1e,
                                       0xee, 0x6e, 0xae, 0x2e, 0xce, 0x4e, 0x8e, 0x0e};

// The 21 steps the stock firmware uses for its clock setting (index = setting x 21 / 65536; table at 0x3f41a9d7,
// read out by the owner), dimmest first. The upper fifteen are the lit levels of the table above.
static const uint8_t BRIGHTNESS_STEP[21] = {0x88, 0x84, 0x8c, 0x82, 0x8a, 0x86, 0x8e, 0x4e, 0xce, 0x2e, 0xae,
                                            0x6e, 0xee, 0x1e, 0x9e, 0x5e, 0xde, 0x3e, 0xbe, 0x7e, 0xfe};

#ifdef USE_HATCH_DISPLAY_BABY
static char baby_char(char c) {
  if (c >= 'a' && c <= 'z')
    return static_cast<char>(c - ('a' - 'A'));
  return (c >= 0x20 && c <= 0x7e) ? c : ' ';
}
#endif

static uint8_t encode(char c) { return (c >= 0x20 && c <= 0x7e) ? FONT[c - 0x20] : 0x00; }

void HatchDisplay::setup() {
  // The display stays dark until it gets a brightness frame. Blank it first, as stock does.
  this->send_digits_();
  this->set_brightness(this->brightness_);
}

void HatchDisplay::loop() {
  uint32_t now = millis();
  if (this->overlay_active_) {
    if (this->overlay_scrolling_) {
      char *och = nullptr;
#ifdef USE_HATCH_DISPLAY_BABY
      och = this->overlay_chars_;
#endif
      if (!this->advance_scroll_(this->overlay_scroll_, this->overlay_segs_, now, false, och))
        this->finish_overlay_();
      else if (this->overlay_scroll_.frame_pending)
        this->overlay_dirty_ = true;
    } else if (this->overlay_duration_ms_ != 0 && now - this->overlay_started_ms_ >= this->overlay_duration_ms_) {
      this->finish_overlay_();
    }
  }
  if (!this->overlay_active_ && this->scrolling_text_) {
    char *ch = nullptr;
#ifdef USE_HATCH_DISPLAY_BABY
    ch = this->chars_;
#endif
    this->advance_scroll_(this->scroll_, this->segs_, now, true, ch);
    if (this->scroll_.frame_pending)
      this->send_digits_();
  }
  // Not while a text scrolls or something is shown over the clock: those send frames of their own all the time.
  if (this->brightness_sent_ && now - this->last_brightness_ms_ >= REFRESH_MS)
    this->brightness_dirty_ = true;
  if (this->digits_sent_ && !this->overlay_active_ && !this->scrolling_text_ && now - this->last_digits_ms_ >= REFRESH_MS)
    this->digits_dirty_ = true;
  bool send_digits = this->overlay_active_ ? this->overlay_dirty_ : this->digits_dirty_;
  if (!send_digits && !this->brightness_dirty_)
    return;
  if (now - this->last_frame_ms_ < FRAME_GAP_MS)
    return;
  // Digits first, so the display is blanked before its first brightness frame lights it at boot. After that, when
  // both wait, the kind that was not sent last goes: a readout that changes with every frame (a held button's
  // number) would otherwise keep a new brightness waiting for as long as the button is held.
  if (send_digits && this->brightness_dirty_ && this->last_was_digits_)
    send_digits = false;
  this->last_was_digits_ = send_digits;
  if (send_digits) {
#ifdef USE_HATCH_DISPLAY_BABY
    const char *chars = this->overlay_active_ ? this->overlay_chars_ : this->chars_;
    const bool colon = this->overlay_active_ ? this->overlay_colon_ : ((this->misc_ & MISC_COLON) != 0);
    if (this->baby_ != nullptr)
      this->baby_->write_display_chars(chars, colon);
#else
    const uint8_t *segs = this->overlay_active_ ? this->overlay_segs_ : this->segs_;
    uint8_t f[6] = {FRAME_DIGITS, segs[0], segs[1], segs[2], segs[3],
                    uint8_t(this->overlay_active_ ? (this->overlay_colon_ ? MISC_COLON : 0) : (this->misc_ & 0x07))};
    this->write_array(f, sizeof(f));
#endif
    this->last_digits_ms_ = now;
    this->digits_sent_ = true;
    if (this->overlay_active_)
      this->overlay_dirty_ = false;
    else
      this->digits_dirty_ = false;
    ScrollState &scroll = this->overlay_active_ ? this->overlay_scroll_ : this->scroll_;
    if (scroll.frame_pending && (this->overlay_active_ ? this->overlay_scrolling_ : this->scrolling_text_)) {
      scroll.frame_ms = millis();
      scroll.frame_pending = false;
    }
  } else {
    this->brightness_dirty_ = false;
    this->last_brightness_ms_ = now;
    this->brightness_sent_ = true;
#ifdef USE_HATCH_DISPLAY_BABY
    if (this->baby_ != nullptr) {
      bool enable = true;
      uint16_t level_16 = 0;
      if (this->use_step_) {
        level_16 = static_cast<uint16_t>(((static_cast<uint32_t>(this->step_) + 1u) * 65535u) / 21u);
      } else if (this->brightness_ >= 15) {
        enable = false;
      } else {
        level_16 = static_cast<uint16_t>(((15u - this->brightness_) * 65535u) / 15u);
      }
      this->baby_->write_display_brightness(level_16, enable);
    }
#else
    uint8_t f[2] = {FRAME_BRIGHTNESS, this->use_step_ ? BRIGHTNESS_STEP[this->step_] : BRIGHTNESS[this->brightness_]};
    this->write_array(f, sizeof(f));
#endif
  }
#ifndef USE_HATCH_DISPLAY_BABY
  // The wait for the bytes to leave (3.4 ms for the longer frame) is not for their order, which the UART keeps by
  // itself: it is so that the pause is counted from the frame's end, as the original counts it.
  this->flush();
#endif
  this->last_frame_ms_ = millis();
}

void HatchDisplay::dump_config() {
  ESP_LOGCONFIG(TAG, "Hatch clock display:\n  Brightness level: %u (0 = brightest, 15 = off)", this->brightness_);
#ifndef USE_HATCH_DISPLAY_BABY
  this->check_uart_settings(19200, 1, uart::UART_CONFIG_PARITY_ODD, 8);
#endif
}

void HatchDisplay::print(const std::string &text) {
  this->scrolling_text_ = false;
  this->scroll_.frame_pending = false;
  this->set_segs_(text);
  this->send_digits_();
}

void HatchDisplay::show_text(const std::string &text) {
  this->misc_ &= ~MISC_COLON;
  this->print(text);
}

void HatchDisplay::show_scrolling_text(const std::string &text) {
  if (this->scrolling_text_ && this->scroll_text_ == text)
    return;
  this->scrolling_text_ = true;
  this->scroll_text_ = text;
  this->misc_ &= ~MISC_COLON;
  char *ch = nullptr;
#ifdef USE_HATCH_DISPLAY_BABY
  ch = this->chars_;
#endif
  this->init_scroll_(text, this->scroll_, this->segs_, ch);
  this->send_digits_();
}

void HatchDisplay::init_scroll_(const std::string &text, ScrollState &scroll, uint8_t *output, char *chars_out) {
  scroll.glyphs.clear();
#ifdef USE_HATCH_DISPLAY_BABY
  scroll.ascii.clear();
#endif
  for (char c : text) {
#ifdef USE_HATCH_DISPLAY_BABY
    scroll.ascii.push_back(baby_char(c));
#endif
    if (c == '.' && !scroll.glyphs.empty())
      scroll.glyphs.back() |= SEG_DP;
    else
      scroll.glyphs.push_back(encode(c));
  }
  scroll.offset = 0;
  set_scroll_frame_(scroll, output, chars_out);
}

void HatchDisplay::set_scroll_frame_(ScrollState &scroll, uint8_t *output, char *chars_out) {
  memset(output, 0, 4);
  size_t count = scroll.glyphs.size() < 4 ? scroll.glyphs.size() : 4;
  for (size_t i = 0; i < count; i++)
    output[4 - count + i] = scroll.glyphs[scroll.offset + i];
#ifdef USE_HATCH_DISPLAY_BABY
  if (chars_out != nullptr) {
    memset(chars_out, ' ', 4);
    size_t acount = scroll.ascii.size() < 4 ? scroll.ascii.size() : 4;
    for (size_t i = 0; i < acount; i++)
      chars_out[4 - acount + i] = scroll.ascii[scroll.offset + i];
  }
#else
  (void) chars_out;
#endif
  scroll.frame_pending = true;
}

bool HatchDisplay::advance_scroll_(ScrollState &scroll, uint8_t *output, uint32_t now, bool repeat, char *chars_out) {
#ifdef USE_HATCH_DISPLAY_BABY
  const size_t len = chars_out != nullptr ? scroll.ascii.size() : scroll.glyphs.size();
#else
  const size_t len = scroll.glyphs.size();
#endif
  if (scroll.frame_pending || (repeat && len <= 4))
    return true;
  bool at_end = len <= 4 || scroll.offset == len - 4;
  uint32_t interval = at_end ? SCROLL_END_PAUSE_MS
                             : (scroll.offset == 0 ? SCROLL_START_PAUSE_MS : SCROLL_STEP_MS);
  if (now - scroll.frame_ms < interval)
    return true;
  if (at_end && !repeat)
    return false;
  scroll.offset = at_end ? 0 : scroll.offset + 1;
  set_scroll_frame_(scroll, output, chars_out);
  return true;
}

void HatchDisplay::show_scrolling_text_once(const std::string &text) {
  char *och = nullptr;
#ifdef USE_HATCH_DISPLAY_BABY
  och = this->overlay_chars_;
#endif
  this->init_scroll_(text, this->overlay_scroll_, this->overlay_segs_, och);
  this->overlay_colon_ = false;
  this->overlay_active_ = true;
  this->overlay_scrolling_ = true;
  this->overlay_dirty_ = true;
}

void HatchDisplay::finish_overlay_() {
  this->overlay_active_ = false;
  this->overlay_scrolling_ = false;
  this->overlay_dirty_ = false;
  this->overlay_colon_ = false;
  if (this->scrolling_text_) {
    this->scroll_.offset = 0;
    char *ch = nullptr;
#ifdef USE_HATCH_DISPLAY_BABY
    ch = this->chars_;
#endif
    this->set_scroll_frame_(this->scroll_, this->segs_, ch);
  }
  this->send_digits_();
}

void HatchDisplay::show_text_overlay(const std::string &text, uint32_t duration_ms) {
  this->encode_text_(text, this->overlay_segs_);
#ifdef USE_HATCH_DISPLAY_BABY
  encode_chars_(text, this->overlay_chars_);
#endif
  this->overlay_colon_ = false;
  this->overlay_scrolling_ = false;
  this->overlay_started_ms_ = millis();
  this->overlay_duration_ms_ = duration_ms;
  this->overlay_active_ = true;
  this->overlay_dirty_ = true;
}

void HatchDisplay::set_segs_(const std::string &text) {
  this->encode_text_(text, this->segs_);
#ifdef USE_HATCH_DISPLAY_BABY
  encode_chars_(text, this->chars_);
#endif
}

#ifdef USE_HATCH_DISPLAY_BABY
void HatchDisplay::encode_chars_(const std::string &text, char *output) {
  char chars[4] = {' ', ' ', ' ', ' '};
  int digit = 3;
  for (int i = int(text.size()) - 1; i >= 0 && digit >= 0; i--) {
    chars[digit--] = baby_char(text[i]);
  }
  memcpy(output, chars, sizeof(chars));
}
#endif

void HatchDisplay::encode_text_(const std::string &text, uint8_t *output) {
  uint8_t segs[4] = {0, 0, 0, 0};
  // Walk backwards so the text is right-aligned and a '.' attaches to the character before it.
  int digit = 3;
  for (int i = int(text.size()) - 1; i >= 0 && digit >= 0; i--) {
    if (text[i] == '.' && i > 0) {
      segs[digit] = encode(text[i - 1]) | SEG_DP;
      i--;
    } else {
      segs[digit] = encode(text[i]);
    }
    digit--;
  }
  memcpy(output, segs, sizeof(segs));
}

void HatchDisplay::show_time(int hour, int minute, bool colon, bool pad_hour) {
  char buf[8];
  snprintf(buf, sizeof(buf), pad_hour ? "%02d%02d" : "%2d%02d", hour % 100, minute % 100);
  this->misc_ = colon ? (this->misc_ | MISC_COLON) : (this->misc_ & ~MISC_COLON);
  this->print(buf);
}

void HatchDisplay::show_time_overlay(int hour, int minute, bool colon, bool pad_hour, uint32_t duration_ms) {
  char buf[8];
  snprintf(buf, sizeof(buf), pad_hour ? "%02d%02d" : "%2d%02d", hour % 100, minute % 100);
  this->show_text_overlay(buf, duration_ms);
  this->overlay_colon_ = colon;
}

void HatchDisplay::set_colon(bool on) {
  this->misc_ = on ? (this->misc_ | MISC_COLON) : (this->misc_ & ~MISC_COLON);
  this->send_digits_();
}

void HatchDisplay::set_brightness_step(uint8_t step) {
  this->step_ = step > 20 ? 20 : step;
  this->use_step_ = true;
  this->brightness_dirty_ = true;
}
void HatchDisplay::set_brightness(uint8_t level) {
  this->brightness_ = level > 15 ? 15 : level;
  this->use_step_ = false;
  this->brightness_dirty_ = true;
}

}  // namespace esphome::hatch_display
