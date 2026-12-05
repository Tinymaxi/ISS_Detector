// Ring-only bring-up sketch — for judging the printed diffuser.
//
// Nothing here but the 24-pixel ring on GP2. No I2C, no WiFi, no digits, so it
// runs on a bare breadboard with the ring powered from VBUS.
//
// Colour walk at full brightness — green, red, blue, white, five seconds each —
// then ten seconds of movement. The solid colours say how much light each die
// gets through the diffuser; the animation says whether motion still reads once
// the edges are blurred.

#include <cstdio>

#include "board_config.hpp"
#include "drivers/neopixels.hpp"
#include "pico/stdlib.h"

namespace {

constexpr uint8_t kBrightness = 255;  // bench test: full tilt, to see what the diffuser eats

constexpr uint kFrameMs = 40;  // 25 fps, same as the box animates at

struct Step {
    const char* name;
    uint32_t    ms;
    uint8_t     r, g, b;  // ignored by the animation step
    bool        animate;
};

constexpr Step kSteps[] = {
    {"green", 5000, 0, 255, 0, false},   {"red", 5000, 255, 0, 0, false},
    {"blue", 5000, 0, 0, 255, false},    {"white", 5000, 255, 255, 255, false},
    {"animation", 10000, 0, 0, 0, true},
};
constexpr uint kStepCount = sizeof(kSteps) / sizeof(kSteps[0]);

// A comet: one bright head with a fading tail, one step every 80 ms.
void draw_comet(drivers::NeoPixels& ring, uint32_t frame) {
    constexpr uint  kTail = 6;
    const uint      head = (frame / 2) % board::RING_PIXELS;
    for (uint i = 0; i < kTail; ++i) {
        const uint  idx = (head + board::RING_PIXELS - i) % board::RING_PIXELS;
        const float fade = 1.0f - static_cast<float>(i) / kTail;
        ring.set(idx, static_cast<uint8_t>(255 * fade), static_cast<uint8_t>(120 * fade), 0);
    }
}

}  // namespace

int main() {
    stdio_init_all();

    drivers::NeoPixels ring(board::PIN_RING, board::RING_PIXELS, 400);
    ring.init(pio0);
    ring.set_master_brightness(kBrightness);

    printf("\n=== ring test — 24 px on GP2 ===\n");

    uint     step = 0;
    uint32_t frame = 0;

    while (true) {
        if (frame * kFrameMs >= kSteps[step].ms) {
            frame = 0;
            step = (step + 1) % kStepCount;
        }

        ring.clear();
        if (kSteps[step].animate) {
            draw_comet(ring, frame);
        } else {
            ring.fill(kSteps[step].r, kSteps[step].g, kSteps[step].b);
        }
        ring.show();

        if (frame == 0) {
            printf("%-9s  —  %lu mA\n", kSteps[step].name,
                   (unsigned long)ring.last_frame_ma());
        }

        ++frame;
        sleep_ms(kFrameMs);
    }
}
