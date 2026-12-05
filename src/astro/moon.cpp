#include "astro/moon.hpp"

#include <cmath>

namespace astro {
namespace {

constexpr double kDeg = 3.14159265358979323846 / 180.0;
constexpr double kSynodicDays = 29.530588853;
constexpr double kDegreesPerDay = 360.0 / kSynodicDays;  // the Moon's average gain on the Sun

double wrap360(double d) {
    d = fmod(d, 360.0);
    return d < 0.0 ? d + 360.0 : d;
}

// The Moon's elongation, 0 to 360 degrees: 0 new, 90 first quarter, 180 full.
double elongation_deg(double unix_time) {
    const double jd = unix_time / 86400.0 + 2440587.5;
    const double t = (jd - 2451545.0) / 36525.0;  // Julian centuries since 2000

    const double d = 297.8501921 + 445267.1114034 * t;   // mean elongation
    const double m = 357.5291092 + 35999.0502909 * t;    // the Sun's mean anomaly
    const double mp = 134.9633964 + 477198.8675055 * t;  // the Moon's mean anomaly

    // Meeus 48.4 gives the phase angle i; the elongation is 180 - i.
    const double i = 180.0 - d - 6.289 * sin(mp * kDeg) + 2.100 * sin(m * kDeg) -
                     1.274 * sin((2.0 * d - mp) * kDeg) - 0.658 * sin(2.0 * d * kDeg) -
                     0.214 * sin(2.0 * mp * kDeg) - 0.110 * sin(d * kDeg);
    return wrap360(180.0 - i);
}

// Days until the elongation next reaches `target`. The first guess assumes
// the Moon's average pace; it is corrected a few times, because the real pace
// varies by a quarter either way over the Moon's orbit.
double days_until(double unix_time, double target) {
    double days = wrap360(target - elongation_deg(unix_time)) / kDegreesPerDay;
    for (int k = 0; k < 4; k++) {
        double off = target - elongation_deg(unix_time + days * 86400.0);
        off = fmod(off + 540.0, 360.0) - 180.0;  // the short way round
        days += off / kDegreesPerDay;
    }
    return days < 0.0 ? days + kSynodicDays : days;
}

}  // namespace

MoonPhase moon_phase(double unix_time) {
    MoonPhase m;
    const double e = elongation_deg(unix_time);
    m.illuminated = (1.0 - cos(e * kDeg)) / 2.0;
    m.waxing = e < 180.0;
    m.days_to_full = days_until(unix_time, 180.0);
    m.days_to_new = days_until(unix_time, 0.0);
    return m;
}

}  // namespace astro
