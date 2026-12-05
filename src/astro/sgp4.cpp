#include "astro/sgp4.hpp"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace astro {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;
constexpr double kDegToRad = kPi / 180.0;

// WGS-72, not WGS-84. The element sets are fitted with these constants, so
// using the newer, "better" ones makes the answer worse.
constexpr double kMu = 398600.8;           // km^3/s^2
constexpr double kEarthRadiusKm = 6378.135;
constexpr double kJ2 = 0.001082616;
constexpr double kJ3 = -0.00000253881;
constexpr double kJ4 = -0.00000165597;
constexpr double kJ3oJ2 = kJ3 / kJ2;
constexpr double kX2o3 = 2.0 / 3.0;

// sqrt(mu) in earth radii^1.5 per minute — the units SGP4 thinks in.
const double kXke = 60.0 / sqrt(kEarthRadiusKm * kEarthRadiusKm * kEarthRadiusKm / kMu);

// Reads the fixed-width field [first, last], 1-based and inclusive as the TLE
// format documents them, as a number. Blanks inside a field are legal.
double field(const char *line, int first, int last) {
    char buf[24];
    int  n = 0;
    for (int i = first - 1; i < last && n < 23; i++) {
        if (line[i] != ' ') buf[n++] = line[i];
    }
    buf[n] = '\0';
    return strtod(buf, nullptr);
}

// The drag term is written without its decimal point or its 'e':
// " 18276-3" means 0.18276e-3.
double implied_exponent(const char *line, int first, int last) {
    char mant[12];
    int  n = 0;
    int  i = first - 1;
    if (line[i] == '-' || line[i] == '+' || line[i] == ' ') {
        if (line[i] == '-') mant[n++] = '-';
        i++;
    }
    mant[n++] = '0';
    mant[n++] = '.';
    // Mantissa digits run up to the sign of the exponent.
    for (; i < last - 2 && n < 10; i++) {
        if (line[i] != ' ') mant[n++] = line[i];
    }
    mant[n] = '\0';
    const double m = strtod(mant, nullptr);
    const int    exp_sign = line[last - 2] == '-' ? -1 : 1;
    const int    exp = line[last - 1] - '0';
    return m * pow(10.0, exp_sign * exp);
}

// Days from 1970-01-01 to the given civil date. Howard Hinnant's algorithm.
int64_t days_from_civil(int y, int m, int d) {
    y -= m <= 2;
    const int64_t  era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153u * static_cast<unsigned>(m + (m > 2 ? -3 : 9)) + 2u) / 5u +
                         static_cast<unsigned>(d) - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

}  // namespace

bool Sgp4::checksum_ok(const char *line) {
    if (line == nullptr || strlen(line) < 69) return false;
    int sum = 0;
    for (int i = 0; i < 68; i++) {
        const char c = line[i];
        if (c >= '0' && c <= '9') sum += c - '0';
        if (c == '-') sum += 1;
    }
    return line[68] >= '0' && line[68] <= '9' && (sum % 10) == (line[68] - '0');
}

bool Sgp4::init(const char *line1, const char *line2) {
    valid_ = false;
    if (!checksum_ok(line1) || !checksum_ok(line2)) return false;
    if (line1[0] != '1' || line2[0] != '2') return false;
    if (strncmp(line1 + 2, line2 + 2, 5) != 0) return false;  // two different satellites

    catalog_ = static_cast<int>(field(line1, 3, 7));

    // Epoch: a two-digit year (57-99 are the 1900s, as the format defines) and
    // a day of the year with a fraction, where 1.0 is midnight on 1 January.
    int          year = static_cast<int>(field(line1, 19, 20));
    const double day = field(line1, 21, 32);
    year += year < 57 ? 2000 : 1900;
    epoch_unix_ = static_cast<double>(days_from_civil(year, 1, 1)) * 86400.0 + (day - 1.0) * 86400.0;

    bstar_ = implied_exponent(line1, 54, 61);

    inclo_ = field(line2, 9, 16) * kDegToRad;
    nodeo_ = field(line2, 18, 25) * kDegToRad;
    {
        // Eccentricity has its decimal point implied too: "0007413".
        char buf[12] = "0.";
        memcpy(buf + 2, line2 + 26, 7);
        buf[9] = '\0';
        ecco_ = strtod(buf, nullptr);
    }
    argpo_ = field(line2, 35, 42) * kDegToRad;
    mo_ = field(line2, 44, 51) * kDegToRad;
    const double no_kozai = field(line2, 53, 63) * kTwoPi / 1440.0;  // rev/day -> rad/min

    if (no_kozai <= 0.0 || ecco_ < 0.0 || ecco_ >= 1.0) return false;
    // Slower than 225 minutes a lap needs the deep-space model, which is not here.
    if (kTwoPi / no_kozai >= 225.0) return false;

    // --- initl: recover the original mean motion and semi-major axis --------
    const double eccsq = ecco_ * ecco_;
    const double omeosq = 1.0 - eccsq;
    const double rteosq = sqrt(omeosq);
    const double cosio = cos(inclo_);
    const double cosio2 = cosio * cosio;

    const double ak = pow(kXke / no_kozai, kX2o3);
    const double d1 = 0.75 * kJ2 * (3.0 * cosio2 - 1.0) / (rteosq * omeosq);
    double       del = d1 / (ak * ak);
    const double adel = ak * (1.0 - del * del - del * (1.0 / 3.0 + 134.0 * del * del / 81.0));
    del = d1 / (adel * adel);
    no_ = no_kozai / (1.0 + del);

    const double ao = pow(kXke / no_, kX2o3);
    const double sinio = sin(inclo_);
    const double po = ao * omeosq;
    const double con42 = 1.0 - 5.0 * cosio2;
    con41_ = -con42 - cosio2 - cosio2;
    const double posq = po * po;
    const double rp = ao * (1.0 - ecco_);

    // --- sgp4init, near-earth branch ----------------------------------------
    const double ss = 78.0 / kEarthRadiusKm + 1.0;
    const double qzms2ttemp = (120.0 - 78.0) / kEarthRadiusKm;
    const double qzms2t = qzms2ttemp * qzms2ttemp * qzms2ttemp * qzms2ttemp;

    // Below 220 km perigee the model drops its higher-order drag terms.
    isimp_ = rp < (220.0 / kEarthRadiusKm + 1.0);

    double       sfour = ss;
    double       qzms24 = qzms2t;
    const double perige = (rp - 1.0) * kEarthRadiusKm;
    if (perige < 156.0) {
        sfour = perige - 78.0;
        if (perige < 98.0) sfour = 20.0;
        const double q = (120.0 - sfour) / kEarthRadiusKm;
        qzms24 = q * q * q * q;
        sfour = sfour / kEarthRadiusKm + 1.0;
    }

    const double pinvsq = 1.0 / posq;
    const double tsi = 1.0 / (ao - sfour);
    eta_ = ao * ecco_ * tsi;
    const double etasq = eta_ * eta_;
    const double eeta = ecco_ * eta_;
    const double psisq = fabs(1.0 - etasq);
    const double coef = qzms24 * pow(tsi, 4.0);
    const double coef1 = coef / pow(psisq, 3.5);
    const double cc2 =
        coef1 * no_ *
        (ao * (1.0 + 1.5 * etasq + eeta * (4.0 + etasq)) +
         0.375 * kJ2 * tsi / psisq * con41_ * (8.0 + 3.0 * etasq * (8.0 + etasq)));
    cc1_ = bstar_ * cc2;
    double cc3 = 0.0;
    if (ecco_ > 1.0e-4) cc3 = -2.0 * coef * tsi * kJ3oJ2 * no_ * sinio / ecco_;
    x1mth2_ = 1.0 - cosio2;
    cc4_ = 2.0 * no_ * coef1 * ao * omeosq *
           (eta_ * (2.0 + 0.5 * etasq) + ecco_ * (0.5 + 2.0 * etasq) -
            kJ2 * tsi / (ao * psisq) *
                (-3.0 * con41_ * (1.0 - 2.0 * eeta + etasq * (1.5 - 0.5 * eeta)) +
                 0.75 * x1mth2_ * (2.0 * etasq - eeta * (1.0 + etasq)) * cos(2.0 * argpo_)));
    cc5_ = 2.0 * coef1 * ao * omeosq * (1.0 + 2.75 * (etasq + eeta) + eeta * etasq);

    const double cosio4 = cosio2 * cosio2;
    const double temp1 = 1.5 * kJ2 * pinvsq * no_;
    const double temp2 = 0.5 * temp1 * kJ2 * pinvsq;
    const double temp3 = -0.46875 * kJ4 * pinvsq * pinvsq * no_;
    mdot_ = no_ + 0.5 * temp1 * rteosq * con41_ +
            0.0625 * temp2 * rteosq * (13.0 - 78.0 * cosio2 + 137.0 * cosio4);
    argpdot_ = -0.5 * temp1 * con42 + 0.0625 * temp2 * (7.0 - 114.0 * cosio2 + 395.0 * cosio4) +
               temp3 * (3.0 - 36.0 * cosio2 + 49.0 * cosio4);
    const double xhdot1 = -temp1 * cosio;
    nodedot_ = xhdot1 + (0.5 * temp2 * (4.0 - 19.0 * cosio2) + 2.0 * temp3 * (3.0 - 7.0 * cosio2)) * cosio;
    omgcof_ = bstar_ * cc3 * cos(argpo_);
    xmcof_ = 0.0;
    if (ecco_ > 1.0e-4) xmcof_ = -kX2o3 * coef * bstar_ / eeta;
    nodecf_ = 3.5 * omeosq * xhdot1 * cc1_;
    t2cof_ = 1.5 * cc1_;

    // Guard the division for an orbit inclined at exactly 180 degrees.
    if (fabs(cosio + 1.0) > 1.5e-12) {
        xlcof_ = -0.25 * kJ3oJ2 * sinio * (3.0 + 5.0 * cosio) / (1.0 + cosio);
    } else {
        xlcof_ = -0.25 * kJ3oJ2 * sinio * (3.0 + 5.0 * cosio) / 1.5e-12;
    }
    aycof_ = -0.5 * kJ3oJ2 * sinio;

    const double delmotemp = 1.0 + eta_ * cos(mo_);
    delmo_ = delmotemp * delmotemp * delmotemp;
    sinmao_ = sin(mo_);
    x7thm1_ = 7.0 * cosio2 - 1.0;

    d2_ = d3_ = d4_ = t3cof_ = t4cof_ = t5cof_ = 0.0;
    if (!isimp_) {
        const double cc1sq = cc1_ * cc1_;
        d2_ = 4.0 * ao * tsi * cc1sq;
        const double temp = d2_ * tsi * cc1_ / 3.0;
        d3_ = (17.0 * ao + sfour) * temp;
        d4_ = 0.5 * temp * ao * tsi * (221.0 * ao + 31.0 * sfour) * cc1_;
        t3cof_ = d2_ + 2.0 * cc1sq;
        t4cof_ = 0.25 * (3.0 * d3_ + cc1_ * (12.0 * d2_ + 10.0 * cc1sq));
        t5cof_ = 0.2 * (3.0 * d4_ + 12.0 * cc1_ * d3_ + 6.0 * d2_ * d2_ +
                        15.0 * cc1sq * (2.0 * d2_ + cc1sq));
    }

    valid_ = true;

    // One propagation at the epoch catches elements that parse but make no
    // physical sense, so the caller never holds a "valid" object that cannot
    // produce a position.
    Vec3 probe;
    if (!position(epoch_unix_, probe)) valid_ = false;
    return valid_;
}

double Sgp4::period_minutes() const { return valid_ ? kTwoPi / no_ : 0.0; }

bool Sgp4::position(double unix_time, Vec3 &r_km) const {
    if (!valid_) return false;

    const double t = (unix_time - epoch_unix_) / 60.0;  // minutes since epoch

    // --- secular gravity and atmospheric drag --------------------------------
    const double xmdf = mo_ + mdot_ * t;
    const double argpdf = argpo_ + argpdot_ * t;
    const double nodedf = nodeo_ + nodedot_ * t;
    double       argpm = argpdf;
    double       mm = xmdf;
    const double t2 = t * t;
    double       nodem = nodedf + nodecf_ * t2;
    double       tempa = 1.0 - cc1_ * t;
    double       tempe = bstar_ * cc4_ * t;
    double       templ = t2cof_ * t2;

    if (!isimp_) {
        const double delomg = omgcof_ * t;
        const double delmtemp = 1.0 + eta_ * cos(xmdf);
        const double delm = xmcof_ * (delmtemp * delmtemp * delmtemp - delmo_);
        const double temp = delomg + delm;
        mm = xmdf + temp;
        argpm = argpdf - temp;
        const double t3 = t2 * t;
        const double t4 = t3 * t;
        tempa = tempa - d2_ * t2 - d3_ * t3 - d4_ * t4;
        tempe = tempe + bstar_ * cc5_ * (sin(mm) - sinmao_);
        templ = templ + t3cof_ * t3 + t4 * (t4cof_ + t * t5cof_);
    }

    double nm = no_;
    double em = ecco_;
    if (nm <= 0.0) return false;

    const double am = pow(kXke / nm, kX2o3) * tempa * tempa;
    nm = kXke / pow(am, 1.5);
    em = em - tempe;

    // Drag has circularised or collapsed the orbit: the elements no longer
    // describe anything in the sky.
    if (em >= 1.0 || em < -0.001) return false;
    if (em < 1.0e-6) em = 1.0e-6;

    mm = mm + no_ * templ;
    double xlm = mm + argpm + nodem;

    nodem = fmod(nodem, kTwoPi);
    argpm = fmod(argpm, kTwoPi);
    xlm = fmod(xlm, kTwoPi);
    mm = fmod(xlm - argpm - nodem, kTwoPi);

    const double sinip = sin(inclo_);
    const double cosip = cos(inclo_);

    // --- long-period periodics -------------------------------------------------
    const double axnl = em * cos(argpm);
    double       temp = 1.0 / (am * (1.0 - em * em));
    const double aynl = em * sin(argpm) + temp * aycof_;
    const double xl = mm + argpm + nodem + temp * xlcof_ * axnl;

    // --- Kepler's equation -----------------------------------------------------
    const double u = fmod(xl - nodem, kTwoPi);
    double       eo1 = u;
    double       tem5 = 9999.9;
    double       sineo1 = 0.0, coseo1 = 0.0;
    for (int ktr = 1; fabs(tem5) >= 1.0e-12 && ktr <= 10; ktr++) {
        sineo1 = sin(eo1);
        coseo1 = cos(eo1);
        tem5 = 1.0 - coseo1 * axnl - sineo1 * aynl;
        tem5 = (u - aynl * coseo1 + axnl * sineo1 - eo1) / tem5;
        if (fabs(tem5) >= 0.95) tem5 = tem5 > 0.0 ? 0.95 : -0.95;
        eo1 += tem5;
    }

    // --- short-period preliminary quantities ---------------------------------
    const double ecose = axnl * coseo1 + aynl * sineo1;
    const double esine = axnl * sineo1 - aynl * coseo1;
    const double el2 = axnl * axnl + aynl * aynl;
    const double pl = am * (1.0 - el2);
    if (pl < 0.0) return false;

    const double rl = am * (1.0 - ecose);
    const double betal = sqrt(1.0 - el2);
    temp = esine / (1.0 + betal);
    const double sinu = am / rl * (sineo1 - aynl - axnl * temp);
    const double cosu = am / rl * (coseo1 - axnl + aynl * temp);
    double       su = atan2(sinu, cosu);
    const double sin2u = (cosu + cosu) * sinu;
    const double cos2u = 1.0 - 2.0 * sinu * sinu;
    temp = 1.0 / pl;
    const double temp1 = 0.5 * kJ2 * temp;
    const double temp2 = temp1 * temp;

    // --- short-period periodics ------------------------------------------------
    const double mrt = rl * (1.0 - 1.5 * temp2 * betal * con41_) + 0.5 * temp1 * x1mth2_ * cos2u;
    su = su - 0.25 * temp2 * x7thm1_ * sin2u;
    const double xnode = nodem + 1.5 * temp2 * cosip * sin2u;
    const double xinc = inclo_ + 1.5 * temp2 * cosip * sinip * cos2u;

    // Below the surface: it has come down.
    if (mrt < 1.0) return false;

    // --- orientation vectors ---------------------------------------------------
    const double sinsu = sin(su), cossu = cos(su);
    const double snod = sin(xnode), cnod = cos(xnode);
    const double sini = sin(xinc), cosi = cos(xinc);
    const double xmx = -snod * cosi;
    const double xmy = cnod * cosi;

    const double scale = mrt * kEarthRadiusKm;
    r_km.x = scale * (xmx * sinsu + cnod * cossu);
    r_km.y = scale * (xmy * sinsu + snod * cossu);
    r_km.z = scale * (sini * sinsu);
    return true;
}

}  // namespace astro
