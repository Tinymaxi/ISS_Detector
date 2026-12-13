// The clock's colours.
//
// With the clock in front, the big button walks through these: twenty-one
// looks for the time on the digits and the dial on the ring. Twelve stand
// still — a pair of colours each, some of them in a pattern — and nine move:
// a rainbow that drifts across the time, a fire, the northern lights, a night
// sky, a disco, waves, lava, a light sweeping to and fro, and a clock that
// tells the time by its colour. The last ten come from the seven-segment
// clock that came before this box.
//
// Four things hold for every one of them, at every instant, and
// tests/clock_themes_host checks them on the Mac:
//
//   The hours and the minutes are never the same colour.
//
//   Twelve o'clock on the ring is marked, and it is the dark one: a deeper
//   shade than the marks at three, six and nine, or — where the whole ring is
//   alight — the one pixel that is not.
//
//   Nothing lit is so dim that the pixel driver's gamma curve swallows it.
//
//   No frame asks for more current than the driver allows a chain, so the
//   driver never has to dim one and the colours come out as written.
//
// A look is worked out afresh for every frame from the time alone. Nothing is
// remembered between frames, so there is no state to go wrong, and the same
// instant always looks the same.

#pragma once

#include <cstdint>

#include "app/colour.hpp"

namespace app {

// What the clock looks like at one instant.
struct ClockLook {
    static constexpr int kDigits = 4;
    static constexpr int kSegments = 8;   // a to g, then the dot
    static constexpr int kRing = 24;

    // The big digits, a colour for every segment so that an effect can run
    // across them. Digits 0 and 1 are the hours, 2 and 3 the minutes; the
    // colon is the dot of digit 1.
    Colour digit[kDigits][kSegments];

    // The ring, from the bottom layer up. Position 0 is twelve o'clock and
    // they count clockwise.
    Rgb  backdrop[kRing];
    bool quarter_marks;   // light three, six and nine with `tick`
    Rgb  tick;
    Rgb  top;             // twelve o'clock; replaces the backdrop there
    Rgb  hour_hand, minute_hand, second_hand;
};

int         clock_theme_count();
const char *clock_theme_name(int index);

// True for the looks that move. The still ones need drawing only when the
// time changes.
bool clock_theme_animated(int index);

// Fills in `look` for theme `index` (taken modulo the number there are) at
// `now_ms`, milliseconds on any steadily running clock. `minute` is where the
// minute hand stands, 0 up to 60, which only the colour clock reads.
void clock_theme_look(int index, uint32_t now_ms, float minute, ClockLook &look);

// What the ring shows in UHR, saved as Settings::clock_face: the clock's
// hands, a sundial, the Moon, the air, warmth and humidity, the ISS, or
// nothing at all. The colours above are for the hands; the other faces have
// colours of their own. New ones go on the end, so a saved choice keeps its
// meaning.
enum class ClockFace : uint8_t { kClock, kSun, kMoon, kAir, kWarmth, kIss, kOff, kCount };
const char *clock_face_name(int face);  // in app/modes/clock_mode.cpp

}  // namespace app
