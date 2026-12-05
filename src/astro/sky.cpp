#include "astro/sky.hpp"

#include <cmath>

namespace astro {
namespace {

constexpr double kTwoPi = 2.0 * kPi;

// WGS-84 this time: this is the shape of the ground the observer stands on,
// not the gravity model the orbit was fitted with.
constexpr double kEarthA = 6378.137;                  // equatorial radius, km
constexpr double kEarthF = 1.0 / 298.257223563;       // flattening
constexpr double kEarthE2 = kEarthF * (2.0 - kEarthF);

// 2000-01-01 12:00 UT, the epoch all the series below count from.
constexpr double kJ2000Unix = 946728000.0;

// What the ISS looks like at 1000 km when half lit, by convention.
constexpr double kIssStandardMagnitude = -1.8;

double dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double norm(const Vec3 &a) { return sqrt(dot(a, a)); }

double wrap_two_pi(double a) {
    a = fmod(a, kTwoPi);
    return a < 0.0 ? a + kTwoPi : a;
}

}  // namespace

double gmst_rad(double unix_time) {
    const double d = (unix_time - kJ2000Unix) / 86400.0;  // days since J2000
    const double t = d / 36525.0;                         // centuries
    const double deg = 280.46061837 + 360.98564736629 * d + 0.000387933 * t * t -
                       t * t * t / 38710000.0;
    return wrap_two_pi(deg * kDegToRad);
}

Vec3 sun_direction(double unix_time) {
    const double n = (unix_time - kJ2000Unix) / 86400.0;
    const double mean_long = (280.460 + 0.9856474 * n) * kDegToRad;
    const double mean_anom = (357.528 + 0.9856003 * n) * kDegToRad;
    const double ecl_long = mean_long + (1.915 * sin(mean_anom) + 0.020 * sin(2.0 * mean_anom)) * kDegToRad;
    const double obliquity = (23.439 - 0.0000004 * n) * kDegToRad;

    Vec3 s;
    s.x = cos(ecl_long);
    s.y = cos(obliquity) * sin(ecl_long);
    s.z = sin(obliquity) * sin(ecl_long);
    return s;  // already unit length: the ecliptic latitude of the Sun is zero
}

Vec3 to_earth_fixed(const Vec3 &v, double gmst) {
    const double c = cos(gmst), s = sin(gmst);
    Vec3         out;
    out.x = c * v.x + s * v.y;
    out.y = -s * v.x + c * v.y;
    out.z = v.z;
    return out;
}

bool is_sunlit(const Vec3 &sat_km, const Vec3 &sun_dir) {
    // How far the satellite is along the Sun line. On the day side of the
    // planet it cannot be in shadow whatever its height.
    const double along = dot(sat_km, sun_dir);
    if (along >= 0.0) return true;

    // On the night side: in shadow if it is closer to the Earth-Sun axis than
    // the Earth is wide.
    const double r2 = dot(sat_km, sat_km);
    const double off_axis2 = r2 - along * along;
    return off_axis2 > kEarthA * kEarthA;
}

void Observer::set(double lat_deg, double lon_deg, double alt_m) {
    lat_deg_ = lat_deg;
    lon_deg_ = lon_deg;

    const double lat = lat_deg * kDegToRad;
    const double lon = lon_deg * kDegToRad;
    const double h = alt_m / 1000.0;
    const double sl = sin(lat), cl = cos(lat);
    const double so = sin(lon), co = cos(lon);

    // Radius of curvature in the prime vertical — the ellipsoid is flatter at
    // the poles, so "straight down" does not point at the Earth's centre.
    const double nrad = kEarthA / sqrt(1.0 - kEarthE2 * sl * sl);
    pos_.x = (nrad + h) * cl * co;
    pos_.y = (nrad + h) * cl * so;
    pos_.z = (nrad * (1.0 - kEarthE2) + h) * sl;

    east_ = {-so, co, 0.0};
    north_ = {-sl * co, -sl * so, cl};
    up_ = {cl * co, cl * so, sl};
}

Look Observer::look_at(const Vec3 &sat_km, double gmst) const {
    const Vec3 sat = to_earth_fixed(sat_km, gmst);
    const Vec3 rho{sat.x - pos_.x, sat.y - pos_.y, sat.z - pos_.z};

    Look look;
    look.range_km = norm(rho);
    if (look.range_km <= 0.0) return look;

    const double e = dot(rho, east_);
    const double n = dot(rho, north_);
    const double u = dot(rho, up_);

    look.el_deg = asin(u / look.range_km) * kRadToDeg;
    double az = atan2(e, n) * kRadToDeg;
    if (az < 0.0) az += 360.0;
    look.az_deg = az;
    return look;
}

double Observer::sun_elevation_deg(const Vec3 &sun_dir, double gmst) const {
    // The Sun is far enough away that its direction from the observer is its
    // direction from the centre of the Earth, to nine seconds of arc.
    const Vec3   s = to_earth_fixed(sun_dir, gmst);
    double       sin_el = dot(s, up_);
    if (sin_el > 1.0) sin_el = 1.0;
    if (sin_el < -1.0) sin_el = -1.0;
    return asin(sin_el) * kRadToDeg;
}

double Observer::magnitude(const Vec3 &sat_km, const Vec3 &sun_dir, double gmst) const {
    const Vec3 sat = to_earth_fixed(sat_km, gmst);
    const Vec3 sun = to_earth_fixed(sun_dir, gmst);
    const Vec3 to_obs{pos_.x - sat.x, pos_.y - sat.y, pos_.z - sat.z};
    const double range = norm(to_obs);
    if (range <= 0.0) return 99.0;

    // The phase angle: at the station, the angle between the Sun and us. Zero
    // is the Sun behind our shoulder with the station fully lit; 180 degrees
    // is the station between us and the Sun, showing its dark side.
    double cos_phase = dot(sun, to_obs) / range;
    if (cos_phase > 1.0) cos_phase = 1.0;
    if (cos_phase < -1.0) cos_phase = -1.0;
    const double phase = acos(cos_phase);

    // Brightness of a matt sphere against phase, scaled to be 1 at half-lit.
    const double lit = sin(phase) + (kPi - phase) * cos_phase;
    if (lit <= 1.0e-6) return 99.0;

    return kIssStandardMagnitude + 5.0 * log10(range / 1000.0) - 2.5 * log10(lit);
}

GroundPoint ground_point(const Vec3 &sat_km, double gmst) {
    const Vec3   p = to_earth_fixed(sat_km, gmst);
    const double rxy = sqrt(p.x * p.x + p.y * p.y);

    GroundPoint g;
    g.lon_deg = atan2(p.y, p.x) * kRadToDeg;

    // Geodetic latitude by fixed-point iteration; three rounds is past
    // anything a two-line display can show.
    double lat = atan2(p.z, rxy * (1.0 - kEarthE2));
    double nrad = kEarthA;
    for (int i = 0; i < 3; i++) {
        const double sl = sin(lat);
        nrad = kEarthA / sqrt(1.0 - kEarthE2 * sl * sl);
        lat = atan2(p.z + kEarthE2 * nrad * sl, rxy);
    }
    g.lat_deg = lat * kRadToDeg;
    const double cl = cos(lat);
    g.alt_km = fabs(cl) > 1.0e-6 ? rxy / cl - nrad : fabs(p.z) - nrad * (1.0 - kEarthE2);
    return g;
}

const char *compass_point(double az_deg) {
    static const char *const kPoints[8] = {"N", "NO", "O", "SO", "S", "SW", "W", "NW"};
    az_deg = fmod(az_deg, 360.0);
    if (az_deg < 0.0) az_deg += 360.0;
    return kPoints[static_cast<int>((az_deg + 22.5) / 45.0) % 8];
}

}  // namespace astro
