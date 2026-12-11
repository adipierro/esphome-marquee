#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <string>

#include "esphome/components/display/display.h"
#include "esphome/components/font/font.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"

namespace esphome::display_motion {

// Per-element brightness pulse. The display driver still owns frame buffering.
class Highlight : public Component {
 public:
  void set_period(uint32_t period) { period_ = std::max<uint32_t>(1, period); }
  void set_min_brightness(float value) { minimum_ = std::max(0.0f, std::min(1.0f, value)); }

  Color color(Color base, bool enabled) {
    if (!enabled) {
      enabled_ = false;
      return base;
    }
    const uint32_t now = millis();
    if (!enabled_) {
      enabled_ = true;
      started_at_ = now;
    }
    const float phase = static_cast<float>((now - started_at_) % period_) / static_cast<float>(period_);
    const float triangle = phase < 0.5f ? 1.0f - 2.0f * phase : 2.0f * phase - 1.0f;
    const float factor = minimum_ + (1.0f - minimum_) * triangle;
    return Color(static_cast<uint8_t>(base.r * factor + 0.5f), static_cast<uint8_t>(base.g * factor + 0.5f),
                 static_cast<uint8_t>(base.b * factor + 0.5f), static_cast<uint8_t>(base.w * factor + 0.5f));
  }

 private:
  uint32_t period_{2000};
  uint32_t started_at_{0};
  float minimum_{0.35f};
  bool enabled_{false};
};

// Fixed-format HH:MM:SS clock. Its state is independent of the display buffer.
class Clock : public Component {
 public:
  void set_duration(uint32_t duration) { duration_ = duration; }
  void reset() { initialized_ = false; animating_ = false; }

  // Returns false for anything other than eight ASCII characters HH:MM:SS.
  bool set_text(const char *text) {
    if (text == nullptr || strlen(text) != 8 || text[2] != ':' || text[5] != ':')
      return false;
    for (int i = 0; i < 8; i++)
      if (i != 2 && i != 5 && (text[i] < '0' || text[i] > '9'))
        return false;
    if (!initialized_) {
      memcpy(current_, text, 9);
      memcpy(previous_, text, 9);
      initialized_ = true;
      animating_ = false;
    } else if (memcmp(current_, text, 8) != 0) {
      // When interrupted, settle on the old target before starting the new one.
      memcpy(previous_, current_, 9);
      memcpy(current_, text, 9);
      started_at_ = millis();
      animating_ = duration_ != 0;
    }
    return true;
  }

  void draw(display::Display &display, int x, int y, font::Font *font, Color foreground,
            Color background = Color(0, 0, 0)) {
    if (!initialized_ || font == nullptr)
      return;
    if (font != measured_font_) {
      measured_font_ = font;
      digit_width_ = 1;
      colon_width_ = 1;
      if (!font->get_glyphs().empty()) {
        for (char c = '0'; c <= '9'; c++) {
          const auto *glyph = font->find_glyph(c);
          if (glyph != nullptr)
            digit_width_ = std::max(digit_width_, glyph_width_(glyph));
        }
        const auto *colon = font->find_glyph(':');
        if (colon != nullptr)
          colon_width_ = std::max(1, glyph_width_(colon));
      }
    }
    const int height = font->get_height();
    if (height <= 0)
      return;
    uint32_t elapsed = millis() - started_at_;
    if (animating_ && elapsed >= duration_)
      animating_ = false;
    const int offset = animating_ ? static_cast<int>((static_cast<uint64_t>(elapsed) * height) / duration_) : 0;
    int cell_x = x;
    for (int i = 0; i < 8; i++) {
      const int width = (i == 2 || i == 5) ? colon_width_ : digit_width_;
      display.start_clipping(cell_x, y, cell_x + width, y + height);
      if (animating_ && previous_[i] != current_[i]) {
        // Keep the two line boxes disjoint, even when a glyph extends beyond
        // the font's nominal height. Otherwise their strokes can overlap.
        const int split = y + height - offset;
        display.start_clipping(cell_x, y, cell_x + width, split);
        draw_character_(display, font, previous_[i], cell_x, y - offset, width, foreground, background);
        display.end_clipping();
        if (split < y + height) {
          display.start_clipping(cell_x, split, cell_x + width, y + height);
          draw_character_(display, font, current_[i], cell_x, y + height - offset, width, foreground, background);
          display.end_clipping();
        }
      } else {
        draw_character_(display, font, current_[i], cell_x, y, width, foreground, background);
      }
      display.end_clipping();
      cell_x += width;
    }
  }

 private:
  static int glyph_width_(const font::Glyph *glyph) {
    return std::max(static_cast<int>(glyph->advance), glyph->offset_x + glyph->width) - std::min(0, glyph->offset_x);
  }
  static void draw_character_(display::Display &display, font::Font *font, char c, int x, int y, int width,
                              Color foreground, Color background) {
    int glyph_width = width;
    int left = 0;
    if (!font->get_glyphs().empty()) {
      const auto *glyph = font->find_glyph(c);
      if (glyph != nullptr) {
        glyph_width = glyph_width_(glyph);
        left = std::min(0, glyph->offset_x);
      }
    }
    char text[2] = {c, '\0'};
    font->print(x + (width - glyph_width) / 2 - left, y, &display, foreground, text, background);
  }

  font::Font *measured_font_{nullptr};
  char current_[9]{};
  char previous_[9]{};
  uint32_t duration_{250};
  uint32_t started_at_{0};
  int digit_width_{1};
  int colon_width_{1};
  bool initialized_{false};
  bool animating_{false};
};

// Whole-string slide for independently changing status values. Empty text is
// a valid target and animates an item out; the first value appears immediately.
class Text : public Component {
 public:
  void set_duration(uint32_t duration) { duration_ = duration; }
  void reset() { initialized_ = false; animating_ = false; }
  void set_text(const char *text) {
    if (text == nullptr)
      text = "";
    if (!initialized_) {
      current_ = text;
      previous_.clear();
      initialized_ = true;
      animating_ = false;
    } else if (current_ != text) {
      previous_ = current_;
      current_ = text;
      started_at_ = millis();
      animating_ = duration_ != 0;
    }
  }

  // x is the anchor specified by align; y is the top of the font line box.
  // The caller may apply a narrower outer clipping rectangle if needed.
  void draw(display::Display &display, int x, int y, font::Font *font, Color foreground,
            display::TextAlign align = display::TextAlign::TOP_LEFT, Color background = Color(0, 0, 0)) {
    if (!initialized_ || font == nullptr || font->get_height() <= 0)
      return;
    const int height = font->get_height();
    const uint32_t elapsed = millis() - started_at_;
    if (animating_ && elapsed >= duration_) {
      animating_ = false;
      previous_.clear();
    }
    if (!animating_) {
      if (!current_.empty())
        display.print(x, y, font, foreground, align, current_.c_str(), background);
      return;
    }
    const int offset = static_cast<int>((static_cast<uint64_t>(elapsed) * height) / duration_);
    const int split = y + height - offset;
    if (!previous_.empty() && split > y) {
      display.start_clipping(0, y, display.get_width(), split);
      display.print(x, y - offset, font, foreground, align, previous_.c_str(), background);
      display.end_clipping();
    }
    if (!current_.empty() && split < y + height) {
      display.start_clipping(0, split, display.get_width(), y + height);
      display.print(x, split, font, foreground, align, current_.c_str(), background);
      display.end_clipping();
    }
  }

 private:
  std::string current_;
  std::string previous_;
  uint32_t duration_{250};
  uint32_t started_at_{0};
  bool initialized_{false};
  bool animating_{false};
};

// Fixed-width integer cells with a stationary label and suffix. Values that
// are invalid or do not fit use dashes, avoiding undefined float-to-int casts.
class Number : public Component {
 public:
  void set_duration(uint32_t duration) { duration_ = duration; }
  void set_digits(uint8_t digits) { if (digits >= 1 && digits <= MAX_DIGITS) { digits_ = digits; reset(); } }
  void set_label(const std::string &label) { label_ = label; }
  void set_suffix(const std::string &suffix) { suffix_ = suffix; }
  void reset() { initialized_ = false; animating_ = false; }

  void set_value(float value) {
    char formatted[MAX_DIGITS + 2];
    bool valid = std::isfinite(value) && static_cast<double>(value) >= -2147483648.0 &&
                 static_cast<double>(value) <= 2147483647.0;
    int length = valid ? snprintf(formatted, sizeof(formatted), "%ld", static_cast<long>(value)) : -1;
    char next[MAX_DIGITS + 1];
    memset(next, valid && length > 0 && length <= digits_ ? ' ' : '-', digits_);
    if (valid && length > 0 && length <= digits_)
      memcpy(next + digits_ - length, formatted, length);
    next[digits_] = '\0';
    if (!initialized_) {
      memcpy(current_, next, digits_ + 1);
      memcpy(previous_, next, digits_ + 1);
      initialized_ = true;
      animating_ = false;
    } else if (memcmp(current_, next, digits_) != 0) {
      memcpy(previous_, current_, digits_ + 1);
      memcpy(current_, next, digits_ + 1);
      started_at_ = millis();
      animating_ = duration_ != 0;
    }
  }

  // Right edge is x; label and suffix retain their position as digits change.
  void draw(display::Display &display, int x, int y, font::Font *font, Color foreground, float value,
            Color background = Color(0, 0, 0)) {
    set_value(value);
    if (font == nullptr || font->get_height() <= 0 || font->get_glyphs().empty())
      return;
    if (font != measured_font_) {
      measured_font_ = font;
      cell_width_ = 1;
      for (char c = '0'; c <= '9'; ++c)
        measure_glyph_(font, c);
      measure_glyph_(font, '-');
    }
    int suffix_width = 0, x_offset = 0, baseline = 0, height = 0;
    if (!suffix_.empty()) {
      font->measure(suffix_.c_str(), &suffix_width, &x_offset, &baseline, &height);
      suffix_width += x_offset;
      display.print(x, y, font, foreground, display::TextAlign::TOP_RIGHT, suffix_.c_str(), background);
    }
    const int start_x = x - suffix_width - digits_ * cell_width_;
    if (!label_.empty())
      display.print(start_x, y, font, foreground, display::TextAlign::TOP_RIGHT, label_.c_str(), background);
    height = font->get_height();
    const uint32_t elapsed = millis() - started_at_;
    if (animating_ && elapsed >= duration_)
      animating_ = false;
    const int offset = animating_ ? static_cast<int>(static_cast<uint64_t>(elapsed) * height / duration_) : 0;
    for (int i = 0; i < digits_; ++i) {
      const int cell_x = start_x + i * cell_width_;
      if (animating_ && previous_[i] != current_[i]) {
        const int split = y + height - offset;
        draw_cell_(display, font, previous_[i], cell_x, y - offset, y, split, foreground, background);
        if (offset > 0)
          draw_cell_(display, font, current_[i], cell_x, split, split, y + height, foreground, background);
      } else {
        draw_cell_(display, font, current_[i], cell_x, y, y, y + height, foreground, background);
      }
    }
  }

 private:
  static constexpr uint8_t MAX_DIGITS = 11;
  static int width_(const font::Glyph *glyph) {
    return std::max(static_cast<int>(glyph->advance), glyph->offset_x + glyph->width) - std::min(0, glyph->offset_x);
  }
  void measure_glyph_(font::Font *font, char c) {
    const auto *glyph = font->find_glyph(c);
    if (glyph != nullptr)
      cell_width_ = std::max(cell_width_, width_(glyph));
  }
  void draw_cell_(display::Display &display, font::Font *font, char c, int x, int y, int top, int bottom,
                  Color foreground, Color background) {
    if (c == ' ' || top >= bottom)
      return;
    const auto *glyph = font->find_glyph(c);
    const int width = glyph == nullptr ? cell_width_ : width_(glyph);
    const int left = glyph == nullptr ? 0 : std::min(0, glyph->offset_x);
    const char text[2] = {c, '\0'};
    display.start_clipping(x, top, x + cell_width_, bottom);
    font->print(x + (cell_width_ - width) / 2 - left, y, &display, foreground, text, background);
    display.end_clipping();
  }
  char current_[MAX_DIGITS + 1]{};
  char previous_[MAX_DIGITS + 1]{};
  std::string label_;
  std::string suffix_;
  font::Font *measured_font_{nullptr};
  uint32_t duration_{250};
  uint32_t started_at_{0};
  int cell_width_{1};
  uint8_t digits_{4};
  bool initialized_{false};
  bool animating_{false};
};

// The application draws the status items at status_offset() and clips them to
// their viewport. Marquee drawing starts only when show_marquee() becomes true.
class DashboardTransition : public Component {
 public:
  enum class State : uint8_t { DASHBOARD, HIDING, MARQUEE, SHOWING };
  void set_duration(uint32_t duration) { duration_ = duration; }
  State state() const { return state_; }
  bool begin_message() {
    if (state_ != State::DASHBOARD)
      return false;
    state_ = State::HIDING;
    started_at_ = millis();
    return true;
  }
  void finish_message() {
    if (state_ == State::MARQUEE) {
      state_ = State::SHOWING;
      started_at_ = millis();
    }
  }
  void cancel() { state_ = State::DASHBOARD; }
  // Call exactly once at the beginning of each dashboard frame.
  void update() {
    if ((state_ == State::HIDING || state_ == State::SHOWING) && millis() - started_at_ >= duration_)
      state_ = state_ == State::HIDING ? State::MARQUEE : State::DASHBOARD;
  }
  bool show_marquee() const { return state_ == State::MARQUEE; }
  bool show_status() const { return state_ != State::MARQUEE; }
  int status_offset(int distance) const {
    if (state_ == State::DASHBOARD)
      return 0;
    if (state_ == State::MARQUEE)
      return distance;
    const uint32_t elapsed = std::min<uint32_t>(millis() - started_at_, duration_);
    const int progress = duration_ == 0 ? distance : static_cast<int>((static_cast<int64_t>(distance) * elapsed) / duration_);
    return state_ == State::HIDING ? progress : distance - progress;
  }

 private:
  State state_{State::DASHBOARD};
  uint32_t duration_{400};
  uint32_t started_at_{0};
};

}  // namespace esphome::display_motion
