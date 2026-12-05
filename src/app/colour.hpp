// The two ways the box writes down a colour, and the sums between them.
//
// Colour is three bytes, the way the big digits and the LCD backlight take
// them. Rgb is three floats from 0 to 1, the way the ring takes them, so that
// layers can be added up and clipped once at the end.
//
// Both are the values *before* the pixel driver's gamma curve, which is steep
// (2.6). In practice that means half is not half as bright but a sixth, and
// that anything below about a quarter is dark: on the digits, which run at a
// master brightness of 120, a channel under 64 does not light at all.
//
// Nothing here touches the hardware, so it also compiles on the Mac for the
// tests.

#pragma once

#include <cmath>
#include <cstdint>

namespace app {

struct Colour {
    uint8_t r, g, b;
};

// The warm amber that was chosen on the real hardware.
constexpr Colour kAmber{255, 120, 0};

struct Rgb {
    float r = 0.0f, g = 0.0f, b = 0.0f;

    constexpr Rgb scaled(float k) const { return {r * k, g * k, b * k}; }
};

inline Rgb hsv(float hue, float sat, float val) {
    hue = fmodf(hue, 360.0f);
    if (hue < 0.0f) hue += 360.0f;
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

inline Rgb mix(const Rgb &a, const Rgb &b, float t) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

inline uint8_t to_byte(float v) {
    if (v <= 0.0f) return 0;
    if (v >= 1.0f) return 255;
    return static_cast<uint8_t>(v * 255.0f + 0.5f);
}

inline Colour to_colour(const Rgb &c) { return {to_byte(c.r), to_byte(c.g), to_byte(c.b)}; }

constexpr Rgb to_rgb(Colour c) {
    return {static_cast<float>(c.r) / 255.0f, static_cast<float>(c.g) / 255.0f,
            static_cast<float>(c.b) / 255.0f};
}

}  // namespace app
