#include "astro/passes.hpp"

#include <cmath>

namespace astro {
namespace {

// Sampling interval while crossing a pass. The window's edges and the peak are
// refined afterwards, so this only has to be fine enough not to step over a
// window altogether, and none worth listing is shorter than half a minute.
constexpr uint32_t kScanStepS = 15;

// Once the window has closed there is nothing left to learn from the pass, so
// the rest of it is walked off quickly.
constexpr uint32_t kTailStepS = 60;

// A window shorter than this is over before anyone has found it in the sky.
constexpr uint32_t kMinWindowS = 30;

constexpr uint32_t kSunRefreshS = 600;

// Daylight is skipped without touching the orbit at all. The margin covers
// the Sun sinking during a pass that begins in twilight: it drops at most a
// quarter of a degree a minute, and a pass is over in eleven.
constexpr double   kDaylightMarginDeg = 3.0;
constexpr uint32_t kDaylightSkipS = 300;
constexpr int      kMaxDaylightSkipsPerStep = 12;

// How far to jump while the station is below the horizon. It crosses the sky
// at about four degrees of arc a minute as seen from the Earth's centre, which
// puts a floor under how soon it can be back: from thirty degrees down it
// needs over eleven minutes to reach the horizon, from ten down over three.
// So these steps cannot jump a pass.
uint32_t coarse_step(double el_deg) {
    if (el_deg < -30.0) return 360;
    if (el_deg < -10.0) return 120;
    return 30;
}

// Where the top of a parabola through three evenly spaced samples lies,
// relative to the middle one. Elevation near the top of a pass is symmetric
// enough that this lands within a couple of seconds from a 15 s spacing.
double parabola_peak(double before, double mid, double after, double spacing) {
    const double curve = before - 2.0 * mid + after;
    if (curve >= 0.0) return 0.0;  // not a maximum; stay where we are
    double x = 0.5 * spacing * (before - after) / curve;
    if (x > spacing) x = spacing;
    if (x < -spacing) x = -spacing;
    return x;
}

}  // namespace

void PassFinder::begin(const Sgp4 *sat, const Observer *obs, uint32_t from_unix, uint32_t span_s) {
    sat_ = sat;
    obs_ = obs;
    from_ = from_unix;
    until_ = from_unix + span_s;
    cursor_ = from_unix;
    evals_ = 0;
    count_ = 0;
    sun_valid_ = false;
    phase_ = (sat != nullptr && obs != nullptr && sat->valid()) ? Phase::kCoarse : Phase::kDone;
}

float PassFinder::progress() const {
    if (phase_ == Phase::kDone) return 1.0f;
    if (phase_ == Phase::kIdle || until_ <= from_) return 0.0f;
    const uint32_t c = cursor_ < from_ ? from_ : (cursor_ > until_ ? until_ : cursor_);
    return static_cast<float>(c - from_) / static_cast<float>(until_ - from_);
}

uint8_t PassFinder::rate(float magnitude, uint32_t duration_s) {
    // Brightness does most of the work: it already folds in how high the pass
    // goes (closer is brighter) and how the Sun is catching the station.
    uint8_t stars = magnitude <= -3.2f ? 5
                  : magnitude <= -2.5f ? 4
                  : magnitude <= -1.7f ? 3
                  : magnitude <= -0.8f ? 2
                                       : 1;
    // A brilliant pass that lasts a minute is still a short show.
    if (duration_s < 90 && stars > 1) stars--;
    return stars;
}

bool PassFinder::evaluate(uint32_t t, Sample &out) {
    const uint32_t age = t > sun_time_ ? t - sun_time_ : sun_time_ - t;
    if (!sun_valid_ || age > kSunRefreshS) {
        sun_dir_ = sun_direction(static_cast<double>(t));
        sun_time_ = t;
        sun_valid_ = true;
    }

    out.t = t;
    out.visible = false;
    out.look = Look{};
    out.look.el_deg = -90.0;

    evals_++;
    Vec3 r;
    if (!sat_->position(static_cast<double>(t), r)) return false;

    const double gmst = gmst_rad(static_cast<double>(t));
    out.look = obs_->look_at(r, gmst);
    out.visible = out.look.el_deg >= kMinElevationDeg && is_sunlit(r, sun_dir_) &&
                  obs_->sun_elevation_deg(sun_dir_, gmst) <= kMaxSunElevationDeg;
    return true;
}

// Bisects between a second where the station was not visible and one where it
// was, in either order, down to the second. Returns the visible side.
uint32_t PassFinder::refine_edge(uint32_t t_off, uint32_t t_on) {
    while ((t_on > t_off ? t_on - t_off : t_off - t_on) > 1) {
        const uint32_t mid = t_off / 2 + t_on / 2 + (t_off & t_on & 1u);
        Sample         s;
        evaluate(mid, s);
        if (s.visible) {
            t_on = mid;
        } else {
            t_off = mid;
        }
    }
    return t_on;
}

void PassFinder::start_scan(uint32_t t) {
    phase_ = Phase::kScan;
    cursor_ = t;
    have_prev_ = false;
    in_window_ = false;
    window_closed_ = false;
    win_start_ = win_end_ = 0;
    best_ = Sample{};
    best_.look.el_deg = -90.0;
    have_before_ = have_after_ = false;
    best_is_prev_ = false;
}

void PassFinder::finish_pass() {
    if (in_window_) {
        // Cannot normally happen — the window needs ten degrees and the pass
        // only ends below zero — but a failed evaluation could leave it open.
        win_end_ = prev_.t;
        in_window_ = false;
        window_closed_ = true;
    }
    if (!window_closed_ || win_end_ < win_start_ + kMinWindowS) return;
    if (count_ >= kMaxPasses) return;

    // The top of the whole pass, interpolated from the highest sample and its
    // two neighbours, then once more from three samples close around that.
    uint32_t culmination = best_.t;
    if (have_before_ && have_after_ && best_.t - before_best_.t == after_best_.t - best_.t) {
        const double spacing = static_cast<double>(best_.t - before_best_.t);
        double       t_peak = static_cast<double>(best_.t) +
                        parabola_peak(before_best_.look.el_deg, best_.look.el_deg,
                                      after_best_.look.el_deg, spacing);

        constexpr uint32_t kFine = 4;
        const uint32_t     mid_t = static_cast<uint32_t>(t_peak + 0.5);
        Sample             a, b, c;
        if (evaluate(mid_t - kFine, a) && evaluate(mid_t, b) && evaluate(mid_t + kFine, c)) {
            t_peak = static_cast<double>(mid_t) +
                     parabola_peak(a.look.el_deg, b.look.el_deg, c.look.el_deg, kFine);
        }
        culmination = static_cast<uint32_t>(t_peak + 0.5);
    }

    // The highest point *that can be seen* is the culmination only if the
    // window is open then. If the station fades into shadow on the way up, the
    // best view is the last one before it goes.
    uint32_t peak_t = culmination;
    if (peak_t < win_start_) peak_t = win_start_;
    if (peak_t > win_end_) peak_t = win_end_;

    Pass   p;
    Sample s;
    p.start = win_start_;
    p.end = win_end_;
    p.peak = peak_t;

    evaluate(p.start, s);
    p.start_az = static_cast<float>(s.look.az_deg);
    p.start_el = static_cast<float>(s.look.el_deg);

    evaluate(p.end, s);
    p.end_az = static_cast<float>(s.look.az_deg);
    p.end_el = static_cast<float>(s.look.el_deg);

    evaluate(p.peak, s);
    p.peak_az = static_cast<float>(s.look.az_deg);
    p.peak_el = static_cast<float>(s.look.el_deg);

    Vec3 r;
    if (sat_->position(static_cast<double>(p.peak), r)) {
        p.magnitude = static_cast<float>(
            obs_->magnitude(r, sun_dir_, gmst_rad(static_cast<double>(p.peak))));
    }
    p.stars = rate(p.magnitude, p.duration_s());

    passes_[count_++] = p;
}

bool PassFinder::step() {
    if (phase_ == Phase::kIdle || phase_ == Phase::kDone) return false;

    if (phase_ == Phase::kCoarse) {
        // Walk through daylight first. It costs no orbit evaluation, so a
        // whole hour of it goes by in one call.
        for (int skips = 0;; skips++) {
            if (cursor_ >= until_) {
                phase_ = Phase::kDone;
                return false;
            }
            const double t = static_cast<double>(cursor_);
            const double sun_el = obs_->sun_elevation_deg(sun_direction(t), gmst_rad(t));
            if (sun_el <= kMaxSunElevationDeg + kDaylightMarginDeg) break;  // dark enough to look
            cursor_ += kDaylightSkipS;
            if (skips + 1 >= kMaxDaylightSkipsPerStep) return true;
        }

        Sample s;
        if (!evaluate(cursor_, s)) {
            // The orbit no longer propagates: the elements have run out of
            // road and nothing later can be trusted either.
            phase_ = Phase::kDone;
            return false;
        }
        if (s.look.el_deg < 0.0) {
            cursor_ += coarse_step(s.look.el_deg);
            return true;
        }
        start_scan(cursor_);
        // Fall through to take this same instant as the first scan sample.
    }

    // --- scanning a pass ----------------------------------------------------
    Sample     s;
    const bool ok = evaluate(cursor_, s);

    if (!window_closed_) {
        if (s.visible && !in_window_) {
            // If the very first sample is already visible the search began
            // mid-pass, and "now" is as early as the window can be said to open.
            win_start_ = have_prev_ ? refine_edge(prev_.t, s.t) : s.t;
            in_window_ = true;
        } else if (!s.visible && in_window_) {
            win_end_ = refine_edge(s.t, prev_.t);
            in_window_ = false;
            window_closed_ = true;
        }
    }

    // Track the highest sample together with the one either side of it.
    if (s.look.el_deg > best_.look.el_deg) {
        before_best_ = prev_;
        have_before_ = have_prev_;
        best_ = s;
        have_after_ = false;
        best_is_prev_ = true;
    } else if (best_is_prev_) {
        after_best_ = s;
        have_after_ = true;
        best_is_prev_ = false;
    }

    prev_ = s;
    have_prev_ = true;

    if (!ok || s.look.el_deg < 0.0) {
        finish_pass();
        cursor_ = s.t + kTailStepS;
        phase_ = (count_ >= kMaxPasses || !ok) ? Phase::kDone : Phase::kCoarse;
        return phase_ != Phase::kDone;
    }

    cursor_ = s.t + (window_closed_ ? kTailStepS : kScanStepS);
    return true;
}

}  // namespace astro
