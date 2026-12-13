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

// The sundial: a 24-hour dial with noon at the top, day a warm glow and
// night a deep blue, sunrise and sunset in orange, and the sun itself going
// round — at night a pale moonlight dot in its place.
constexpr Rgb kDialDay{0.20f, 0.12f, 0.0f};
constexpr Rgb kDialNight{0.0f, 0.012f, 0.09f};
constexpr Rgb kDialDawn{0.55f, 0.12f, 0.0f};
constexpr Rgb kSun{1.0f, 0.75f, 0.15f};
constexpr Rgb kNightNow{0.22f, 0.26f, 0.55f};

// Warmth: temperature clockwise from twelve, a pixel a degree from 15 °C, so
// 21 reaches three o'clock; humidity anticlockwise, a pixel for every 8 %.
// Indoors 18 °C is already cold and 21 just right.
struct Stop {
    float value;
    Rgb   colour;
};
constexpr Stop kTemperatureRamp[] = {
    {16.0f, {0.0f, 0.30f, 1.0f}},   // cold: blue
    {18.5f, {0.0f, 0.85f, 0.75f}},  // cool: turquoise
    {21.0f, {0.25f, 1.0f, 0.0f}},   // just right: green
    {23.5f, {1.0f, 0.55f, 0.0f}},   // warm: orange
    {26.0f, {1.0f, 0.05f, 0.0f}},   // hot: red
};
constexpr Stop kHumidityRamp[] = {
    {25.0f, {1.0f, 0.70f, 0.20f}},  // dry: sand
    {40.0f, {0.0f, 0.60f, 1.0f}},   // fine: water blue
    {60.0f, {0.0f, 0.60f, 1.0f}},
    {75.0f, {0.45f, 0.0f, 1.0f}},   // damp: violet
};
constexpr float kWarmthLevel = 0.55f;

template <int N>
Rgb ramp(const Stop (&stops)[N], float v) {
    if (v <= stops[0].value) return stops[0].colour;
    for (int i = 1; i < N; i++) {
        if (v <= stops[i].value) {
            const float t = (v - stops[i - 1].value) / (stops[i].value - stops[i - 1].value);
            return mix(stops[i - 1].colour, stops[i].colour, t);
        }
    }
    return stops[N - 1].colour;
}

const char *temperature_word(float c) {
    if (c < 18.0f) return "kalt";
    if (c < 20.0f) return "kühl";
    if (c <= 23.5f) return "angenehm";
    if (c <= 25.5f) return "warm";
    return "heiss";
}

const char *humidity_words(float pct) {
    if (pct < 30.0f) return "zu trocken";
    if (pct <= 60.0f) return "Feuchte gut";
    return "zu feucht";
}

// The airing reminder. While the air is stale, every quarter of an hour —
// the first time as soon as it turns — the ring fills with red from six
// o'clock, up both sides at once, until it is red all round, then empties
// back down to six: a slow swell, five seconds up and down, three times.
// Then the face has its ring back until the next quarter. All the time in
// between the LCD says "Bitte lüften!".
constexpr uint32_t kTideEveryMs = 15u * 60u * 1000u;
constexpr uint32_t kSwellMs = 5000;
constexpr uint32_t kSwells = 3;

// `into_ms` is how far into the reminder, 0 up to three swells.
void airing_tide(Ring &ring, uint32_t into_ms) {
    constexpr Rgb kRed{0.7f, 0.0f, 0.0f};
    const float   phase = static_cast<float>(into_ms % kSwellMs) / static_cast<float>(kSwellMs);
    // 0 to 13 and back: thirteen pixels from six o'clock to twelve, the
    // last one fading in, so the top lights only at the very crest.
    const float level = 6.5f * (1.0f - cosf(6.2832f * phase));
    ring.clear();
    for (int i = 0; i < Ring::kCount; i++) {
        const int   from_six = i <= Ring::kCount / 2 ? Ring::kCount / 2 - i : i - Ring::kCount / 2;
        const float cover = level - static_cast<float>(from_six);
        if (cover > 0.0f) ring.set(i, kRed.scaled(cover > 1.0f ? 1.0f : cover));
    }
}

// The air in a word, by the same levels as the CO2 arc's colours: green
// "prima", yellow "gut", orange "bald lüften", red (or stale for a while)
// "Bitte lüften!".
const char *air_word(const Air &air) {
    if (air.stuffy) return "Bitte lüften!";
    switch (air.level()) {
        case 0:  return "Luft prima";
        case 1:  return "Luft gut";
        case 2:  return "Bald lüften";
        default: return "Bitte lüften!";
    }
}

// "2h05" or "45min", for how long until the sun comes or goes.
void format_span(char *out, size_t len, int minutes) {
    if (minutes >= 60) {
        snprintf(out, len, "%dh%02d", minutes / 60, minutes % 60);
    } else {
        snprintf(out, len, "%dmin", minutes);
    }
}

// A ring colour made into a backlight: as bright as it goes, so that a dim
// colour on the ring does not leave the LCD hard to read.
Colour full(const Rgb &c) {
    const float top = c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b);
    if (top <= 0.0f) return {255, 170, 60};
    return {to_byte(c.r / top), to_byte(c.g / top), to_byte(c.b / top)};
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

    // The knob press moves the ring on to its next face. The date it used to
    // say is on the top line all the time anyway.
    if (in.click) {
        Settings &cfg = app_.settings.get();
        const int count = static_cast<int>(ClockFace::kCount);
        cfg.clock_face = static_cast<uint8_t>((cfg.clock_face % count + 1) % count);
        app_.save_settings_soon();

        app_.sounds.play(Sound::kSelect);
        char place[24];
        snprintf(place, sizeof(place), "Ring %d von %d", cfg.clock_face + 1, count);
        app_.toast(clock_face_name(cfg.clock_face), place, kThemeToastMs);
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

// The LCD takes the colour of what the ring shows, gliding from one to the
// next (see Screen::backlight).
Colour ClockMode::backlight() const {
    constexpr Colour kAmber{255, 170, 60};
    if (!app_.time.valid()) return kAmber;
    const Air &air = app_.air();

    switch (static_cast<ClockFace>(app_.settings.get().clock_face % static_cast<int>(ClockFace::kCount))) {
        case ClockFace::kSun: {
            const int rise = app_.sky.sunrise_min();
            const int set = app_.sky.sunset_min();
            if (!app_.sky.sun_known() || rise < 0 || set < 0) return kAmber;
            const LocalTime t = app_.time.local_now();
            const int       now = t.hour * 60 + t.minute;
            // Orange for the half hour either side of sunrise and sunset,
            // gold in the day, deep blue at night.
            if ((now > rise - 30 && now < rise + 30) || (now > set - 30 && now < set + 30)) return {255, 90, 20};
            return now >= rise && now < set ? Colour{255, 180, 30} : Colour{40, 60, 255};
        }
        case ClockFace::kMoon:
            return {150, 170, 255};  // moonlight
        case ClockFace::kAir:
            if (!air.valid) return {60, 255, 100};
            switch (air.level()) {
                case 0:  return {60, 255, 100};
                case 1:  return {255, 220, 0};
                case 2:  return {255, 120, 0};
                default: return {255, 30, 20};
            }
        case ClockFace::kWarmth:
            if (!air.valid) return kAmber;
            return full(ramp(kTemperatureRamp, air.temperature_c));
        case ClockFace::kIss: {
            if (app_.iss.active() != nullptr) return {120, 255, 120};  // it is up, and can be seen
            const auto &live = app_.iss.live();
            if (!live.valid || live.look.el_deg < 0.0) return {40, 110, 255};
            // Above the horizon, out of sight in daylight: blue going white
            // the higher it is.
            const float k = static_cast<float>(live.look.el_deg) / 60.0f;
            return full(mix({0.16f, 0.43f, 1.0f}, {0.85f, 0.9f, 1.0f}, k > 1.0f ? 1.0f : k));
        }
        default:
            // The clock's hands: the hour hand's colour in the set chosen.
            return full(look_.hour_hand);
    }
}

const char *clock_face_name(int face) {
    static const char *const kNames[] = {"Uhr", "Sonnenuhr", "Mond", "Luft", "Wärme", "ISS", "Ring aus"};
    static_assert(sizeof(kNames) / sizeof(kNames[0]) == static_cast<int>(ClockFace::kCount),
                  "a name for every face");
    return kNames[face % static_cast<int>(ClockFace::kCount)];
}

// The bottom line for the clock's own hands: whatever is worth knowing, in
// turn.
void ClockMode::clock_info(Info *info, int &n, uint32_t now_ms) {
    (void)now_ms;
    const Air &air = app_.air();

    const uint32_t     now = app_.time.now();
    const astro::Pass *target = app_.iss.target();
    if (target != nullptr) {
        if (now >= target->start && now <= target->end) {
            snprintf(info[n++], sizeof(Info), SYM_ISS " ISS ist da!");
        } else if (target->start > now) {
            char until[24];
            App::format_until(until, sizeof(until), target->start - now);
            snprintf(info[n++], sizeof(Info), SYM_ISS " in %s", until);
        }
    } else if (app_.iss.searching()) {
        snprintf(info[n++], sizeof(Info), SYM_ISS " suche ISS...");
    }
    // Past two weeks the times above may be minutes out; ISS says more.
    if (app_.iss.elements_stale() && !app_.iss.demo()) {
        snprintf(info[n++], sizeof(Info), SYM_ISS " Daten alt");
    }

    // Fine air with the temperature; anything worse as its word alone. Stale
    // air ("Bitte lüften!") is already on the list from draw().
    if (air.valid && !air.stuffy) {
        if (air.level() <= 1) {
            snprintf(info[n++], sizeof(Info), "Luft gut  %.1f" SYM_DEG "C",
                     static_cast<double>(air.temperature_c));
        } else {
            snprintf(info[n++], sizeof(Info), "%s", air_word(air));
        }
    }

    // Sunrise and sunset, worked out on the box: "Sonne 7:42-16:51".
    if (app_.sky.sun_known()) {
        char rise[8], set[8];
        SkyInfo::format(rise, sizeof(rise), app_.sky.sunrise_min());
        SkyInfo::format(set, sizeof(set), app_.sky.sunset_min());
        snprintf(info[n++], sizeof(Info), "Sonne %s-%s", rise, set);
    }
}

// The bottom line for any other face: what the ring is showing, in words.
void ClockMode::face_info(Info *info, int &n, uint32_t now_ms) {
    const Air      &air = app_.air();
    const LocalTime t = app_.time.local_now();

    switch (static_cast<ClockFace>(app_.settings.get().clock_face)) {
        case ClockFace::kClock:
        case ClockFace::kOff:  // the ring dark, the LCD as for the hands
            clock_info(info, n, now_ms);
            break;

        case ClockFace::kSun: {
            const int rise = app_.sky.sunrise_min();
            const int set = app_.sky.sunset_min();
            if (!app_.sky.sun_known() || rise < 0 || set < 0) break;
            char a[8], b[8], span[12];
            SkyInfo::format(a, sizeof(a), rise);
            SkyInfo::format(b, sizeof(b), set);
            snprintf(info[n++], sizeof(Info), "Sonne %s-%s", a, b);
            const int now_min = t.hour * 60 + t.minute;
            if (now_min >= rise && now_min < set) {
                format_span(span, sizeof(span), set - now_min);
                snprintf(info[n++], sizeof(Info), "Hell noch %s", span);
            } else {
                format_span(span, sizeof(span), (rise - now_min + 24 * 60) % (24 * 60));
                snprintf(info[n++], sizeof(Info), "Nacht noch %s", span);
            }
            break;
        }

        case ClockFace::kMoon: {
            if (!app_.sky.moon_known()) break;
            const astro::MoonPhase &m = app_.sky.moon();
            snprintf(info[n++], sizeof(Info), "%s", moon_phase_name(m));
            const int days = static_cast<int>(m.days_to_full + 0.5);
            if (m.days_to_full < 0.5 || m.days_to_full > 29.0) {
                snprintf(info[n++], sizeof(Info), "Heute Vollmond!");
            } else if (days == 1) {
                snprintf(info[n++], sizeof(Info), "Morgen Vollmond");
            } else {
                snprintf(info[n++], sizeof(Info), "In %d Tagen voll", days);
            }
            break;
        }

        case ClockFace::kAir:
            if (!air.sensor) {
                snprintf(info[n++], sizeof(Info), "Kein CO2-Sensor");
            } else if (!air.valid) {
                snprintf(info[n++], sizeof(Info), "Luft: misst...");
            } else {
                snprintf(info[n++], sizeof(Info), "%s", air_word(air));
                snprintf(info[n++], sizeof(Info), "CO2 %u ppm", air.co2_ppm);
            }
            break;

        case ClockFace::kWarmth:
            if (!air.valid) {
                snprintf(info[n++], sizeof(Info), "%s", air.sensor ? "Wärme: misst..." : "Kein Sensor");
            } else {
                snprintf(info[n++], sizeof(Info), "%.1f" SYM_DEG "C %s",
                         static_cast<double>(air.temperature_c), temperature_word(air.temperature_c));
                snprintf(info[n++], sizeof(Info), "%.0f%% %s", static_cast<double>(air.humidity_pct),
                         humidity_words(air.humidity_pct));
            }
            break;

        case ClockFace::kIss: {
            const auto &live = app_.iss.live();
            if (live.valid) {
                const double lat = live.ground.lat_deg, lon = live.ground.lon_deg;
                snprintf(info[n++], sizeof(Info), "über %2.0f" SYM_DEG "%c %3.0f" SYM_DEG "%c",
                         lat < 0 ? -lat : lat, lat < 0 ? 'S' : 'N', lon < 0 ? -lon : lon, lon < 0 ? 'W' : 'O');
                snprintf(info[n++], sizeof(Info), "ISS %.0f km %s", live.look.range_km,
                         astro::compass_point(live.look.az_deg));
            }
            const uint32_t     now = app_.time.now();
            const astro::Pass *target = app_.iss.target();
            if (target != nullptr && now >= target->start && now <= target->end) {
                snprintf(info[n++], sizeof(Info), SYM_ISS " ISS ist da!");
            } else if (target != nullptr && target->start > now) {
                char until[24];
                App::format_until(until, sizeof(until), target->start - now);
                snprintf(info[n++], sizeof(Info), SYM_ISS " in %s", until);
            }
            break;
        }

        default:
            break;
    }
}

void ClockMode::draw(uint32_t now_ms) {
    Screen         &lcd = app_.screen;
    Ring           &ring = app_.ring;
    const Settings &cfg = app_.settings.get();
    const Air      &air = app_.air();
    const ClockFace face = static_cast<ClockFace>(cfg.clock_face % static_cast<int>(ClockFace::kCount));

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

    // --- bottom row: what the ring shows, and anything urgent, in turn -------
    Info info[kInfoMax];
    int  n = 0;

    if (app_.birthday_today()) snprintf(info[n++], sizeof(Info), "Alles Gute!");

    // A kitchen timer counting, first, because it is what somebody is
    // waiting for.
    const KitchenTimer &tm = app_.timer;
    if (!tm.idle()) {
        const uint32_t      shown = tm.shown_ms(now_ms);
        const unsigned long s = tm.stopwatch() ? shown / 1000 : (shown + 999) / 1000;
        snprintf(info[n++], sizeof(Info), "%s %02lu:%02lu%s", tm.stopwatch() ? "Stoppuhr" : "Timer",
                 s / 60, s % 60, tm.paused() ? " Pause" : "");
    }

    // The air as a word rather than a number of ppm, which means nothing to
    // the person the box is for. The air face says it itself.
    if (air.stuffy && face != ClockFace::kAir) snprintf(info[n++], sizeof(Info), "Bitte lüften!");

    face_info(info, n, now_ms);

    // The WiFi only when there is something to do about it — not when it has
    // been switched off on purpose.
    if (app_.network.enabled() && n < kInfoMax) {
        if (!app_.settings.wifi_configured()) {
            snprintf(info[n++], sizeof(Info), "WLAN einrichten");
        } else if (app_.network.daily()) {
            // Asleep is how it should be; only a failed day is worth saying,
            // and why, so that something can be done about it.
            if (app_.network.sync_failing() && !app_.network.syncing() && n + 1 < kInfoMax) {
                snprintf(info[n++], sizeof(Info), "WLAN: kein Sync");
                snprintf(info[n++], sizeof(Info), "%s", app_.network.sync_failure());
            }
        } else if (!app_.wifi().up()) {
            snprintf(info[n++], sizeof(Info), "WLAN %s", app_.network.wifi_status());
        }
    }

    lcd.line(1, n > 0 ? info[(now_ms / kInfoHoldMs) % static_cast<uint32_t>(n)] : "");

    // --- the ring ------------------------------------------------------------
    switch (face) {
        case ClockFace::kSun:
            draw_sundial(t);
            break;
        case ClockFace::kMoon:
            ring.clear();
            if (app_.sky.moon_known()) moon_ring(ring, app_.sky.moon());
            break;
        case ClockFace::kAir:
            ring.clear();
            if (air.valid) {
                co2_ring(ring, air.co2_ppm, air.level(), now_ms);
            } else {
                ring.dot(static_cast<float>(now_ms % 2400) / 100.0f, {0.0f, 0.6f, 0.2f});
            }
            break;
        case ClockFace::kWarmth:
            draw_warmth(now_ms);
            break;
        case ClockFace::kIss: {
            const auto &live = app_.iss.live();
            if (!live.valid) {
                app_.orbit_frame(now_ms);
                return;
            }
            ring.clear();
            compass_ring(ring, live.look, app_.iss.active() != nullptr, now_ms);
            break;
        }
        case ClockFace::kOff:
            ring.clear();
            break;
        default:
            draw_hands(t, ms, now_ms);
            break;
    }

    // Stale air: the airing reminder, over whatever the face shows, for
    // fifteen seconds every quarter of an hour (see airing_tide). Never over
    // the ISS — its face, or any face while a pass is up — and not on a ring
    // switched off. Never a sound for it: it could be the middle of the night.
    if (air.stuffy && face != ClockFace::kIss && face != ClockFace::kOff && app_.iss.active() == nullptr) {
        const uint32_t into = (now_ms - air.stuffy_since_ms) % kTideEveryMs;
        if (into < kSwells * kSwellMs) airing_tide(ring, into);
    }

    // Einstellungen > Uhr-Ring: the whole ring a step or two dimmer, after
    // the gamma curve, so that even the faintest marks stay lit.
    static constexpr uint8_t kDim[kClockRingDimChoices] = {255, 40, 14};
    ring.set_dim(kDim[clock_ring_dim(cfg.flags)]);
}

// The analogue clock. From the bottom up: whatever the look lays round the
// whole ring, the marks at three, six and nine, and twelve o'clock — which is
// always the dark one, so there is no mistaking which way up the dial is.
void ClockMode::draw_hands(const LocalTime &t, uint32_t ms, uint32_t now_ms) {
    (void)now_ms;
    Ring &ring = app_.ring;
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
}

// The sundial: a pixel an hour, noon at the top and midnight at the bottom.
void ClockMode::draw_sundial(const LocalTime &t) {
    Ring     &ring = app_.ring;
    const int rise = app_.sky.sun_known() ? app_.sky.sunrise_min() : -1;
    const int set = app_.sky.sun_known() ? app_.sky.sunset_min() : -1;
    auto      position = [](float minutes) { return (minutes - 12.0f * 60.0f) / 60.0f; };

    for (int i = 0; i < Ring::kCount; i++) {
        const int  minutes = (12 * 60 + i * 60) % (24 * 60);  // the hour this pixel stands for
        const bool day = rise >= 0 && set >= 0 && minutes >= rise && minutes < set;
        ring.set(i, day ? kDialDay : kDialNight);
    }
    if (rise >= 0) ring.dot(position(static_cast<float>(rise)), kDialDawn);
    if (set >= 0) ring.dot(position(static_cast<float>(set)), kDialDawn);

    const int   now_min = t.hour * 60 + t.minute;
    const float now = static_cast<float>(now_min) + static_cast<float>(t.second) / 60.0f;
    const bool  day = rise >= 0 && set >= 0 && now_min >= rise && now_min < set;
    if (day) {
        // The sun, with a soft glow either side of it.
        ring.dot(position(now), kSun);
        ring.dot(position(now) - 1.0f, kSun.scaled(0.18f));
        ring.dot(position(now) + 1.0f, kSun.scaled(0.18f));
    } else {
        ring.dot(position(now), kNightNow);
    }
}

// Warmth and humidity: two arcs from twelve o'clock, temperature clockwise
// and humidity anticlockwise, each in the colour of what it reads.
void ClockMode::draw_warmth(uint32_t now_ms) {
    Ring      &ring = app_.ring;
    const Air &air = app_.air();
    ring.clear();
    if (!air.valid) {
        ring.dot(static_cast<float>(now_ms % 2400) / 100.0f, {0.6f, 0.3f, 0.0f});
        return;
    }

    const float half = Ring::kCount / 2.0f;
    float       warm = air.temperature_c - 15.0f;  // a pixel a degree from 15 °C
    warm = warm < 0.5f ? 0.5f : (warm > half ? half : warm);
    ring.arc(0.0f, warm, ramp(kTemperatureRamp, air.temperature_c).scaled(kWarmthLevel));

    float wet = air.humidity_pct / 100.0f * half;  // half the ring is 100 %
    wet = wet < 0.5f ? 0.5f : (wet > half - 0.5f ? half - 0.5f : wet);
    const Rgb water = ramp(kHumidityRamp, air.humidity_pct).scaled(kWarmthLevel);
    for (int j = 0; j < Ring::kCount / 2; j++) {
        const float cover = wet - static_cast<float>(j);
        if (cover <= 0.0f) break;
        ring.set(Ring::kCount - 1 - j, water.scaled(cover > 1.0f ? 1.0f : cover));
    }
}

}  // namespace app
