// Finds the passes worth going outside for.
//
// A pass makes the list only if, for some stretch of it, three things are true
// at once: the station is at least ten degrees up (below that it is lost in
// haze and rooftops), it is in sunlight, and the Sun is at least six degrees
// below the observer's horizon. The stretch where all three hold is the
// "window", and its opening is the moment the countdown runs to.
//
// Windows do not always open at the horizon. On an evening pass the station
// often fades out halfway across the sky as it runs into the Earth's shadow;
// on a morning one it appears out of nothing, already high. Both ends of the
// window are therefore found properly rather than assumed to be where the
// station crosses ten degrees.
//
// The search is a state machine, advanced a little at a time from the main
// loop. Two weeks of sky is several thousand orbit evaluations, and on an
// RP2040 — no floating-point hardware, every double done in software — each
// one costs a couple of milliseconds. Done in one go that is a box frozen for
// a quarter of a minute; done a step per loop nobody notices it happening.

#pragma once

#include <cstdint>

#include "astro/sgp4.hpp"
#include "astro/sky.hpp"

namespace astro {

struct Pass {
    uint32_t start = 0;  // Unix seconds: the window opens
    uint32_t peak = 0;   // highest point inside the window
    uint32_t end = 0;    // the window closes

    float start_az = 0.0f, start_el = 0.0f;  // degrees
    float peak_az = 0.0f, peak_el = 0.0f;
    float end_az = 0.0f, end_el = 0.0f;

    float   magnitude = 0.0f;  // at the peak; smaller is brighter
    uint8_t stars = 0;         // 1 (just about) to 5 (unmissable)

    uint32_t duration_s() const { return end - start; }
};

class PassFinder {
public:
    static constexpr int kMaxPasses = 16;

    // Below this the station is in the murk; above the second number the sky
    // is still too bright to pick it out.
    static constexpr double kMinElevationDeg = 10.0;
    static constexpr double kMaxSunElevationDeg = -6.0;

    // Starts a search of [from, from + span_s]. Both objects must stay alive
    // and unchanged until the search finishes or is restarted.
    void begin(const Sgp4 *sat, const Observer *obs, uint32_t from_unix, uint32_t span_s);

    // Does a bounded slice of work — normally one orbit evaluation, a handful
    // when it is pinning down an edge. Returns true while there is more to do.
    bool step();

    void cancel() { phase_ = Phase::kIdle; }

    bool  busy() const { return phase_ != Phase::kIdle && phase_ != Phase::kDone; }
    bool  done() const { return phase_ == Phase::kDone; }
    float progress() const;  // 0 to 1 through the span

    // What has been found so far, soonest first. Grows while busy.
    int         count() const { return count_; }
    const Pass &pass(int i) const { return passes_[i]; }

    // How many orbit evaluations the search has cost, for the serial log.
    uint32_t evaluations() const { return evals_; }

    // The rating on its own, so the demo pass can be given one too.
    static uint8_t rate(float magnitude, uint32_t duration_s);

private:
    enum class Phase { kIdle, kCoarse, kScan, kDone };

    struct Sample {
        uint32_t t = 0;
        Look     look;
        bool     visible = false;
    };

    bool     evaluate(uint32_t t, Sample &out);
    uint32_t refine_edge(uint32_t t_off, uint32_t t_on);
    void     start_scan(uint32_t t);
    void     finish_pass();

    const Sgp4     *sat_ = nullptr;
    const Observer *obs_ = nullptr;

    Phase    phase_ = Phase::kIdle;
    uint32_t from_ = 0, until_ = 0, cursor_ = 0;
    uint32_t evals_ = 0;

    // The Sun barely moves over a pass, so its direction is refreshed only
    // when the search has travelled a while since it was last worked out.
    Vec3     sun_dir_;
    uint32_t sun_time_ = 0;
    bool     sun_valid_ = false;

    // State of the pass being scanned.
    bool     have_prev_ = false;
    Sample   prev_;
    bool     in_window_ = false;
    bool     window_closed_ = false;
    uint32_t win_start_ = 0, win_end_ = 0;
    Sample   best_;          // highest sample so far
    Sample   before_best_;   // its neighbours, for interpolating the true peak
    Sample   after_best_;
    bool     have_before_ = false, have_after_ = false;
    bool     best_is_prev_ = false;

    Pass passes_[kMaxPasses];
    int  count_ = 0;
};

}  // namespace astro
