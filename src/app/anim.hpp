// Small sums for the animations: phases, smooth swells, the box's dice, and
// colours by hue. Shared by the clock's colour sets and the disco.
//
// Time comes in as whole milliseconds and is cut down to a phase before it
// ever becomes a float. A float holds twenty-four bits: turned into one
// directly, a millisecond count is already rounding to the nearest two after
// five hours, and to an eighth of a second after a fortnight — an animation
// fed that would run smoothly on the bench and in jerks on a shelf.
//
// Nothing here touches the hardware, so it also compiles on the Mac for the
// tests.

#pragma once

#include <cmath>
#include <cstdint>

#include "app/colour.hpp"

namespace app {
namespace anim {

// 0 up to 1, once every `period_ms`.
inline float phase(uint32_t now_ms, uint32_t period_ms) {
    return static_cast<float>(now_ms % period_ms) / static_cast<float>(period_ms);
}

inline float clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

// A smooth swell: 0 at whole turns, 1 half-way between. Stands in for a sine,
// which costs a great deal more on a chip with no floating-point unit.
inline float swell(float turns) {
    const float x = turns - floorf(turns);
    const float tri = 1.0f - fabsf(2.0f * x - 1.0f);
    return tri * tri * (3.0f - 2.0f * tri);
}

// A fully saturated colour from a hue given in turns round the colour wheel:
// 0 red, a third green, two thirds blue.
inline Rgb hue_rgb(float turns, float val) {
    const float h = (turns - floorf(turns)) * 6.0f;
    const int   sector = static_cast<int>(h);
    const float f = h - static_cast<float>(sector);
    switch (sector) {
        case 0:  return {val, val * f, 0.0f};
        case 1:  return {val * (1.0f - f), val, 0.0f};
        case 2:  return {0.0f, val, val * f};
        case 3:  return {0.0f, val * (1.0f - f), val};
        case 4:  return {val * f, 0.0f, val};
        default: return {val, 0.0f, val * (1.0f - f)};
    }
}

// The box's dice: a number from 0 up to 1 that depends only on what it is
// given, so the same pixel at the same moment always rolls the same.
inline float dice(uint32_t a, uint32_t b) {
    uint32_t h = (a + 0x9E3779B9u) * 0x85EBCA6Bu;
    h ^= (b + 0x7F4A7C15u) * 0xC2B2AE35u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
}

// A level that wanders: a fresh roll for `seed` every `slot_ms`, eased from
// each to the next.
inline float wander(uint32_t seed, uint32_t now_ms, uint32_t slot_ms) {
    const uint32_t slot = now_ms / slot_ms;
    float          f = static_cast<float>(now_ms % slot_ms) / static_cast<float>(slot_ms);
    f = f * f * (3.0f - 2.0f * f);
    const float a = dice(seed, slot), b = dice(seed, slot + 1);
    return a + (b - a) * f;
}

}  // namespace anim
}  // namespace app
