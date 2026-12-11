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
struct Color { Color(int, int, int) {} };
namespace display {
class Display {
 public:
  struct Clip { int left, top, right, bottom; };
  std::vector<Clip> clips;
  int depth = 0;
  void start_clipping(int x, int y, int r, int b) { clips.push_back({x, y, r, b}); ++depth; }
  void end_clipping() { --depth; }
};
}
namespace font {
struct Glyph { int advance, offset_x, width; };
class Font {
 public:
  struct Draw { char c; int x, y; };
  std::vector<Glyph> glyphs{{4, 0, 4}};
  std::vector<Draw> draws;
  const std::vector<Glyph> &get_glyphs() const { return glyphs; }
  const Glyph *find_glyph(uint32_t c) const {
    static Glyph wide{5, -1, 7}, colon{2, 0, 2};
    return c == ':' ? &colon : c == '8' ? &wide : &glyphs[0];
  }
  int get_height() { return 10; }
  void print(int x, int y, display::Display *, Color, const char *s, Color) { draws.push_back({*s,x,y}); }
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
  now_ms = 350; draw(); assert(font.draws.size() == 8);
  clock.set_text("12:35:01"); now_ms = 400;
  clock.set_text("12:35:02"); draw();
  assert(font.draws.size() == 9 && font.draws[7].c == '1' && font.draws[8].c == '2');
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
