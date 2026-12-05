// Host-side check of the sunrise, sunset and Moon sums — runs on the Mac.
//
// Against times that are known well enough to need no reference library:
//
//   Sunrise and sunset in Bern at the two solstices of 2026, worked out by
//   hand from the sunrise equation, to within four minutes.
//
//   Four eclipses: a solar eclipse is a new moon and a lunar eclipse a full
//   one, to the minute. The phase sums must find each within three hours.
//
//   ./run.sh        build and run; exits non-zero if anything fails

#include <cmath>
#include <cstdio>

#include "astro/moon.hpp"
#include "astro/sun_times.hpp"

namespace {

int g_failures = 0;

void expect(bool ok, const char *what) {
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) g_failures++;
}

// Unix seconds for a UTC date and time.
double utc(int y, int mo, int d, int h, int mi) {
    // Days from 1970-01-01, by the usual civil-from-days arithmetic.
    y -= mo <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const int yoe = y - era * 400;
    const int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const long days = static_cast<long>(era) * 146097 + doe - 719468;
    return static_cast<double>(days) * 86400.0 + h * 3600.0 + mi * 60.0;
}

void hhmm(double unix_s, char out[8]) {
    const long s = static_cast<long>(unix_s) % 86400;
    snprintf(out, 8, "%02ld:%02ld", s / 3600, (s / 60) % 60);
}

void check_sun(const char *what, double day, double rise_expect, double set_expect) {
    const astro::Observer obs(46.948, 7.4474, 540.0);
    const astro::SunTimes st = astro::sun_times(obs, day, 86400.0);
    char                  r[8], s[8], re[8], se[8];
    hhmm(st.rise, r);
    hhmm(st.set, s);
    hhmm(rise_expect, re);
    hhmm(set_expect, se);
    printf("%s: rise %s UTC (about %s), set %s UTC (about %s)\n", what, r, re, s, se);
    expect(st.has_rise && fabs(st.rise - rise_expect) < 240.0, "sunrise within four minutes");
    expect(st.has_set && fabs(st.set - set_expect) < 240.0, "sunset within four minutes");
}

void check_moon(const char *what, double when, bool full) {
    const astro::MoonPhase at = astro::moon_phase(when);
    // From ten days before, the predicted moment should land on the eclipse.
    const astro::MoonPhase before = astro::moon_phase(when - 10.0 * 86400.0);
    const double predicted = when - 10.0 * 86400.0 +
                             (full ? before.days_to_full : before.days_to_new) * 86400.0;
    const double off_h = (predicted - when) / 3600.0;
    printf("%s: lit %.3f, predicted from ten days before %+.1f h out\n", what, at.illuminated, off_h);
    if (full) {
        expect(at.illuminated > 0.99, "nearly all lit");
    } else {
        expect(at.illuminated < 0.01, "nearly all dark");
    }
    expect(fabs(off_h) < 3.0, "found within three hours");
}

}  // namespace

int main() {
    // Worked by hand: solar noon from the longitude and the equation of time,
    // half the day from the hour angle at -0.833 degrees.
    check_sun("Bern, 21 June 2026", utc(2026, 6, 21, 0, 0), utc(2026, 6, 21, 3, 35),
              utc(2026, 6, 21, 19, 29));
    check_sun("Bern, 21 December 2026", utc(2026, 12, 21, 0, 0), utc(2026, 12, 21, 7, 13),
              utc(2026, 12, 21, 15, 44));

    check_moon("new moon, solar eclipse 8 April 2024", utc(2024, 4, 8, 18, 21), false);
    check_moon("full moon, lunar eclipse 14 March 2025", utc(2025, 3, 14, 6, 55), true);
    check_moon("full moon, lunar eclipse 7 September 2025", utc(2025, 9, 7, 18, 9), true);
    check_moon("new moon, solar eclipse 12 August 2026", utc(2026, 8, 12, 17, 37), false);

    // Waxing and waning the right way round: a week after new, a week after full.
    expect(astro::moon_phase(utc(2024, 4, 15, 18, 0)).waxing, "a week after new it is waxing");
    expect(!astro::moon_phase(utc(2025, 3, 21, 7, 0)).waxing, "a week after full it is waning");

    if (g_failures == 0) {
        printf("all good\n");
        return 0;
    }
    printf("%d failure(s)\n", g_failures);
    return 1;
}
