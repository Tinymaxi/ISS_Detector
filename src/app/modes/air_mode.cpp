#include <cmath>
#include <cstdio>

#include "app/modes/modes.hpp"

namespace app {
namespace {

// The ring's scale. 400 ppm is outdoor air and as low as it gets; by 2000 a
// room is somewhere nobody thinks clearly.
constexpr float kScaleLowPpm = 400.0f;
constexpr float kScaleHighPpm = 2000.0f;

// Four colours that cannot be mistaken for each other, on these LEDs. The
// green die is so much brighter to the eye than the red that an even mix
// reads as green; yellow needs a good deal less green than red.
constexpr Colour kLevelColour[4] = {
    {0, 255, 40},    // fine: green
    {255, 215, 0},   // acceptable: yellow
    {255, 140, 0},   // air it: orange
    {255, 0, 0},     // air it now: red
};

// The ring's colour for a reading: green up to 650 ppm, yellow by 900,
// orange by 1200 and red from 1600, blending in between, so the ring turns
// yellow early and is never a muddle of in-between greens.
struct Stop {
    float ppm;
    Rgb   colour;
};
constexpr Stop kRamp[] = {
    {650.0f, {0.0f, 1.0f, 0.15f}},
    {900.0f, {1.0f, 0.85f, 0.0f}},
    {1200.0f, {1.0f, 0.55f, 0.0f}},
    {1600.0f, {1.0f, 0.03f, 0.0f}},
};

Rgb ppm_colour(float ppm) {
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

const char *level_word(int level) {
    switch (level) {
        case 0:  return "prima";
        case 1:  return "gut";
        case 2:  return "mief!";
        default: return "LUFT!";
    }
}

}  // namespace

Colour AirMode::backlight() const {
    switch (app_.air().level()) {
        case 0:  return {60, 255, 100};
        case 1:  return {255, 220, 0};
        case 2:  return {255, 120, 0};
        default: return {255, 30, 20};
    }
}

void AirMode::handle(const Input &in) {
    if (in.click || in.button_tap) {
        show_ = (show_ + 1) % 3;
        app_.sounds.play(Sound::kSelect);
    }
}

void AirMode::draw(uint32_t now_ms) {
    Screen    &lcd = app_.screen;
    Digits    &digits = app_.digits;
    Ring      &ring = app_.ring;
    const Air &air = app_.air();

    ring.clear();

    if (!air.sensor) {
        lcd.line(0, "Kein CO2-Sensor");
        lcd.line(1, "");
        digits.colour(kLevelColour[0]);
        digits.text("----");
        return;
    }

    if (!air.valid) {
        // The sensor takes five seconds over each measurement, so there is
        // nothing to show straight after switching on.
        lcd.line(0, "CO2-Sensor");
        lcd.line(1, "misst...");
        digits.colour(kLevelColour[0]);
        digits.text("CO2");
        ring.dot(static_cast<float>(now_ms % 2400) / 100.0f, {0.0f, 0.6f, 0.2f});
        return;
    }

    const int level = air.level();

    lcd.linef(0, "CO2 %4u ppm", air.co2_ppm);
    lcd.linef(1, "%4.1f" SYM_DEG "C %2.0f%% %s", static_cast<double>(air.temperature_c),
              static_cast<double>(air.humidity_pct), level_word(level));

    digits.colour(kLevelColour[level]);
    char text[12];
    switch (show_) {
        case 1:
            // "21.5°" — the star is the digit display's degree sign.
            snprintf(text, sizeof(text), "%4.1f*", static_cast<double>(air.temperature_c));
            digits.text(text);
            break;
        case 2:
            snprintf(text, sizeof(text), "%2.0f H", static_cast<double>(air.humidity_pct));
            digits.text(text);
            break;
        default:
            digits.number(air.co2_ppm > 9999 ? 9999 : air.co2_ppm);
            break;
    }

    // The arc: one pixel is always lit, and the whole ring is 2000 ppm. All
    // of it is the one colour the reading has, so the ring says at a glance
    // what the number says: green, yellow, orange or red.
    float frac = (static_cast<float>(air.co2_ppm) - kScaleLowPpm) / (kScaleHighPpm - kScaleLowPpm);
    frac = frac < 0.0f ? 0.0f : (frac > 1.0f ? 1.0f : frac);
    const float lit = 1.0f + frac * static_cast<float>(Ring::kCount - 1);
    const Rgb   colour = ppm_colour(static_cast<float>(air.co2_ppm));

    // It breathes, slowly when the air is good and faster as it gets worse.
    const float rate = 900.0f - 180.0f * static_cast<float>(level);
    const uint32_t period = static_cast<uint32_t>(6.2832f * rate);
    const float breath = 0.80f + 0.20f * sinf(static_cast<float>(now_ms % period) / rate);

    for (int i = 0; i < Ring::kCount; i++) {
        const float cover = lit - static_cast<float>(i);
        if (cover <= 0.0f) break;
        ring.add(i, colour.scaled(0.75f * breath * (cover > 1.0f ? 1.0f : cover)));
    }
}

}  // namespace app
