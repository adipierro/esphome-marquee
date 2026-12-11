#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>

#include "esphome/components/display/display.h"
#include "esphome/components/font/font.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"

namespace esphome::display_motion {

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
        draw_character_(display, font, previous_[i], cell_x, y - offset, width, foreground, background);
        draw_character_(display, font, current_[i], cell_x, y + height - offset, width, foreground, background);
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
