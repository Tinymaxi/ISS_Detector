// Host-side harness for src/astro — runs on the Mac, not on the Pico.
//
// Prints what the firmware's orbit code computes for a given set of elements,
// place and time span, in a plain text form that compare.py checks against
// two independent implementations (the python-sgp4 package and PyEphem).
//
//   ./run.sh                      build, fetch nothing, compare against references
//
// Output lines:
//   POS  <unix> <x> <y> <z>                     TEME position, km
//   LOOK <unix> <az> <el> <range> <sunlit> <sun_el> <mag>
//   PASS <start> <peak> <end> <start_az> <start_el> <peak_az> <peak_el>
//        <end_az> <end_el> <mag> <stars>
//   STAT <evaluations>

#include <cstdio>
#include <cstdlib>

#include "astro/passes.hpp"
#include "astro/sgp4.hpp"
#include "astro/sky.hpp"

int main(int argc, char **argv) {
    if (argc < 8) {
        fprintf(stderr, "usage: %s <line1> <line2> <lat> <lon> <alt_m> <from_unix> <span_s>\n",
                argv[0]);
        return 2;
    }

    astro::Sgp4 sat;
    if (!sat.init(argv[1], argv[2])) {
        fprintf(stderr, "TLE rejected\n");
        return 1;
    }
    const double   lat = atof(argv[3]), lon = atof(argv[4]), alt = atof(argv[5]);
    const uint32_t from = static_cast<uint32_t>(strtoul(argv[6], nullptr, 10));
    const uint32_t span = static_cast<uint32_t>(strtoul(argv[7], nullptr, 10));

    astro::Observer obs(lat, lon, alt);

    printf("EPOCH %.3f PERIOD %.4f CAT %d\n", sat.epoch_unix(), sat.period_minutes(),
           sat.catalog_number());

    // Raw positions across the span, to compare with the reference propagator.
    for (uint32_t t = from; t <= from + span; t += span / 40 ? span / 40 : 1) {
        astro::Vec3 r;
        if (sat.position(t, r)) printf("POS %u %.6f %.6f %.6f\n", t, r.x, r.y, r.z);
    }

    // Look angles and lighting once a minute over the first day.
    const uint32_t look_span = span < 86400 ? span : 86400;
    for (uint32_t t = from; t <= from + look_span; t += 60) {
        astro::Vec3 r;
        if (!sat.position(t, r)) continue;
        const double      g = astro::gmst_rad(t);
        const astro::Vec3 sun = astro::sun_direction(t);
        const astro::Look look = obs.look_at(r, g);
        printf("LOOK %u %.4f %.4f %.3f %d %.4f %.2f\n", t, look.az_deg, look.el_deg,
               look.range_km, astro::is_sunlit(r, sun) ? 1 : 0, obs.sun_elevation_deg(sun, g),
               obs.magnitude(r, sun, g));
    }

    astro::PassFinder finder;
    finder.begin(&sat, &obs, from, span);
    while (finder.step()) {
    }
    for (int i = 0; i < finder.count(); i++) {
        const astro::Pass &p = finder.pass(i);
        printf("PASS %u %u %u %.2f %.2f %.2f %.2f %.2f %.2f %.2f %u\n", p.start, p.peak, p.end,
               p.start_az, p.start_el, p.peak_az, p.peak_el, p.end_az, p.end_el, p.magnitude,
               p.stars);
    }
    printf("STAT %u\n", finder.evaluations());
    return 0;
}
