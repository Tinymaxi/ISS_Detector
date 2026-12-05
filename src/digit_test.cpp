// Digit and clock bring-up sketch — for checking RGBDigit modules before they
// are soldered down, and for asking the DS3231 whether it has kept time.
//
// Two unrelated things in one binary on purpose: it saves a second flash while
// the board is on the bench. The clock is read over I2C and printed once a
// second; the digits run a four-phase test pattern on GP7 at the same time.
//
// The digit phases, in order:
//
//   all     every pixel of every module lit, each module its own colour —
//           a dead LED shows up as a gap
//   ones    a "1" on each module, each in a different colour (red, green,
//           blue, amber) — says all four are alive and which is which
//   rgb     the whole display red, then green, then blue — one channel each,
//           so a stuck or swapped channel is obvious
//   walk    one segment at a time, a..g then the dot, across all modules —
//           confirms the a..g pixel order the driver assumes
//
// Nothing is written to the RTC. If it reports a stopped oscillator it is
// reported and left alone, so the fault is still there to look at.

#include <cstdio>

#include "board_config.hpp"
#include "drivers/ds3231.hpp"
#include "drivers/i2c_bus.hpp"
#include "drivers/neopixels.hpp"
#include "drivers/seven_segment.hpp"
#include "pico/stdlib.h"

namespace {

constexpr uint8_t kBrightness = 120;  // the endorsed level for the digits
constexpr uint    kFrameMs = 50;

struct Colour {
    const char *name;
    uint8_t     r, g, b;
};

// One per module, left to right as the chain runs. Four clearly different
// hues: an amber-only test would not show a dead red or blue die.
constexpr Colour kPerModule[board::DIGIT_COUNT] = {
    {"red", 255, 0, 0},
    {"green", 0, 255, 0},
    {"blue", 0, 80, 255},
    {"amber", 255, 120, 0},
};

enum class Phase { kAll, kOnes, kRgb, kWalk };

const char *phase_name(Phase p) {
    switch (p) {
        case Phase::kAll:  return "all   — every pixel lit, one colour per module";
        case Phase::kOnes: return "ones  — a 1 on each module, each its own colour";
        case Phase::kRgb:  return "rgb   — whole display red, green, blue in turn";
        case Phase::kWalk: return "walk  — one segment at a time, a..g then the dot";
    }
    return "?";
}

uint32_t phase_ms(Phase p) {
    switch (p) {
        case Phase::kAll:  return 4000;
        case Phase::kOnes: return 8000;  // the one to look at longest
        case Phase::kRgb:  return 6000;  // two seconds a channel
        case Phase::kWalk: return 8000;  // one second a segment
    }
    return 4000;
}

void wait_for_console(uint32_t timeout_ms = 3000) {
    absolute_time_t deadline = make_timeout_time_ms(timeout_ms);
    while (!stdio_usb_connected() && !time_reached(deadline)) {
        sleep_ms(50);
    }
}

}  // namespace

int main() {
    stdio_init_all();
    wait_for_console();

    printf("\n=== digit + clock test ===\n");
    printf("digits: %u modules of %u pixels on GP%u, brightness %u\n", board::DIGIT_COUNT,
           board::PIXELS_PER_DIGIT, board::PIN_DIGITS, kBrightness);

    drivers::i2c_bus().init();
    drivers::Ds3231 rtc(drivers::i2c_bus());
    const bool      rtc_present = rtc.present();
    printf("rtc:    DS3231 at 0x%02X %s\n", board::RTC_ADDR,
           rtc_present ? "answers" : "DOES NOT ANSWER");

    drivers::NeoPixels pixels(board::PIN_DIGITS, board::DIGIT_PIXELS, 400);
    pixels.init(pio0);
    pixels.set_master_brightness(kBrightness);
    drivers::SevenSegment digits(pixels, board::DIGIT_COUNT);

    Phase    phase = Phase::kAll;
    uint32_t frame = 0;
    uint32_t ticks = 0;
    bool     announced = false;

    while (true) {
        const uint32_t elapsed_ms = frame * kFrameMs;

        if (!announced) {
            printf("\n-- %s\n", phase_name(phase));
            announced = true;
        }

        digits.clear();

        switch (phase) {
            case Phase::kAll:
                for (uint d = 0; d < board::DIGIT_COUNT; ++d) {
                    const Colour &c = kPerModule[d];
                    for (uint p = 0; p < board::PIXELS_PER_DIGIT; ++p) {
                        pixels.set(d * board::PIXELS_PER_DIGIT + p, c.r, c.g, c.b);
                    }
                }
                break;

            case Phase::kOnes:
                for (uint d = 0; d < board::DIGIT_COUNT; ++d) {
                    const Colour &c = kPerModule[d];
                    digits.set_colour(c.r, c.g, c.b);
                    digits.set_digit(d, 1);
                }
                break;

            case Phase::kRgb: {
                const uint step = elapsed_ms / 2000;  // 0 red, 1 green, 2 blue
                const uint8_t r = step == 0 ? 255 : 0;
                const uint8_t g = step == 1 ? 255 : 0;
                const uint8_t b = step == 2 ? 255 : 0;
                pixels.fill(r, g, b);
                break;
            }

            case Phase::kWalk: {
                const uint step = (elapsed_ms / 1000) % 8;  // a..g then the dot
                digits.set_colour(255, 255, 255);
                for (uint d = 0; d < board::DIGIT_COUNT; ++d) {
                    if (step < 7) {
                        digits.set_segments(d, static_cast<uint8_t>(1u << step));
                    } else {
                        digits.set_dot(d, true);
                    }
                }
                break;
            }
        }

        digits.show();

        // Once a second, whatever the digits are doing.
        if (elapsed_ms / 1000 != ticks) {
            ticks = elapsed_ms / 1000;
            drivers::DateTime now;
            bool              lost = false;
            float             temp = 0.0f;
            if (rtc.read(now)) {
                rtc.lost_power(lost);
                rtc.temperature_c(temp);
                printf("rtc %04d-%02d-%02d %02d:%02d:%02d   %.2f C   osf=%d%s   digits %lu mA\n",
                       now.year, now.month, now.day, now.hour, now.minute, now.second,
                       (double)temp, lost ? 1 : 0,
                       lost ? "  <-- LOST POWER, time is not trustworthy" : "",
                       (unsigned long)pixels.last_frame_ma());
            } else {
                printf("rtc: no answer at 0x%02X\n", board::RTC_ADDR);
            }
        }

        ++frame;
        if (elapsed_ms + kFrameMs >= phase_ms(phase)) {
            frame = 0;
            ticks = 0;
            announced = false;
            switch (phase) {
                case Phase::kAll:  phase = Phase::kOnes; break;
                case Phase::kOnes: phase = Phase::kRgb;  break;
                case Phase::kRgb:  phase = Phase::kWalk; break;
                case Phase::kWalk: phase = Phase::kAll;  break;
            }
        }

        sleep_ms(kFrameMs);
    }
}
