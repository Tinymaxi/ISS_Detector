#include <cmath>
#include <cstdio>

#include "app/modes/modes.hpp"

namespace app {
namespace {

// Four colours that cannot be mistaken for each other, on these LEDs. The
// green die is so much brighter to the eye than the red that an even mix
// reads as green; yellow needs a good deal less green than red.
constexpr Colour kLevelColour[4] = {
    {0, 255, 40},    // fine: green
    {255, 215, 0},   // acceptable: yellow
    {255, 140, 0},   // air it: orange
    {255, 0, 0},     // air it now: red
};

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

    co2_ring(ring, air.co2_ppm, level, now_ms);
}

}  // namespace app
