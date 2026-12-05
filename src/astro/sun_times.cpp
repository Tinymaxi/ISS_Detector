#include "astro/sun_times.hpp"

namespace astro {
namespace {

constexpr double kHorizonDeg = -0.833;

// Steps through the day this far apart looking for the Sun crossing the
// horizon. Outside the polar circles it never rises and sets again within
// twenty minutes, so no crossing can hide between two steps.
constexpr double kScanStepS = 1200.0;

double elevation(const Observer &observer, double t) {
    return observer.sun_elevation_deg(sun_direction(t), gmst_rad(t));
}

// Halves the step down to a fraction of a second. `rising` says which side
// of the crossing is which.
double refine(const Observer &observer, double a, double b, bool rising) {
    for (int i = 0; i < 12; i++) {
        const double mid = 0.5 * (a + b);
        const bool   above = elevation(observer, mid) > kHorizonDeg;
        if (above == rising) {
            b = mid;
        } else {
            a = mid;
        }
    }
    return 0.5 * (a + b);
}

}  // namespace

SunTimes sun_times(const Observer &observer, double from, double span) {
    SunTimes     out;
    const double end = from + span;
    double       t = from;
    double       el = elevation(observer, t);
    while (t < end && !(out.has_rise && out.has_set)) {
        const double next = t + kScanStepS < end ? t + kScanStepS : end;
        const double el_next = elevation(observer, next);
        const bool   was_up = el > kHorizonDeg;
        const bool   is_up = el_next > kHorizonDeg;
        if (!was_up && is_up && !out.has_rise) {
            out.rise = refine(observer, t, next, true);
            out.has_rise = true;
        } else if (was_up && !is_up && !out.has_set) {
            out.set = refine(observer, t, next, false);
            out.has_set = true;
        }
        t = next;
        el = el_next;
    }
    return out;
}

}  // namespace astro
