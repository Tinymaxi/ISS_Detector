#include <cmath>
#include <cstdio>
#include <cstring>

#include "app/modes/modes.hpp"

namespace app {
namespace {

constexpr Colour kFar{60, 140, 255};       // more than an hour to go
constexpr Colour kNear{0, 220, 255};       // within the hour
constexpr Colour kImminent{255, 255, 255}; // the last minute
constexpr Colour kOverhead{120, 255, 120}; // it is up

// The ring turns from the idle orbit into a countdown this long before.
constexpr uint32_t kArcSeconds = 600;

constexpr uint32_t kAlternateMs = 4000;

float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

}  // namespace

void IssMode::enter() { view_ = View::kCountdown; }

// The two lines that describe a pass: when, and how good.
//
//   ◆Mo 16.11. 17:46        the station (or a bell, if this is the one
//   ★★★★★ 57° SW>O          somebody asked to be called for), day and time;
//                           then stars, how high it gets, and where it goes
//                           from and to.
void IssMode::pass_lines(const astro::Pass &pass, char marker, char *line0, char *line1) const {
    const LocalTime t = app_.time.local(pass.start);
    const char     *icon = marker == 'b' ? SYM_BELL : (marker == '>' ? ">" : SYM_ISS);
    snprintf(line0, 48, "%s%s %02d.%02d. %02d:%02d", icon, weekday_short(t.weekday), t.day,
             t.month, t.hour, t.minute);

    char stars[32] = "";
    for (int i = 0; i < 5; i++) strcat(stars, i < pass.stars ? SYM_STAR : " ");
    snprintf(line1, 64, "%s %2.0f" SYM_DEG " %s>%s", stars, static_cast<double>(pass.peak_el),
             astro::compass_point(pass.start_az), astro::compass_point(pass.end_az));
}

// Orbit data over two weeks old, which happens when the box has been off the
// network that long: the pass times may be minutes out. The countdown then
// gives every third page to saying so — when the data is from, and what to
// do about it.
bool IssMode::stale() const { return app_.iss.elements_stale() && !app_.iss.demo(); }

void IssMode::draw_stale() {
    Screen        &lcd = app_.screen;
    const uint32_t now = app_.time.now();
    const uint32_t age_s = static_cast<uint32_t>(app_.iss.elements_age_days() * 86400.0f);
    const LocalTime from = app_.time.local(now > age_s ? now - age_s : 0);
    lcd.linef(0, "Daten vom %02d.%02d.", from.day, from.month);
    // Switched off is the usual reason, and the one there is a switch for.
    lcd.line(1, app_.network.enabled() ? "Zeiten ungenau" : "WLAN-Funk an!");
}

void IssMode::handle(const Input &in) {
    IssTracker &iss = app_.iss;

    switch (view_) {
        case View::kCountdown:
            if (in.click) {
                // Open the list on the pass already chosen, if there is one.
                list_index_ = iss.count() > 0 ? 0 : -1;
                for (int i = 0; i < iss.count(); i++) {
                    if (iss.is_armed(iss.pass(i))) list_index_ = i;
                }
                view_ = View::kList;
                app_.sounds.play(Sound::kSelect);
            } else if (in.button_tap) {
                view_ = View::kWhere;
                app_.sounds.play(Sound::kSelect);
            }
            break;

        case View::kList:
            if (in.turn != 0) {
                list_index_ = clamp_add(list_index_, in.turn, -1, iss.count() - 1);
                app_.sounds.tick(in.turn);
            }
            if (in.click) {
                if (list_index_ >= 0 && list_index_ < iss.count()) {
                    const astro::Pass &p = iss.pass(list_index_);
                    iss.arm(p);
                    const LocalTime t = app_.time.local(p.start);
                    char            when[40];
                    snprintf(when, sizeof(when), "%s %02d.%02d. %02d:%02d", weekday_short(t.weekday),
                             t.day, t.month, t.hour, t.minute);
                    app_.toast(SYM_BELL " ISS-Alarm für", when, 3000);
                } else {
                    iss.disarm();
                    app_.toast("ISS-Alarm:", "immer die nächste", 3000);
                }
                app_.sounds.play(Sound::kSaved);
                view_ = View::kCountdown;
            } else if (in.hold || in.button) {
                app_.sounds.play(Sound::kBack);
                view_ = View::kCountdown;
            }
            break;

        case View::kWhere:
            if (in.click || in.button || in.hold) {
                app_.sounds.play(Sound::kBack);
                view_ = View::kCountdown;
            }
            break;
    }
}

// The compass. Twelve o'clock on the ring is north, by the arrow on the case,
// and each pixel is fifteen degrees. Colour is height: deep blue while the
// station is under the horizon, brightening as it climbs, white overhead.
void IssMode::draw_compass(const astro::Look &look, bool pulsing, uint32_t now_ms) {
    Ring &ring = app_.ring;
    ring.clear();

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

void IssMode::draw_countdown(uint32_t now_ms) {
    Screen     &lcd = app_.screen;
    Digits     &digits = app_.digits;
    IssTracker &iss = app_.iss;

    if (!app_.time.valid() && !iss.demo()) {
        lcd.line(0, "Uhrzeit fehlt");
        lcd.line(1, app_.settings.wifi_configured() ? app_.network.wifi_status() : "WLAN einrichten");
        digits.colour(kFar);
        digits.text("----");
        app_.orbit_frame(now_ms);
        return;
    }

    const astro::Pass *p = iss.target();
    if (p == nullptr) {
        digits.colour(kFar);
        digits.text("ISS");
        if (iss.searching() || !iss.searched()) {
            lcd.line(0, "Suche ISS...");
            lcd.linef(1, "%d%%", static_cast<int>(iss.progress() * 100.0f));
        } else {
            // Stretches of two or three weeks with nothing visible are normal:
            // the passes simply fall in daylight or deep night for a while.
            if (stale() && (now_ms / kAlternateMs) % 2 == 1) {
                draw_stale();
            } else {
                const LocalTime h = app_.time.local(iss.horizon());
                lcd.line(0, "Keine ISS-Sicht");
                lcd.linef(1, "bis %02d.%02d.", h.day, h.month);
            }
        }
        app_.orbit_frame(now_ms);
        return;
    }

    const uint32_t now = app_.time.now();
    char           line0[48], line1[64];

    // --- it is up --------------------------------------------------------------
    if (now >= p->start && now <= p->end) {
        const astro::Look &look = iss.live().look;
        const uint32_t     left = p->end - now;

        snprintf(line0, sizeof(line0), "ISS! %-2s %2.0f" SYM_DEG " hoch", astro::compass_point(look.az_deg),
                 static_cast<double>(look.el_deg < 0.0 ? 0.0 : look.el_deg));
        lcd.line(0, line0);

        char stars[32] = "";
        for (int i = 0; i < p->stars; i++) strcat(stars, SYM_STAR);
        snprintf(line1, sizeof(line1), "noch %lu:%02lu %s", static_cast<unsigned long>(left / 60),
                 static_cast<unsigned long>(left % 60), stars);
        lcd.line(1, line1);

        digits.colour(kOverhead);
        digits.pair(static_cast<int>(left / 60), static_cast<int>(left % 60), true);
        draw_compass(look, true, now_ms);
        return;
    }

    // --- it is coming ----------------------------------------------------------
    const uint32_t left = p->start > now ? p->start - now : 0;

    // In turn: how long until it comes, how good it will be, and — if the
    // orbit data is old — that. In the last minute, only how long.
    pass_lines(*p, iss.armed() || iss.demo() ? 'b' : 'i', line0, line1);
    const uint32_t page = (now_ms / kAlternateMs) % (stale() ? 3u : 2u);
    if (page == 2 && left >= 60) {
        draw_stale();
    } else {
        lcd.line(0, line0);
        if (page == 0 || left < 60) {
            char until[24];
            App::format_until(until, sizeof(until), left);
            lcd.linef(1, "in %s", until);
        } else {
            lcd.line(1, line1);
        }
    }

    const bool blink = app_.time.ms_in_second() < 500;
    if (left >= 100 * 3600) {
        // Past ninety-nine hours the digits cannot show hours and minutes.
        digits.colour(kFar);
        char days[8];
        snprintf(days, sizeof(days), "%2lud", static_cast<unsigned long>(left / 86400));
        digits.text(days);
    } else if (left >= 3600) {
        digits.colour(kFar);
        digits.clock(static_cast<int>(left / 3600), static_cast<int>((left % 3600) / 60), blink);
    } else {
        digits.colour(left < 60 ? kImminent : kNear);
        digits.pair(static_cast<int>(left / 60), static_cast<int>(left % 60), true);
    }

    if (left > kArcSeconds) {
        app_.orbit_frame(now_ms);
        return;
    }

    // The last ten minutes: the ring is a fuse burning down, one pixel every
    // twenty-five seconds. In the last minute it refills and burns once more,
    // a pixel every two and a half seconds, and flashes on each of the final
    // ten.
    Ring &ring = app_.ring;
    ring.clear();
    const float sub = 1.0f - static_cast<float>(app_.time.ms_in_second()) / 1000.0f;
    const float exact = (left > 0 ? static_cast<float>(left - 1) : 0.0f) + sub;
    if (left >= 60) {
        ring.arc(0.0f, Ring::kCount * exact / static_cast<float>(kArcSeconds), {0.0f, 0.45f, 1.0f});
    } else {
        const float beat = left <= 10 && app_.time.ms_in_second() < 160 ? 0.55f : 0.0f;
        ring.fill({beat, beat, beat});
        ring.arc(0.0f, Ring::kCount * exact / 60.0f, {0.75f, 0.90f, 1.0f});
    }
}

void IssMode::draw_list() {
    Screen     &lcd = app_.screen;
    Digits     &digits = app_.digits;
    Ring       &ring = app_.ring;
    IssTracker &iss = app_.iss;

    // The list can shrink while it is open, as passes go by.
    if (list_index_ >= iss.count()) list_index_ = iss.count() - 1;

    ring.clear();
    digits.colour(kFar);

    if (list_index_ < 0) {
        lcd.line(0, iss.armed() ? " Automatisch" : SYM_TICK "Automatisch");
        lcd.line(1, iss.count() > 0 ? "nächste ISS" : "noch keine Liste");
        digits.text("Auto");
        return;
    }

    const astro::Pass &p = iss.pass(list_index_);
    char               line0[48], line1[64];
    pass_lines(p, iss.is_armed(p) ? 'b' : '>', line0, line1);
    lcd.line(0, line0);
    lcd.line(1, line1);

    const LocalTime t = app_.time.local(p.start);
    digits.clock(t.hour, t.minute, true);

    // A preview on the compass: green where it appears, red where it goes,
    // and a white mark at its highest point, brighter the higher that is.
    ring.add(0, {0.26f, 0.0f, 0.0f});
    ring.dot(p.start_az / 15.0f, {0.0f, 0.85f, 0.15f});
    ring.dot(p.end_az / 15.0f, {0.85f, 0.05f, 0.0f});
    const float top = 0.35f + 0.65f * clamp01(p.peak_el / 70.0f);
    ring.dot(p.peak_az / 15.0f, {top, top, top});
}

void IssMode::draw_where() {
    Screen     &lcd = app_.screen;
    Digits     &digits = app_.digits;
    const auto &live = app_.iss.live();

    digits.colour(kNear);
    if (!live.valid) {
        lcd.line(0, "Wo ist die ISS?");
        lcd.line(1, app_.time.valid() ? "rechne..." : "Uhrzeit fehlt");
        digits.text("----");
        app_.ring.clear();
        return;
    }

    lcd.linef(0, "ISS %5.0f km %s", live.look.range_km, astro::compass_point(live.look.az_deg));

    // Where on the map it is flying over at this moment.
    const double lat = live.ground.lat_deg, lon = live.ground.lon_deg;
    lcd.linef(1, "über %2.0f" SYM_DEG "%c %3.0f" SYM_DEG "%c", lat < 0 ? -lat : lat, lat < 0 ? 'S' : 'N',
              lon < 0 ? -lon : lon, lon < 0 ? 'W' : 'O');

    // Distance: plain kilometres up to 9999, then thousands with two
    // decimals ("12.34" is 12 340 km, about as far away as it ever gets).
    const int km = static_cast<int>(live.look.range_km + 0.5);
    if (km < 10000) {
        digits.number(km);
    } else {
        char far[16];
        snprintf(far, sizeof(far), "%02d.%02d", km / 1000, (km % 1000) / 10);
        digits.text(far);
    }

    draw_compass(live.look, false, app_.now_ms());
}

void IssMode::draw(uint32_t now_ms) {
    switch (view_) {
        case View::kCountdown: draw_countdown(now_ms); break;
        case View::kList:      draw_list(); break;
        case View::kWhere:     draw_where(); break;
    }
}

}  // namespace app
