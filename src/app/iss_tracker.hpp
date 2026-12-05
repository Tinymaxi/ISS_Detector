// The box's knowledge of the space station: where it is, and when it comes.
//
// Three jobs, all built on src/astro:
//
//   It keeps the orbital elements — the copy saved in flash, or failing that
//   a set compiled in on the day this was written, so a box that has never
//   seen a network can still do something. Fresh ones arrive through
//   offer_elements().
//
//   It keeps the list of coming visible passes, searching two weeks ahead in
//   the background and again whenever the elements, the place or the clock
//   change.
//
//   It answers "where is it right now", for the compass.
//
// One pass is always the *target*: the one the countdown runs to. Left alone
// that is simply the next one. Picking a pass from the list "arms" it, which
// pins the target to that pass and tells the box somebody actually wants to
// be called for it — at whatever hour it happens.

#pragma once

#include <cstdint>

#include "app/settings.hpp"
#include "app/timekeeper.hpp"
#include "astro/passes.hpp"
#include "astro/sgp4.hpp"
#include "astro/sky.hpp"
#include "pico/stdlib.h"

namespace app {

class IssTracker {
public:
    static constexpr int kMaxPasses = astro::PassFinder::kMaxPasses;

    struct Live {
        bool               valid = false;
        astro::Look        look;
        astro::GroundPoint ground;
        bool               sunlit = false;
    };

    IssTracker(SettingsStore &settings, Timekeeper &time) : settings_(settings), time_(time) {}

    void begin();

    // Call every time round the main loop. `may_compute` is false while
    // something timing-critical is running; the search then simply waits.
    void poll(bool may_compute);

    // Elements from the network. False if they do not check out. On success
    // they are saved, and the passes are worked out again if they are newer.
    bool offer_elements(const char *line1, const char *line2, uint32_t fetched_unix);

    // The home location in the settings has changed.
    void location_changed();

    bool   has_elements() const { return sat_.valid(); }
    bool   builtin_elements() const { return builtin_; }
    double elements_epoch() const { return sat_.epoch_unix(); }
    float  elements_age_days() const;

    // Past about two weeks the elements drift far enough from the real orbit
    // that a pass time may be minutes out. The ISS screen and the clock say so.
    bool elements_stale() const { return elements_age_days() > 14.0f; }

    // For the console: report the elements as this many days old, to see the
    // warning without waiting a fortnight (0 = their real age). The passes
    // are worked out from the real ones all the same.
    void pretend_age_days(float days) { pretend_age_days_ = days; }

    int                count() const { return count_; }
    const astro::Pass &pass(int i) const { return passes_[i]; }
    bool               searching() const { return finder_.busy(); }
    float              progress() const { return finder_.progress(); }
    bool               searched() const { return searched_; }
    uint32_t           horizon() const { return horizon_; }  // how far ahead the list looks

    // The pass the countdown runs to, or nullptr if there is none.
    const astro::Pass *target() const;

    // The target, but only while its window is actually open.
    const astro::Pass *active() const;

    bool armed() const { return armed_; }
    bool is_armed(const astro::Pass &p) const;
    void arm(const astro::Pass &p);
    void disarm();

    const Live &live() const { return live_; }

    // A made-up pass, starting shortly, for showing off the alarm and the
    // compass without waiting for the real thing.
    void start_demo(uint32_t in_seconds);
    void stop_demo();
    bool demo() const { return demo_; }

    // For the serial log.
    uint32_t last_search_ms() const { return last_search_ms_; }
    uint32_t last_search_evals() const { return last_search_evals_; }

private:
    bool load(const char *line1, const char *line2);
    void request_search() { search_wanted_ = true; }
    void adopt_results();
    void update_live(uint32_t now);
    void demo_look(uint32_t now, astro::Look &look) const;

    SettingsStore &settings_;
    Timekeeper    &time_;

    astro::Sgp4       sat_;
    astro::Observer   observer_;
    astro::PassFinder finder_;
    bool              builtin_ = false;
    float             pretend_age_days_ = 0.0f;

    astro::Pass passes_[kMaxPasses];
    int         count_ = 0;
    bool        searched_ = false;
    uint32_t    horizon_ = 0;

    bool            search_wanted_ = false;
    bool            first_search_ = true;
    int             mirrored_ = 0;
    uint32_t        search_started_unix_ = 0;
    absolute_time_t search_started_at_{};
    absolute_time_t next_routine_search_{};
    uint32_t        last_search_ms_ = 0;
    uint32_t        last_search_evals_ = 0;
    uint32_t        seen_jumps_ = 0;

    bool        armed_ = false;
    astro::Pass armed_pass_;

    bool        demo_ = false;
    astro::Pass demo_pass_;

    Live            live_;
    absolute_time_t next_live_{};
};

}  // namespace app
