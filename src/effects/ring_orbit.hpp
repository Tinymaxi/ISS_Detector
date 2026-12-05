// "Orbit" — the ring's idle animation, for a box that watches the ISS.
//
// A warm white station circles the ring once every four seconds, its tail
// cooling to cyan as it fades. A fainter violet satellite goes round the other
// way, slower, so the two cross a few times a lap and their colours add where
// they meet. Underneath, a slow aurora of teal and violet drifts round, and
// every second or so a star twinkles somewhere in the dark.
//
// Positions are continuous rather than whole pixels: a station sitting
// between two pixels lights both in proportion, so it glides instead of
// stepping 24 times a lap.

#pragma once

#include <cstdint>

#include "drivers/neopixels.hpp"

namespace effects {

class RingOrbit {
public:
    explicit RingOrbit(drivers::NeoPixels &ring);

    // Renders the frame for time t_ms and pushes it. Call at around 25 fps;
    // the motion is driven by the clock, not by the frame count, so a late
    // frame never makes it stutter or speed up.
    void draw(uint32_t t_ms);

private:
    uint32_t next_rand();
    float    next_unit();  // [0, 1)

    drivers::NeoPixels &ring_;
    uint32_t            rng_;
    uint32_t            last_ms_ = 0;
    float               stars_[drivers::NeoPixels::kMaxPixels] = {};
};

}  // namespace effects
