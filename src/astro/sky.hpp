// From "where is the satellite" to "where do I look, and will I see it".
//
// Sgp4 gives a position in an inertial frame that does not turn with the
// Earth. Three more things are needed before that is any use to somebody
// standing in a garden:
//
//   The Earth's rotation angle (sidereal time), to get from that frame to one
//   fixed to the ground.
//
//   The observer's own position and their local east/north/up directions, to
//   turn a ground-fixed position into a compass bearing and a height above the
//   horizon.
//
//   The Sun. The ISS has no lights worth the name — it is visible only because
//   it is still in sunshine while the ground beneath it is already dark. So a
//   pass is worth going outside for only when the station is lit *and* the sky
//   is dark, which happens for an hour or two after dusk and before dawn.
//
// The Sun's position uses the low-precision series from the Astronomical
// Almanac, good to about a hundredth of a degree. That moves a shadow entry by
// well under a second, which is far below what the orbit data itself can do.

#pragma once

#include "astro/sgp4.hpp"

namespace astro {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kRadToDeg = 180.0 / kPi;

// Greenwich mean sidereal time, radians in [0, 2pi). IAU 1982.
double gmst_rad(double unix_time);

// Unit vector from the Earth's centre to the Sun, in the same inertial frame
// Sgp4 answers in. It moves a degree a day, so one value serves a whole pass.
Vec3 sun_direction(double unix_time);

// Rotates an inertial vector into the Earth-fixed frame for a sidereal angle.
Vec3 to_earth_fixed(const Vec3 &inertial, double gmst);

// True if a satellite at this inertial position is in sunshine rather than
// in the Earth's shadow. A cylindrical shadow; the real one is a cone whose
// edge is a few seconds of travel wide.
bool is_sunlit(const Vec3 &sat_km, const Vec3 &sun_dir);

struct Look {
    double az_deg = 0.0;    // compass bearing: 0 north, 90 east
    double el_deg = 0.0;    // above the horizon; negative is below it
    double range_km = 0.0;
};

struct GroundPoint {
    double lat_deg = 0.0;
    double lon_deg = 0.0;   // east positive, in (-180, 180]
    double alt_km = 0.0;
};

class Observer {
public:
    Observer() { set(0.0, 0.0, 0.0); }
    Observer(double lat_deg, double lon_deg, double alt_m) { set(lat_deg, lon_deg, alt_m); }

    // Latitude north-positive, longitude east-positive, height above the
    // ellipsoid in metres. Town-centre precision is plenty: ten kilometres of
    // error moves a pass by about a second.
    void set(double lat_deg, double lon_deg, double alt_m);

    double lat_deg() const { return lat_deg_; }
    double lon_deg() const { return lon_deg_; }

    // Where a satellite at this inertial position appears from here.
    Look look_at(const Vec3 &sat_km, double gmst) const;

    // Height of the Sun above this observer's horizon, degrees. Negative six
    // is the end of civil twilight, the conventional "dark enough" line.
    double sun_elevation_deg(const Vec3 &sun_dir, double gmst) const;

    // Brightness of the station as seen from here, in astronomical magnitudes
    // — smaller is brighter, and negative is brighter than any star. Sirius is
    // -1.5 and Venus at its best -4.6; a good ISS pass lands between them.
    // Only meaningful while the station is sunlit.
    double magnitude(const Vec3 &sat_km, const Vec3 &sun_dir, double gmst) const;

private:
    double lat_deg_ = 0.0, lon_deg_ = 0.0;
    Vec3   pos_;                  // Earth-fixed, km
    Vec3   east_, north_, up_;    // local unit vectors, Earth-fixed
};

// The point on the ground directly beneath an inertial position.
GroundPoint ground_point(const Vec3 &sat_km, double gmst);

// "N", "NO", "O", "SO", "S", "SW", "W", "NW" for a bearing — German compass
// points, because that is what the display speaks.
const char *compass_point(double az_deg);

}  // namespace astro
