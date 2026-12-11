"""Host tests of the clock renderer and dashboard transition state machine."""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]

STUB = r'''
#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace esphome {
inline uint32_t now_ms = 0;
inline uint32_t millis() { return now_ms; }
class Component {};
struct Color {
  int r, g, b, w;
  Color(int red, int green, int blue, int white = 0) : r(red), g(green), b(blue), w(white) {}
};
namespace font { class Font; }
namespace display {
enum class TextAlign { TOP_LEFT, TOP_CENTER, TOP_RIGHT };
class Display {
 public:
  struct Clip { int left, top, right, bottom; };
  std::vector<Clip> clips;
  std::vector<Clip> stack;
  struct TextDraw { std::string text; int x, y; Clip clip; };
  std::vector<TextDraw> texts;
  int depth = 0;
  int get_width() { return 128; }
  void start_clipping(int x, int y, int r, int b) { clips.push_back({x, y, r, b}); stack.push_back({x,y,r,b}); ++depth; }
  void end_clipping() { --depth; stack.pop_back(); }
  void print(int x, int y, font::Font *, Color, TextAlign, const char *s, Color) {
    texts.push_back({s, x, y, stack.empty() ? Clip{0,0,128,64} : stack.back()});
  }
};
}
namespace font {
struct Glyph { int advance, offset_x, width; };
class Font {
 public:
  struct Draw { char c; int x, y; display::Display::Clip clip; };
  std::vector<Glyph> glyphs{{4, 0, 4}};
  std::vector<Draw> draws;
  const std::vector<Glyph> &get_glyphs() const { return glyphs; }
  const Glyph *find_glyph(uint32_t c) const {
    static Glyph wide{5, -1, 7}, colon{2, 0, 2};
    return c == ':' ? &colon : c == '8' ? &wide : &glyphs[0];
  }
  int get_height() { return 10; }
  void measure(const char *s, int *width, int *offset, int *baseline, int *height) {
    *width = std::string(s).size() * 4; *offset = 0; *baseline = 8; *height = 10;
  }
  void print(int x, int y, display::Display *d, Color, const char *s, Color) { draws.push_back({*s,x,y,d->stack.back()}); }
};
}
}
'''

TEST = r'''
#include "components/display_motion/display_motion.h"
#include <cassert>
using namespace esphome;
using namespace esphome::display_motion;
int main() {
  Highlight highlight;
  highlight.set_period(2000); highlight.set_min_brightness(0.25f);
  Color base(200, 100, 40, 80);
  now_ms = 100;
  auto c = highlight.color(base, true); assert(c.r == 200 && c.g == 100 && c.b == 40 && c.w == 80);
  now_ms = 1100; c = highlight.color(base, true); assert(c.r == 50 && c.g == 25 && c.b == 10 && c.w == 20);
  now_ms = 1600; c = highlight.color(base, true); assert(c.r == 125 && c.g == 63);
  c = highlight.color(base, false); assert(c.r == 200 && c.w == 80);
  now_ms = 1700; c = highlight.color(base, true); assert(c.r == 200); // Re-enabling starts bright.
  highlight.color(base, false);
  now_ms = UINT32_MAX - 499; highlight.color(base, true);
  now_ms = 500; c = highlight.color(base, true); assert(c.r == 50); // Timer rollover.
  highlight.set_period(0); c = highlight.color(base, true); assert(c.r == 200);

  Clock clock; display::Display display; font::Font font;
  Color color(1,1,1);
  auto draw = [&] { font.draws.clear(); display.clips.clear(); clock.draw(display, 1, 2, &font, color); assert(display.depth == 0); };
  assert(!clock.set_text("12:34:5"));
  assert(clock.set_text("12:34:59"));
  draw(); assert(font.draws.size() == 8); // First value is immediate.
  assert(display.clips[0].right - display.clips[0].left == 7); // Overhang included.
  now_ms = 100; clock.set_text("12:35:00");
  now_ms = 225; clock.set_text("12:35:00"); draw();
  assert(font.draws.size() == 11); // Three changed cells, two glyphs each.
  assert(font.draws[4].y == -3 && font.draws[5].y == 7); // Halfway through roll.
  assert(font.draws[4].clip.bottom == font.draws[5].clip.top); // No overlap.
  now_ms = 350; draw(); assert(font.draws.size() == 8);
  clock.set_text("12:35:01"); now_ms = 400;
  clock.set_text("12:35:02"); draw();
  assert(font.draws.size() == 8 && font.draws[7].c == '1'); // Start has no incoming pixels.
  now_ms = 525; draw(); assert(font.draws.size() == 9 && font.draws[8].c == '2');
  clock.reset(); clock.set_text("23:00:00"); draw(); assert(font.draws.size() == 8);
  now_ms = UINT32_MAX - 100; clock.set_text("23:00:01");
  now_ms = 24; draw(); assert(font.draws.size() == 9); // rollover, 125 ms

  DashboardTransition scene; scene.set_duration(400);
  assert(scene.begin_message()); assert(!scene.begin_message());
  now_ms += 200; scene.update(); assert(scene.show_status()); assert(scene.status_offset(20) == 10);
  now_ms += 200; scene.update(); assert(scene.show_marquee() && !scene.show_status());
  scene.finish_message(); assert(!scene.show_marquee());
  now_ms += 200; scene.update(); assert(scene.status_offset(20) == 10);
  now_ms += 200; scene.update(); assert(scene.state() == DashboardTransition::State::DASHBOARD);
  assert(scene.begin_message()); scene.cancel(); scene.finish_message();
  assert(scene.state() == DashboardTransition::State::DASHBOARD);
  scene.set_duration(0); assert(scene.begin_message()); scene.update(); assert(scene.show_marquee());
  scene.finish_message(); scene.update(); assert(scene.show_status());

  Text text; text.set_duration(200); now_ms = 1000;
  text.set_text("OPEN"); text.draw(display, 0, 20, &font, color);
  assert(display.texts.back().text == "OPEN");
  text.set_text("closed"); now_ms = 1100; text.set_text("closed");
  display.texts.clear(); text.draw(display, 0, 20, &font, color);
  assert(display.texts.size() == 2 && display.texts[0].text == "OPEN" && display.texts[1].text == "closed");
  assert(display.texts[0].clip.bottom == display.texts[1].clip.top);
  now_ms = 1200; text.set_text(""); now_ms = 1300; display.texts.clear();
  text.draw(display, 0, 20, &font, color); assert(display.texts.size() == 1 && display.texts[0].text == "closed");
  now_ms = 1400; display.texts.clear(); text.draw(display, 0, 20, &font, color); assert(display.texts.empty());
  text.set_text("WC2 occupied"); now_ms = 1500; text.draw(display, 0, 20, &font, color);
  assert(display.texts.size() == 1 && display.texts[0].text == "WC2 occupied");
  text.reset(); text.set_text("fresh"); display.texts.clear(); text.draw(display, 0, 20, &font, color);
  assert(display.texts.size() == 1 && display.texts[0].text == "fresh");

  Number number; number.set_digits(4); number.set_duration(200);
  number.set_label("Power: "); number.set_suffix(" W"); now_ms = 2000;
  font.draws.clear(); display.texts.clear(); number.draw(display, 100, 0, &font, color, 1234);
  assert(font.draws.size() == 4 && display.texts.size() == 2);
  const int label_x = display.texts[1].x;
  now_ms = 2100; number.set_value(1235); now_ms = 2200;
  font.draws.clear(); display.texts.clear(); number.draw(display, 100, 0, &font, color, 1235);
  assert(font.draws.size() == 5 && font.draws[3].c == '4' && font.draws[4].c == '5');
  assert(display.texts.size() == 2 && display.texts[1].x == label_x);
  now_ms = 2300; number.set_value(9999); now_ms = 2400;
  font.draws.clear(); number.draw(display, 100, 0, &font, color, 9999);
  assert(font.draws.size() >= 4); // Multiple cells can change together.
  now_ms = 2600; number.set_value(10000); now_ms = 2800;
  font.draws.clear(); number.draw(display, 100, 0, &font, color, 10000);
  assert(font.draws.size() == 4 && font.draws[0].c == '-'); // Overflow.
  number.reset(); font.draws.clear(); number.draw(display, 100, 0, &font, color, NAN);
  assert(font.draws.size() == 4 && font.draws[0].c == '-');
  number.reset(); now_ms = 3000; number.set_value(99); now_ms = 3100; number.set_value(100);
  now_ms = 3200; font.draws.clear(); number.draw(display, 100, 0, &font, color, 100);
  assert(font.draws.size() == 5 && font.draws[0].c == '1' && font.draws[1].c == '9');
  assert(font.draws[1].clip.bottom == font.draws[2].clip.top);
}
'''


class DisplayMotionTest(unittest.TestCase):
    def test_rendering_and_transitions(self):
        with tempfile.TemporaryDirectory() as temp:
            base = pathlib.Path(temp)
            (base / "stub.h").write_text(STUB)
            for name in ("components/display/display.h", "components/font/font.h", "core/component.h", "core/hal.h"):
                path = base / "esphome" / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text('#include "stub.h"\n')
            source = base / "test.cpp"
            source.write_text(TEST)
            binary = base / "test"
            subprocess.run(["c++", "-std=c++17", "-I", str(base), "-I", str(ROOT), str(source), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    unittest.main()
