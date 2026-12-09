// Ring pictures that more than one mode shows: HIMMEL, LUFT and ISS each have
// their own, and UHR can show any of them instead of its hands.

#include <cmath>

#include "app/modes/modes.hpp"

namespace app {
namespace {

constexpr Rgb kMoonlight{0.75f, 0.72f, 0.55f};
constexpr Rgb kMoonDark{0.04f, 0.06f, 0.22f};  // the unlit side, just visible

// The ring's CO2 scale. 400 ppm is outdoor air and as low as it gets; by 2000
// a room is somewhere nobody thinks clearly.
constexpr float kScaleLowPpm = 400.0f;
constexpr float kScaleHighPpm = 2000.0f;

// Green up to 600 ppm, yellow by 800, orange by 1000 — where a room should
// be aired — and red from 1400, blending in between, so the ring turns
// yellow early and is never a muddle of in-between greens.
struct Stop {
    float ppm;
    Rgb   colour;
};
constexpr Stop kRamp[] = {
    {600.0f, {0.0f, 1.0f, 0.15f}},
    {800.0f, {1.0f, 0.85f, 0.0f}},
    {1000.0f, {1.0f, 0.55f, 0.0f}},
    {1400.0f, {1.0f, 0.03f, 0.0f}},
};

float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

// Circular distance between two ring positions, 0 to 12.
float ring_distance(float a, float b) {
    float d = fabsf(a - b);
    d = fmodf(d, static_cast<float>(Ring::kCount));
    return d > Ring::kCount / 2.0f ? Ring::kCount - d : d;
}

}  // namespace

const char *moon_phase_name(const astro::MoonPhase &m) {
    const double lit = m.illuminated;
    if (lit < 0.03) return "Neumond";
    if (lit > 0.97) return "Vollmond";
    if (m.waxing) {
        if (lit < 0.40) return "zunehm. Sichel";
        if (lit < 0.60) return "Erstes Viertel";
        return "zunehmender Mond";
    }
    if (lit < 0.40) return "abnehm. Sichel";
    if (lit < 0.60) return "Letztes Viertel";
    return "abnehmender Mond";
}

void moon_ring(Ring &ring, const astro::MoonPhase &m) {
    const float lit = static_cast<float>(m.illuminated) * Ring::kCount;
    const float centre = m.waxing ? 6.0f : 18.0f;
    for (int i = 0; i < Ring::kCount; i++) {
        const float cover = lit / 2.0f - ring_distance(static_cast<float>(i), centre) + 0.5f;
        ring.set(i, mix(kMoonDark, kMoonlight, clamp01(cover)));
    }
}

Rgb co2_colour(float ppm) {
    constexpr int n = sizeof(kRamp) / sizeof(kRamp[0]);
    if (ppm <= kRamp[0].ppm) return kRamp[0].colour;
    for (int i = 1; i < n; i++) {
        if (ppm <= kRamp[i].ppm) {
            const float t = (ppm - kRamp[i - 1].ppm) / (kRamp[i].ppm - kRamp[i - 1].ppm);
            return mix(kRamp[i - 1].colour, kRamp[i].colour, t);
        }
    }
    return kRamp[n - 1].colour;
}

void co2_ring(Ring &ring, uint16_t ppm, int level, uint32_t now_ms) {
    // One pixel is always lit, and the whole ring is 2000 ppm. All of it is
    // the one colour the reading has, so the ring says at a glance what the
    // number says.
    const float frac = clamp01((static_cast<float>(ppm) - kScaleLowPpm) / (kScaleHighPpm - kScaleLowPpm));
    const float lit = 1.0f + frac * static_cast<float>(Ring::kCount - 1);
    const Rgb   colour = co2_colour(static_cast<float>(ppm));

    const float    rate = 900.0f - 180.0f * static_cast<float>(level);
    const uint32_t period = static_cast<uint32_t>(6.2832f * rate);
    const float    breath = 0.80f + 0.20f * sinf(static_cast<float>(now_ms % period) / rate);

    for (int i = 0; i < Ring::kCount; i++) {
        const float cover = lit - static_cast<float>(i);
        if (cover <= 0.0f) break;
        ring.add(i, colour.scaled(0.75f * breath * (cover > 1.0f ? 1.0f : cover)));
    }
}

void compass_ring(Ring &ring, const astro::Look &look, bool pulsing, uint32_t now_ms) {
    ring.add(0, {0.30f, 0.0f, 0.0f});  // north, in red like a compass needle
    for (int q = 1; q < 4; q++) ring.add(q * 6, {0.0f, 0.03f, 0.19f});

    const float el = static_cast<float>(look.el_deg);
    Rgb         c;
    if (el < 0.0f) {
        const float k = clamp01((el + 90.0f) / 90.0f);
        c = {0.0f, 0.10f * k, 0.30f + 0.45f * k};
    } else {
        c = mix({0.10f, 0.55f, 1.0f}, {1.0f, 1.0f, 1.0f}, clamp01(el / 65.0f));
    }

    const float level = pulsing ? 0.78f + 0.22f * sinf(static_cast<float>(now_ms) / 160.0f) : 1.0f;
    const float pos = static_cast<float>(look.az_deg) / 15.0f;
    ring.dot(pos, c.scaled(level));
    if (el > 0.0f) {
        // A soft halo either side once it is actually in the sky.
        ring.dot(pos - 1.0f, c.scaled(0.30f));
        ring.dot(pos + 1.0f, c.scaled(0.30f));
    }
}

}  // namespace app
