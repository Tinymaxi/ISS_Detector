// The four big seven-segment digits.
//
// Same pixel layout as drivers::SevenSegment — eight pixels a digit, segments
// a to g then the dot — but with three things the firmware needs that the
// bring-up driver did not: letters as well as numbers, so the display can say
// "PLAY" or "----"; a colour per call, so each mode has its own; and a frame
// that is only sent when it has changed, so redrawing it every loop is free.
// The clock goes one further and gives every segment its own colour, which is
// what lets a rainbow or a fire run across the time.
//
// The default colour is the warm amber that was chosen on the real hardware,
// and the chain's master brightness stays at 120 where main.cpp sets it. That
// number keeps even 88:88 with every dot lit under the current budget, which
// is what stops 11:11 glowing brighter than 08:08.

#pragma once

#include <cstddef>
#include <cstdint>

#include "app/colour.hpp"
#include "board_config.hpp"
#include "drivers/neopixels.hpp"

namespace app {

class Digits {
public:
    static constexpr int kDigits = static_cast<int>(board::DIGIT_COUNT);

    // Seven segments, a to g, and the dot.
    static constexpr int kSegments = 8;

    explicit Digits(drivers::NeoPixels &pixels) : pixels_(pixels) {}

    // Colour for everything drawn from here until it is changed again.
    void colour(Colour c) { colour_ = c; }

    void clear();

    // Right-aligned. A number too long for four digits shows dashes rather
    // than a wrong value.
    void number(int value, bool leading_zeros = false);

    // Two pairs with the dot of the second digit as a colon: 12:34. For
    // minutes:seconds, where the seconds keep both digits. A leading zero is
    // left dark — 8:05, not 08:05.
    void pair(int left, int right, bool colon);

    // A time of day, hours:minutes, with the leading zero of the minutes left
    // dark as well as that of the hours: 9: 5, not 09:05.
    void clock(int hours, int minutes, bool colon);

    // Up to four characters. Digits, a useful subset of letters, space, '-',
    // '_', '=', '?' and '*' (a degree sign). A '.' lights the dot of the
    // character before it and takes no space of its own.
    void text(const char *s);

    void dot(int index, bool on);

    // Lights exactly these segments — bit 0 is a, bit 6 is g — and the dot,
    // for patterns that are not characters. The console shows them as '#'.
    void raw(int index, uint8_t bits, bool dot);

    // Recolours what has just been drawn, segment by segment: one colour for
    // each of a to g and the dot, for each digit. Segments that are not lit
    // stay dark whatever is given for them.
    void paint(const Colour colours[kDigits][kSegments]);

    // Sends the frame if it differs from the last one sent.
    bool show(bool force = false);

    // The frame as it would be sent, one colour per pixel, unlit ones black.
    void frame(uint8_t out[board::DIGIT_PIXELS][3]) const;

    // Something else drove the pixels: the next show() must send whatever it
    // has, even if that is what it sent last.
    void invalidate() { have_last_ = false; }

    // What is on the display, for the serial console: "12.34" and so on.
    void describe(char *out, size_t len) const;

    static uint8_t glyph(char c);

private:
    void segments(int index, uint8_t bits);

    drivers::NeoPixels &pixels_;
    Colour              colour_ = kAmber;

    void tint(int index, Colour c);

    uint8_t bits_[kDigits] = {};
    bool    dots_[kDigits] = {};
    Colour  col_[kDigits][kSegments] = {};
    char    chars_[kDigits] = {' ', ' ', ' ', ' '};

    uint8_t last_[board::DIGIT_PIXELS][3] = {};
    bool    have_last_ = false;
};

}  // namespace app
