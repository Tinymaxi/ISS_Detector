// The Moon's phase, for showing it rather than navigating by it.
//
// From the largest terms of the lunar theory (Meeus, "Astronomical
// Algorithms", chapter 48): the elongation — how far the Moon has gone round
// from the Sun since it was new — comes out within a degree or so, which puts
// full moon within an hour or two. Plenty for "in three days".
//
// No hardware in here, so it compiles on the Mac too; tests/sky_host checks
// it against eclipse dates.

#pragma once

namespace astro {

struct MoonPhase {
    double illuminated = 0.0;   // fraction of the disc lit: 0 new, 1 full
    bool   waxing = true;       // growing towards full
    double days_to_full = 0.0;  // until the next full moon
    double days_to_new = 0.0;   // until the next new moon
};

MoonPhase moon_phase(double unix_time);

}  // namespace astro
