#include <cmath>
#include <cstdio>

#include "app/modes/modes.hpp"

namespace app {
namespace {

constexpr Rgb kMoonlight{0.75f, 0.72f, 0.55f};
constexpr Rgb kMoonDark{0.04f, 0.06f, 0.22f};  // the unlit side, just visible
constexpr Rgb kDay{0.70f, 0.50f, 0.0f};
constexpr Rgb kDawn{1.0f, 0.25f, 0.0f};
constexpr Rgb kNight{0.0f, 0.04f, 0.22f};

constexpr Colour kMoonDigits{200, 200, 255};
constexpr Colour kSunriseDigits{255, 200, 0};
constexpr Colour kSunsetDigits{255, 90, 0};

// German names for the phase, sixteen columns at most.
const char *phase_name(const astro::MoonPhase &m) {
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

// Circular distance between two ring positions, 0 to 12.
float ring_distance(float a, float b) {
    float d = fabsf(a - b);
    d = fmodf(d, static_cast<float>(Ring::kCount));
    return d > Ring::kCount / 2.0f ? Ring::kCount - d : d;
}

}  // namespace

Colour SkyMode::backlight() const {
    return page_ == 0 ? Colour{120, 130, 255} : Colour{255, 190, 60};
}

void SkyMode::handle(const Input &in) {
    if (in.button_tap || in.click) {
        page_ = (page_ + 1) % 2;
        app_.sounds.play(Sound::kSelect);
    }
}

void SkyMode::draw(uint32_t now_ms) {
    app_.ring.clear();
    if (!app_.time.valid()) {
        app_.screen.line(0, "Himmel");
        app_.screen.line(1, "Uhrzeit fehlt");
        app_.digits.colour(kMoonDigits);
        app_.digits.text("----");
        return;
    }
    if (page_ == 0) {
        draw_moon(now_ms);
    } else {
        draw_sun(now_ms);
    }
}

void SkyMode::draw_moon(uint32_t now_ms) {
    (void)now_ms;
    Screen                 &lcd = app_.screen;
    Digits                 &digits = app_.digits;
    Ring                   &ring = app_.ring;
    const astro::MoonPhase &m = app_.sky.moon();

    lcd.line(0, phase_name(m));
    const int days = static_cast<int>(m.days_to_full + 0.5);
    if (m.days_to_full < 0.5 || m.days_to_full > 29.0) {
        lcd.line(1, "Heute Vollmond!");
    } else if (days == 1) {
        lcd.line(1, "Morgen Vollmond");
    } else {
        lcd.linef(1, "In %d Tagen voll", days);
    }

    // The days until full moon: how often to sleep until then.
    digits.colour(kMoonDigits);
    digits.number(m.days_to_full > 29.0 ? 0 : days);

    // The Moon as it looks from here: an arc of the ring as long as the part
    // that is lit, on the right while it grows and the left as it wanes.
    const float lit = static_cast<float>(m.illuminated) * Ring::kCount;
    const float centre = m.waxing ? 6.0f : 18.0f;
    for (int i = 0; i < Ring::kCount; i++) {
        const float cover = lit / 2.0f - ring_distance(static_cast<float>(i), centre) + 0.5f;
        const float k = cover <= 0.0f ? 0.0f : cover >= 1.0f ? 1.0f : cover;
        ring.set(i, mix(kMoonDark, kMoonlight, k));
    }
}

void SkyMode::draw_sun(uint32_t now_ms) {
    Screen        &lcd = app_.screen;
    Digits        &digits = app_.digits;
    Ring          &ring = app_.ring;
    const SkyInfo &sky = app_.sky;

    const int rise = sky.sunrise_min();
    const int set = sky.sunset_min();
    char      a[8], b[8];
    SkyInfo::format(a, sizeof(a), rise);
    SkyInfo::format(b, sizeof(b), set);
    lcd.linef(0, "Aufgang   %6s", a);
    lcd.linef(1, "Untergang %6s", b);

    // The digits take it in turns: sunrise in yellow, sunset in orange.
    const bool show_rise = (now_ms / 3000) % 2 == 0;
    const int  shown = show_rise ? rise : set;
    digits.colour(show_rise ? kSunriseDigits : kSunsetDigits);
    if (shown < 0) {
        digits.text("----");
    } else {
        digits.clock(shown / 60, shown % 60, true);
    }

    // A 24-hour dial, noon at the top: a pixel an hour, day yellow, night
    // blue, the hours of sunrise and sunset orange, and a white mark for now.
    auto position = [](int minutes) {
        return static_cast<float>(minutes - 12 * 60) / 60.0f;  // hours from noon
    };
    for (int i = 0; i < Ring::kCount; i++) {
        const int  minutes = (12 * 60 + i * 60) % (24 * 60);  // the hour this pixel stands for
        const bool day = rise >= 0 && set >= 0 && minutes >= rise && minutes < set;
        ring.set(i, day ? kDay : kNight);
    }
    if (rise >= 0) ring.dot(position(rise), kDawn);
    if (set >= 0) ring.dot(position(set), kDawn);

    const LocalTime t = app_.time.local_now();
    ring.dot(position(t.hour * 60 + t.minute), {0.85f, 0.85f, 0.85f});
}

}  // namespace app
