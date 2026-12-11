# ESPHome marquee

Scroll UTF-8 text once from right to left using ESPHome's native font renderer. The component supports proportional fonts and 1-, 2-, 4-, and 8-bpp glyphs. It stores the message, but does not create a full-width bitmap or allocate during drawing. A rolling cursor avoids rescanning text that has already passed for fonts with nonnegative advances.

Add these sections to the YAML (merge `external_components` with your existing section if necessary):

```yaml
external_components:
  - source: github://adipierro/esphome-marquee@main
    components: [marquee]

marquee:
  id: scroll_text
  pixels_per_frame: 1
  on_finished:
    then:
      - display.page.show: next_page
```

ESPHome fetches the component from GitHub during configuration. This is an external component, so remove the old `globals:` entry of type `Marquee` and the old `esphome.includes` entry for the header. On recent ESPHome versions, user headers can be included *after* generated globals, which causes the `Marquee was not declared` error; the component makes its header available before those declarations.

Define an ESPHome font and initialize the marquee once in your existing `esphome:` block:

```yaml
esphome:
  name: my-display
  on_boot:
    priority: -100
    then:
      - lambda: |-
          id(scroll_text).set_text("Hello!", id(message_font));

font:
  - file: "gfonts://Roboto Condensed"
    id: message_font
    size: 14
    bpp: 4
```

In your display page's lambda, call `id(scroll_text).draw(it, 8, Color(255, 255, 255));`. The y coordinate is the top of the font's line box. The optional fourth argument is the background color used for antialiasing; it should match the display background. The call does not clear the display.

Use `id(scroll_text).progress()` to get the fraction of the full scroll from `0.0f` to `1.0f`, including the distance across the display and the text's rightmost extent. It is zero before the first draw and after a reset or new message, and one once scrolling finishes. The display width is captured on the first draw; reset the marquee if the display size changes. For example, after drawing the text in the same display lambda:

```cpp
const int bar_width = static_cast<int>(it.get_width() * id(scroll_text).progress());
if (bar_width > 0)
  it.filled_rectangle(0, it.get_height() - 2, bar_width, 2, Color(255, 255, 255));
```

See [examples/matrix.yaml](examples/matrix.yaml) for a complete configuration with an SSD1306 display and page switching. Change the display platform and pins for your matrix. Define the glyphs you need in the font's `glyphs:` configuration; ESPHome draws its usual missing-glyph placeholder for unsupported characters. Invalid UTF-8 terminates the displayed text, matching ESPHome's renderer.

Call `set_text(new_text, id(message_font))` whenever the message or font changes. It copies the string, measures it, and restarts the scroll. Call `reset()` to replay the current message. `on_finished` runs once after the final visible glyph or trailing advance has left the display, deferred until after drawing returns. You can use any ESPHome actions there; define `next_page` in your display's pages as shown in the example. A reset or new message before the deferred action runs cancels that pending notification. The `finished()` method also remains available and stays true until reset or new text.

The cursor uses actual glyph advances and bearings, including overhangs. Fonts with negative advances remain correct but require rescanning from the beginning on each frame. ESPHome's normal renderer determines glyph shaping and alpha blending; this does not implement text shaping or multiline layout. Empty text completes after the initial traversal of the display width.

Scrolling advances by `pixels_per_frame` pixels each time `draw()` is called after the first call. This setting defaults to 1; with a steady `update_interval: 40ms`, that is about 25 pixels per second. Use a larger value to move more pixels per draw. A late or missed update slows the scroll instead of skipping ahead, and no progress occurs while the page is inactive. Each call counts as a frame, so call `draw()` once per display update. Buffer swaps are not synchronized to the panel's DMA refresh; irregular display updates can still affect the timing of visible movement.

Call `set_pixels_per_frame(pixels)` to change the step at runtime without restarting the message; zero pauses it. The YAML setting accepts values from 1 to 65535. `set_text()` and `reset()` retain the selected step. The former `set_speed()` API has been removed; adjust `pixels_per_frame` and the display's `update_interval` instead.

## Animated clock and dashboard

The optional `display_motion` external component adds a per-digit `HH:MM:SS` clock and a dashboard-to-marquee transition. See [examples/animated-dashboard.yaml](examples/animated-dashboard.yaml) for a complete example. Add `display_motion` to the same external component source as `marquee`:

```yaml
external_components:
  - source: github://adipierro/esphome-marquee@main
    components: [marquee, display_motion]

display_motion:
  clocks:
    - id: animated_clock
      duration: 250ms
  dashboards:
    - id: dashboard_motion
      duration: 400ms

marquee:
  id: scroll_text
  on_finished:
    - lambda: id(dashboard_motion).finish_message();
```

The clock accepts exactly eight ASCII characters in `HH:MM:SS` form. Supply it on every frame; unchanged strings do not restart the animation. The first value appears immediately. Subsequent changes roll only the changed digits upwards. If a value changes before the previous roll completes, the old target is treated as the starting value for the new roll, which can cause a visible jump. Call `reset()` when time becomes invalid or a different page interrupts the clock; the next valid value appears immediately. Its fixed-width digit cells are measured using the font's glyph advances and horizontal bearings. Include digits and `:` in the font's configured glyphs, and allow room for the resulting width; it may be wider than ordinary `strftime()` text in a proportional font.

For independently changing labels, add entries under `display_motion: texts:` and call `set_text()` and `draw()` on each frame. Values slide up when their text changes; setting the text to an empty string slides it away, and changing an empty string to a nonempty value slides it in. The first value appears immediately. If another change arrives mid-transition, the prior target becomes the outgoing value, so a visible jump is possible. Each text keeps two strings, which may allocate when the value changes; repeated identical values do not restart the transition. [examples/hacker-embassy-dashboard.yaml](examples/hacker-embassy-dashboard.yaml) adapts the 256×32 dashboard with independently animated space, occupancy, WC, power, and CO2 values. The `draw()` y coordinate is the top of the font line box, with `TOP_LEFT`, `TOP_CENTER`, or `TOP_RIGHT` alignment. Nest the calls in a clipping rectangle when moving a group. Call each text's `reset()` as well when returning from an interrupting page if the next value should appear immediately.

For integer sensor readings, `display_motion: numbers:` keeps the label and suffix still and rolls only the changed digit cells. Define each widget once:

```yaml
display_motion:
  numbers:
    - id: power_motion
      label: "Power: "
      suffix: " W"
      digits: 4
      duration: 250ms
```

Then draw it once per frame with its right edge at x=204:

```cpp
id(power_motion).draw(it, 204, 0, id(tiny), Color(127, 0, 0), id(power_watts).state);
```

Values are truncated toward zero, as with an integer cast. Non-finite values and numbers that do not fit the configured 1–11 character cells, including a minus sign, display dashes. Increase `digits` for a larger range; the reserved width can change the layout and must fit the display. Use a font containing digits, minus, labels, and suffix glyphs. The first value appears immediately, and later updates that arrive during a roll begin from the previous target. Numeric cells use fixed widths so unchanged digits do not shift with proportional fonts. Sensor updates are sampled when the widget is drawn; reset it when returning from an interrupting page if you want the first value to appear immediately.

To highlight an item, declare a pulse and use its color in the item's existing `draw()` call:

```yaml
display_motion:
  highlights:
    - id: wc_highlight
      period: 2s
      min_brightness: 35%
```

```cpp
auto wc_color = id(wc_highlight).color(Color(127, 0, 0), id(wc2_occupied).state);
id(wc_motion).draw(it, 143, y, id(tiny), wc_color, display::TextAlign::TOP_CENTER);
```

The boolean can be a sensor, global or any C++ condition; `false` immediately returns the original color. When enabled, the color starts at full intensity, dims linearly to the configured minimum at half the period, then brightens again. The supplied color is the maximum, not an increase to panel brightness. The pulse scales red, green, blue and white channels, so it does not require another framebuffer or change global panel brightness. Its appearance depends on the display's color depth and the font's antialiasing; on a monochrome display a gradual pulse may appear as a blink or not be visible. Use separate highlight IDs for independent enable conditions. When applied to a number's `draw()`, its label, digits and suffix pulse together. A highlight runs while the item is redrawn and returns to its base color when called with `false`.

```cpp
auto now = id(sntp_time).now();
if (now.is_valid()) {
  char text[9];
  snprintf(text, sizeof(text), "%02d:%02d:%02d", now.hour, now.minute, now.second);
  id(animated_clock).set_text(text);
  id(animated_clock).draw(it, 1, 0, id(medium), Color(127, 0, 0));
} else {
  id(animated_clock).reset();
  it.print(1, 0, id(medium), "Time not set!");
}
```

For a message, call `begin_message()` before replacing the marquee text. It returns false while another message or transition is active; this example ignores the new message rather than interrupting the current one:

```cpp
if (id(dashboard_motion).begin_message())
  id(scroll_text).set_text("Hello!", id(message_font));
```

Keep the clock and shared header in one dashboard page, and draw the status row and marquee in that same page. Call `update()` once at the start of each frame. Use `show_status()` and `status_offset(distance)` to draw the outgoing/incoming items inside a clipping rectangle; call the existing marquee's `draw()` only when `show_marquee()` is true. The example shows the complete sequence and progress bar. The marquee begins only after the status row has moved out, and its existing deferred `on_finished` starts the return. Choose a clipping rectangle and travel distance large enough for your font and layout; for a bottom-aligned row, apply the offset to each y coordinate and clip to the bottom-row area. Drawing order still determines which content appears on top.

For example, with a 32-pixel display and a bottom row occupying y=20 through y=31, the relevant part of your dashboard page can look like this (adjust the clip for your actual font):

```cpp
id(dashboard_motion).update();
// Draw the clock, date, power and CO2 here on every frame.
if (id(dashboard_motion).show_status()) {
  const int dy = id(dashboard_motion).status_offset(13);
  it.start_clipping(0, 20, it.get_width(), 32);
  it.printf(1, 33 + dy, id(tiny), Color(127, 0, 0), COLOR_OFF,
            display::TextAlign::BOTTOM_LEFT, "Hacker Embassy is %s",
            id(space_open).state ? "OPEN!" : "closed.");
  it.printf(256, 33 + dy, id(tiny), Color(127, 0, 0), COLOR_OFF,
            display::TextAlign::BOTTOM_RIGHT, "Inside: %2i", int(id(people_inside).state));
  // Draw the WC status here with the same dy.
  it.end_clipping();
}
if (id(dashboard_motion).show_marquee()) {
  id(scroll_text).draw(it, 5, COLOR_ON);
  const int width = static_cast<int>(it.get_width() * id(scroll_text).progress());
  if (width > 0)
    it.filled_rectangle(0, it.get_height() - 1, width, 1, Color(128, 0, 0));
}
```

The transition uses elapsed milliseconds and completes on the next dashboard frame after its duration. If an OTA or other page takes over, cancel the sequence and pending marquee notification before switching pages, for example:

```cpp
id(dashboard_motion).cancel();
id(scroll_text).reset();
id(animated_clock).reset();
```

This drops the interrupted message. Time elapsed while another page is visible is otherwise not paused, so use the cancellation sequence for page interruptions. These helpers draw into the display object supplied by the driver and do not allocate, clear, copy, or swap a framebuffer. Keep the display driver's double-buffer configuration enabled: whether frames are drawn into a back buffer and swapped without tearing depends on that driver and its settings. This component cannot add double buffering to a driver that lacks it. With auto-clear enabled, the active page must redraw all visible content each update. Verify the chosen driver presents a completed back buffer rather than exposing its cleared drawing buffer.
