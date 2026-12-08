#include <cmath>
#include <cstdio>

#include "app/modes/modes.hpp"

namespace app {
namespace {

// How long each line of the bottom row stays up before the next takes over.
constexpr uint32_t kInfoHoldMs = 4000;

constexpr uint32_t kThemeToastMs = 1800;

// The seconds, as a dot stepping along the bottom of the four digits: one
// dot further every second, to the right end and back again, fading out
// gently where it has just been. Faster than that was too restless.
constexpr int      kSweep[6] = {0, 1, 2, 3, 2, 1};
constexpr uint32_t kTrailMs = 250;
constexpr float    kTrailLevel = 0.45f;

Colour scaled(Colour c, float k) {
    return {static_cast<uint8_t>(static_cast<float>(c.r) * k),
            static_cast<uint8_t>(static_cast<float>(c.g) * k),
            static_cast<uint8_t>(static_cast<float>(c.b) * k)};
}

// Where the minute hand stands, 0 up to 60, to the millisecond.
float minute_hand(const LocalTime &t, uint32_t ms) {
    const float second = static_cast<float>(t.second) + static_cast<float>(ms) / 1000.0f;
    return static_cast<float>(t.minute) + second / 60.0f;
}

static_assert(ClockLook::kDigits == Digits::kDigits, "a look has a colour for every digit");
static_assert(ClockLook::kSegments == Digits::kSegments, "and for every segment of it");
static_assert(ClockLook::kRing == Ring::kCount, "and for every pixel of the ring");

}  // namespace

void ClockMode::handle(const Input &in) {
    // The colours change when the button is let go, not when it goes down:
    // holding it is how the lights are put out, and a box that changed its
    // colours every time it was sent to sleep would be a nuisance.
    if (in.button_tap) {
        Settings &cfg = app_.settings.get();
        const int count = clock_theme_count();
        cfg.clock_theme = static_cast<uint8_t>((cfg.clock_theme % count + 1) % count);
        // Not saved on the spot. Writing flash stops everything for a tenth
        // of a second, and whoever is pressing is probably about to press
        // again to see the next one.
        app_.save_settings_soon();

        app_.sounds.play(Sound::kColour);
        char place[24];
        snprintf(place, sizeof(place), "Farbe %d von %d", cfg.clock_theme + 1, count);
        app_.toast(clock_theme_name(cfg.clock_theme), place, kThemeToastMs);
    }

    if (in.click) {
        app_.sounds.play(Sound::kTime);
        if (app_.time.valid()) {
            const LocalTime t = app_.time.local_now();
            char            date[40];
            snprintf(date, sizeof(date), "%d. %s", t.day, month_long(t.month));
            app_.toast(weekday_long(t.weekday), date, 3500);
        }
    }
}

void ClockMode::draw_digits(uint32_t now_ms, bool steady_colon) {
    Digits   &digits = app_.digits;
    const int theme = app_.settings.get().clock_theme;

    if (!app_.time.valid()) {
        clock_theme_look(theme, now_ms, 0.0f, look_);
        digits.text("----");
        digits.paint(look_.digit);
        return;
    }

    // The time, and how far into its second, read so that the two agree even
    // when the second turns over between them.
    const uint32_t ms_before = app_.time.ms_in_second();
    LocalTime      t = app_.time.local_now();
    const uint32_t ms = app_.time.ms_in_second();
    if (ms < ms_before) t = app_.time.local_now();

    clock_theme_look(theme, now_ms, minute_hand(t, ms), look_);
    digits.clock(t.hour, t.minute, steady_colon);
    if (!steady_colon) {
        // Six seconds there and back. Sixty is a multiple of six, so it runs
        // on without a jump when the minute turns over.
        const int      step = t.second % 6;
        const uint32_t since = ms;
        const int      here = kSweep[step];
        const int      before = kSweep[(step + 5) % 6];

        digits.dot(here, true);
        if (since < kTrailMs) {
            digits.dot(before, true);
            Colour &glow = look_.digit[before][Digits::kSegments - 1];
            glow = scaled(glow, kTrailLevel * (1.0f - static_cast<float>(since) / kTrailMs));
        }
    }
    digits.paint(look_.digit);
}

void ClockMode::draw(uint32_t now_ms) {
    Screen &lcd = app_.screen;
    Ring   &ring = app_.ring;
    const Settings &cfg = app_.settings.get();
    const Air      &air = app_.air();

    draw_digits(now_ms);

    if (!app_.time.valid()) {
        // No DS3231 time and no network yet. Say so, and say what fixes it.
        lcd.line(0, "Uhrzeit fehlt");
        lcd.line(1, app_.settings.wifi_configured() ? app_.network.wifi_status() : "WLAN einrichten");
        app_.orbit_frame(now_ms);
        return;
    }

    const LocalTime t = app_.time.local_now();
    const uint32_t  ms = app_.time.ms_in_second();

    // --- top row: the date, and the alarm if one is set ----------------------
    char row[48];
    if (cfg.alarm_on) {
        snprintf(row, sizeof(row), "%s %02d.%02d. " SYM_BELL "%02d:%02d", weekday_short(t.weekday),
                 t.day, t.month, cfg.alarm_hour, cfg.alarm_minute);
    } else {
        snprintf(row, sizeof(row), "%s %02d.%02d.%04d", weekday_short(t.weekday), t.day, t.month,
                 t.year);
    }
    lcd.line(0, row);

    // --- bottom row: whatever is worth knowing, in turn ----------------------
    char info[9][48];
    int  n = 0;

    if (app_.birthday_today()) snprintf(info[n++], sizeof(info[0]), "Alles Gute!");

    // A kitchen timer counting, first, because it is what somebody is
    // waiting for.
    const KitchenTimer &tm = app_.timer;
    if (!tm.idle()) {
        const uint32_t shown = tm.shown_ms(now_ms);
        const unsigned long s = tm.stopwatch() ? shown / 1000 : (shown + 999) / 1000;
        snprintf(info[n++], sizeof(info[0]), "%s %02lu:%02lu%s", tm.stopwatch() ? "Stoppuhr" : "Timer",
                 s / 60, s % 60, tm.paused() ? " Pause" : "");
    }

    // The air as a word rather than a number of ppm, which means nothing to
    // the person the box is for.
    if (air.stuffy) snprintf(info[n++], sizeof(info[0]), "Bitte lüften!");

    const uint32_t     now = app_.time.now();
    const astro::Pass *target = app_.iss.target();
    if (target != nullptr) {
        if (now >= target->start && now <= target->end) {
            snprintf(info[n++], sizeof(info[0]), SYM_ISS " ISS ist da!");
        } else if (target->start > now) {
            char until[24];
            App::format_until(until, sizeof(until), target->start - now);
            snprintf(info[n++], sizeof(info[0]), SYM_ISS " in %s", until);
        }
    } else if (app_.iss.searching()) {
        snprintf(info[n++], sizeof(info[0]), SYM_ISS " suche ISS...");
    }
    // Past two weeks the times above may be minutes out; ISS says more.
    if (app_.iss.elements_stale() && !app_.iss.demo()) {
        snprintf(info[n++], sizeof(info[0]), SYM_ISS " Daten alt");
    }

    if (air.valid && !air.stuffy) {
        snprintf(info[n++], sizeof(info[0]), "Luft gut  %.1f" SYM_DEG "C",
                 static_cast<double>(air.temperature_c));
    }

    // Sunrise and sunset, worked out on the box: "Sonne 7:42-16:51".
    if (app_.sky.sun_known()) {
        char rise[8], set[8];
        SkyInfo::format(rise, sizeof(rise), app_.sky.sunrise_min());
        SkyInfo::format(set, sizeof(set), app_.sky.sunset_min());
        snprintf(info[n++], sizeof(info[0]), "Sonne %s-%s", rise, set);
    }

    // The WiFi only when there is something to do about it — not when it has
    // been switched off on purpose.
    if (app_.network.enabled()) {
        if (!app_.settings.wifi_configured()) {
            snprintf(info[n++], sizeof(info[0]), "WLAN einrichten");
        } else if (!app_.wifi().up()) {
            snprintf(info[n++], sizeof(info[0]), "WLAN %s", app_.network.wifi_status());
        }
    }

    lcd.line(1, n > 0 ? info[(now_ms / kInfoHoldMs) % static_cast<uint32_t>(n)] : "");

    // --- the ring: an analogue clock ------------------------------------------
    // From the bottom up: whatever the look lays round the whole ring, the
    // marks at three, six and nine, and twelve o'clock — which is always the
    // dark one, so there is no mistaking which way up the dial is.
    for (int i = 0; i < Ring::kCount; i++) ring.set(i, look_.backdrop[i]);
    if (look_.quarter_marks) {
        for (int q = 1; q < 4; q++) ring.set(q * 6, look_.tick);
    }
    ring.set(0, look_.top);

    // Twenty-four pixels round a twelve-hour dial: two per hour, and one every
    // two and a half minutes or seconds. All three hands move continuously.
    const float second = static_cast<float>(t.second) + static_cast<float>(ms) / 1000.0f;
    const float minute = minute_hand(t, ms);
    const float hour = static_cast<float>(t.hour % 12) + minute / 60.0f;
    ring.dot(hour * 2.0f, look_.hour_hand);
    ring.dot(minute * 0.4f, look_.minute_hand);
    ring.dot(second * 0.4f, look_.second_hand);

    // Stale air shows here too, wherever the box is looking: the whole dial
    // breathes red behind the hands until somebody opens a window.
    if (air.stuffy) {
        const float glow = 0.26f + 0.10f * sinf(static_cast<float>(now_ms % 3142u) / 500.0f);
        for (int i = 0; i < Ring::kCount; i++) ring.add(i, {glow, 0.0f, 0.0f});
    }
}

}  // namespace app
