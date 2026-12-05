#include "effects/ring_orbit.hpp"

#include <cmath>

#include "pico/stdlib.h"

namespace effects {
namespace {

// The levels below are pitched for the driver's 2.6 gamma at full master
// brightness, and that curve is steep at the bottom: 0.15 comes out as 2 of
// 255 and anything dimmer rounds to black. So the aurora sits at 0.18-0.34,
// which arrives at the LEDs as 3-15 — a glow, not a light — and the tails fall
// off slowly in input terms so they survive the curve for six or seven pixels.

constexpr float kTwoPi = 6.28318531f;

constexpr float kStationLapMs = 4000.0f;
constexpr float kStationFalloff = 0.30f;  // per pixel of tail, before gamma
constexpr float kStationTail = 9.0f;

constexpr float kSatelliteLapMs = 7300.0f;  // the other way, and slower
constexpr float kSatelliteFalloff = 0.65f;
constexpr float kSatelliteTail = 4.0f;
constexpr float kSatelliteLevel = 0.70f;

constexpr float kStarChancePerFrame = 0.04f;  // about one a second at 25 fps
constexpr float kStarDecayPerSecond = 3.0f;   // gone in about a second
constexpr float kStarLevel = 0.90f;

struct Rgbf {
    float r = 0.0f, g = 0.0f, b = 0.0f;
};

Rgbf hsv(float hue, float sat, float val) {
    while (hue < 0.0f) hue += 360.0f;
    while (hue >= 360.0f) hue -= 360.0f;
    const float c = val * sat;
    const float h = hue / 60.0f;
    const float x = c * (1.0f - fabsf(fmodf(h, 2.0f) - 1.0f));
    const float m = val - c;
    switch (static_cast<int>(h)) {
        case 0:  return {c + m, x + m, m};
        case 1:  return {x + m, c + m, m};
        case 2:  return {m, c + m, x + m};
        case 3:  return {m, x + m, c + m};
        case 4:  return {x + m, m, c + m};
        default: return {c + m, m, x + m};
    }
}

Rgbf mix(const Rgbf &a, const Rgbf &b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

void add(Rgbf &into, const Rgbf &c, float level) {
    into.r += c.r * level;
    into.g += c.g * level;
    into.b += c.b * level;
}

uint8_t to_byte(float v) {
    if (v <= 0.0f) return 0;
    if (v >= 1.0f) return 255;
    return static_cast<uint8_t>(v * 255.0f + 0.5f);
}

// How brightly an object at `pos`, travelling in direction `dir` (+1 or -1),
// lights the pixel at `pixel` on a ring of n. Ahead of the object only the
// pixel it is entering lights, ramping up as it arrives — that is what makes
// the head glide. Behind it, an exponential tail. tail_frac reports how far
// down the tail the pixel is, 0 at the head and 1 at the end.
float trail(float pos, float pixel, float dir, float n, float falloff, float tail_len,
            float &tail_frac) {
    float x = (pixel - pos) * dir;  // distance ahead of the object
    while (x > n * 0.5f) x -= n;
    while (x <= -n * 0.5f) x += n;

    tail_frac = 0.0f;
    if (x > 0.0f) return x < 1.0f ? 1.0f - x : 0.0f;
    if (-x > tail_len) return 0.0f;
    tail_frac = -x / tail_len;
    return expf(x * falloff);
}

constexpr Rgbf kStationHead{1.00f, 0.85f, 0.60f};  // warm white
constexpr Rgbf kStationTailEnd{0.15f, 0.65f, 1.00f};  // cooling to cyan
constexpr Rgbf kSatellite{0.75f, 0.25f, 1.00f};  // violet
constexpr Rgbf kStar{1.00f, 1.00f, 1.00f};

}  // namespace

RingOrbit::RingOrbit(drivers::NeoPixels &ring)
    : ring_(ring), rng_(time_us_32() | 1u) {}  // never zero, or xorshift sticks

uint32_t RingOrbit::next_rand() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return rng_;
}

float RingOrbit::next_unit() { return static_cast<float>(next_rand() >> 8) / 16777216.0f; }

void RingOrbit::draw(uint32_t t_ms) {
    const uint  count = ring_.count();
    const float n = static_cast<float>(count);
    const float t = static_cast<float>(t_ms) / 1000.0f;
    const float dt = last_ms_ == 0 ? 0.0f : static_cast<float>(t_ms - last_ms_) / 1000.0f;
    last_ms_ = t_ms;

    const float station = fmodf(static_cast<float>(t_ms) / kStationLapMs, 1.0f) * n;
    const float satellite = n - fmodf(static_cast<float>(t_ms) / kSatelliteLapMs, 1.0f) * n;

    // Stars fade on their own; now and then a new one lights.
    const float fade = expf(-kStarDecayPerSecond * dt);
    for (uint i = 0; i < count; i++) stars_[i] *= fade;
    if (next_unit() < kStarChancePerFrame) stars_[next_rand() % count] = 1.0f;

    for (uint i = 0; i < count; i++) {
        const float p = static_cast<float>(i);
        const float phase = p / n * kTwoPi;

        // Aurora: the hue swings between teal and violet in two slow waves
        // round the ring, and the brightness breathes in three, going the
        // other way, so the background never quite repeats.
        const float hue = 215.0f + 40.0f * sinf(2.0f * phase + 0.35f * t);
        const float val = 0.26f + 0.08f * sinf(3.0f * phase - 0.8f * t);
        Rgbf        c = hsv(hue, 0.85f, val);

        float frac = 0.0f;
        const float s = trail(station, p, +1.0f, n, kStationFalloff, kStationTail, frac);
        if (s > 0.0f) add(c, mix(kStationHead, kStationTailEnd, frac), s);

        const float v = trail(satellite, p, -1.0f, n, kSatelliteFalloff, kSatelliteTail, frac);
        if (v > 0.0f) add(c, kSatellite, v * kSatelliteLevel);

        if (stars_[i] > 0.01f) add(c, kStar, stars_[i] * kStarLevel);

        ring_.set(i, to_byte(c.r), to_byte(c.g), to_byte(c.b));
    }
    ring_.show();
}

}  // namespace effects
