// SGP4 — where a satellite is, worked out on the box itself.
//
// The ISS's orbit is published as a "two-line element set": two lines of
// fixed-width text holding the six numbers that describe an orbit, plus a
// drag term. SGP4 is the model those numbers are fitted to, so it is also the
// only correct way to turn them back into a position. This is the near-earth
// half of Vallado's reference implementation ("Revisiting Spacetrack Report
// #3"), which is all the ISS needs: the deep-space half only applies to orbits
// slower than 225 minutes, and the station goes round in 93.
//
// Why compute here instead of asking a web service for pass times? Because
// then the box needs the network only to refresh two lines of text every day
// or so. With no WiFi at all it keeps predicting for a couple of weeks, there
// is no account or API key for anyone to register, and the same few lines of
// maths also give the live compass bearing during a pass.
//
// Nothing in src/astro touches the Pico SDK. That is deliberate: the same
// files compile on the Mac, where tests/astro_host checks them against two
// independent reference implementations before anything is flashed.
//
// Everything is in double precision. In single precision the mean anomaly a
// week from the epoch is only good to a few hundred metres, and those errors
// run straight through into the pass times.

#pragma once

#include <cstdint>

namespace astro {

struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;
};

class Sgp4 {
public:
    // Parses both lines and prepares the propagator. False if either line is
    // malformed, fails its checksum, or describes an orbit this near-earth
    // model does not cover. A failed init leaves the object invalid.
    bool init(const char *line1, const char *line2);

    bool valid() const { return valid_; }

    // The moment the elements were fitted, as Unix time. Predictions are best
    // near it and degrade by roughly a second of pass time per day away.
    double epoch_unix() const { return epoch_unix_; }

    int    catalog_number() const { return catalog_; }
    double period_minutes() const;

    // Position at a Unix time, in kilometres, in the TEME frame (an inertial
    // frame aligned with the equator; see sky.hpp for getting from there to
    // "where do I look"). False if the orbit has decayed by then.
    bool position(double unix_time, Vec3 &r_km) const;

    // True if the 68 characters and trailing check digit of a TLE line agree.
    static bool checksum_ok(const char *line);

private:
    bool   valid_ = false;
    int    catalog_ = 0;
    double epoch_unix_ = 0.0;

    // Mean elements at epoch, radians and radians per minute.
    double bstar_ = 0.0, inclo_ = 0.0, nodeo_ = 0.0, ecco_ = 0.0, argpo_ = 0.0, mo_ = 0.0;
    double no_ = 0.0;  // mean motion with the Kozai correction undone

    // Everything sgp4init derives once so that position() does not have to.
    bool   isimp_ = false;
    double aycof_ = 0.0, con41_ = 0.0, cc1_ = 0.0, cc4_ = 0.0, cc5_ = 0.0;
    double d2_ = 0.0, d3_ = 0.0, d4_ = 0.0, delmo_ = 0.0, eta_ = 0.0;
    double argpdot_ = 0.0, omgcof_ = 0.0, sinmao_ = 0.0;
    double t2cof_ = 0.0, t3cof_ = 0.0, t4cof_ = 0.0, t5cof_ = 0.0;
    double x1mth2_ = 0.0, x7thm1_ = 0.0, mdot_ = 0.0, nodedot_ = 0.0;
    double xlcof_ = 0.0, xmcof_ = 0.0, nodecf_ = 0.0;
};

}  // namespace astro
