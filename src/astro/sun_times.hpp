// Sunrise and sunset.
//
// The usual definition: the moment the top edge of the Sun meets the
// horizon, which, with the air bending its light, puts the Sun's centre
// 0.833 degrees below it. The Sun's position comes from sky.hpp and is good
// to a hundredth of a degree, so these are good to well under a minute.
//
// No hardware in here, so it compiles on the Mac too; tests/sky_host checks
// it against the solstices in Bern.

#pragma once

#include "astro/sky.hpp"

namespace astro {

struct SunTimes {
    bool   has_rise = false;
    bool   has_set = false;
    double rise = 0.0;  // Unix seconds
    double set = 0.0;
};

// The first sunrise and the first sunset in [from, from + span). Beyond the
// polar circles a day can have neither.
SunTimes sun_times(const Observer &observer, double from, double span);

}  // namespace astro
