#include "app/sky_info.hpp"

#include <cstdio>

#include "astro/sun_times.hpp"

namespace app {
namespace {

constexpr uint32_t kMoonEveryMs = 10 * 60 * 1000;

}  // namespace

void SkyInfo::update(const Timekeeper &time, const Settings &cfg, uint32_t now_ms) {
    if (!time.valid()) return;

    const LocalTime t = time.local_now();
    const int       key = t.year * 10000 + t.month * 100 + t.day;
    if (!sun_known_ || key != day_key_ || cfg.latitude_deg != lat_ || cfg.longitude_deg != lon_) {
        day_key_ = key;
        lat_ = cfg.latitude_deg;
        lon_ = cfg.longitude_deg;

        const astro::Observer observer(cfg.latitude_deg, cfg.longitude_deg, cfg.altitude_m);
        const double midnight = static_cast<double>(time.from_local(t.year, t.month, t.day, 0, 0, 0));
        const astro::SunTimes st = astro::sun_times(observer, midnight, 86400.0);

        // To the nearest minute, on the local clock.
        auto minutes = [&](double unix_s) {
            const LocalTime l = time.local(static_cast<uint32_t>(unix_s + 30.0));
            return l.hour * 60 + l.minute;
        };
        rise_min_ = st.has_rise ? minutes(st.rise) : -1;
        set_min_ = st.has_set ? minutes(st.set) : -1;
        sun_known_ = true;
    }

    if (!moon_known_ || now_ms - moon_at_ms_ >= kMoonEveryMs) {
        moon_ = astro::moon_phase(static_cast<double>(time.now()));
        moon_at_ms_ = now_ms;
        moon_known_ = true;
    }
}

void SkyInfo::format(char *out, size_t len, int minutes) {
    if (minutes < 0) {
        snprintf(out, len, "--:--");
    } else {
        snprintf(out, len, "%d:%02d", minutes / 60, minutes % 60);
    }
}

}  // namespace app
