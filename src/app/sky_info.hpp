// The Sun and the Moon over home.
//
// Worked out from the clock and the saved location, not fetched: sunrise and
// sunset once a day (or when the location changes), the Moon's phase every ten
// minutes. Each is a few milliseconds of sums, so it needs no network and
// works with the WiFi switched off.

#pragma once

#include <cstddef>
#include <cstdint>

#include "app/settings.hpp"
#include "app/timekeeper.hpp"
#include "astro/moon.hpp"

namespace app {

class SkyInfo {
public:
    // Recomputes whatever has gone stale. Cheap when nothing has.
    void update(const Timekeeper &time, const Settings &cfg, uint32_t now_ms);

    // Today's, in minutes after local midnight, or -1 if the Sun does not
    // rise or set today.
    bool sun_known() const { return sun_known_; }
    int  sunrise_min() const { return rise_min_; }
    int  sunset_min() const { return set_min_; }

    bool                    moon_known() const { return moon_known_; }
    const astro::MoonPhase &moon() const { return moon_; }

    // "7:42", or "--:--" for none.
    static void format(char *out, size_t len, int minutes);

private:
    bool  sun_known_ = false;
    int   day_key_ = -1;  // the local date the times are for
    float lat_ = 0.0f, lon_ = 0.0f;
    int   rise_min_ = -1, set_min_ = -1;

    bool             moon_known_ = false;
    uint32_t         moon_at_ms_ = 0;
    astro::MoonPhase moon_{};
};

}  // namespace app
