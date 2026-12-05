#include "app/iss_tracker.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace app {
namespace {

// The station's elements from CelesTrak on 15 November 2026. A box that has
// never been on a network starts from these. They are honest for a couple of
// weeks and increasingly wrong after that, which elements_stale() reports.
constexpr char kBuiltinLine1[] =
    "1 25544U 98067A   26318.94812294  .00009771  00000+0  18276-3 0  9999";
constexpr char kBuiltinLine2[] =
    "2 25544  51.6323 274.0377 0007413  26.4902 333.6464 15.49382049595126";

constexpr uint32_t kSearchSpanS = 14 * 86400;

// With the list in hand, look again this often so it never runs dry.
constexpr uint32_t kRoutineSearchMs = 6 * 60 * 60 * 1000;

// How much of one main-loop pass the search may take. On an RP2040 a single
// step is already longer than this, so it does exactly one; on an RP2350 it
// fits several, and the search finishes that much sooner.
constexpr int64_t kStepBudgetUs = 1500;

constexpr uint32_t kLiveIntervalMs = 500;
constexpr uint32_t kLiveIntervalActiveMs = 200;

// The demo pass: up in the west-south-west, over the top to the north, down
// in the east-north-east.
constexpr uint32_t kDemoDurationS = 150;
constexpr float    kDemoStartAz = 250.0f;
constexpr float    kDemoSweepAz = 170.0f;
constexpr float    kDemoPeakEl = 68.0f;

}  // namespace

bool IssTracker::load(const char *line1, const char *line2) {
    astro::Sgp4 candidate;
    if (!candidate.init(line1, line2)) return false;
    finder_.cancel();  // it holds a pointer to the object about to change
    sat_ = candidate;
    return true;
}

void IssTracker::begin() {
    const Settings &s = settings_.get();
    observer_.set(s.latitude_deg, s.longitude_deg, s.altitude_m);

    builtin_ = false;
    if (s.tle_line1[0] == '\0' || !load(s.tle_line1, s.tle_line2)) {
        load(kBuiltinLine1, kBuiltinLine2);
        builtin_ = true;
    } else {
        // A saved set that is older than the one compiled in means the box sat
        // in a drawer across a firmware update. Take the newer.
        astro::Sgp4 builtin;
        if (builtin.init(kBuiltinLine1, kBuiltinLine2) && builtin.epoch_unix() > sat_.epoch_unix()) {
            load(kBuiltinLine1, kBuiltinLine2);
            builtin_ = true;
        }
    }

    seen_jumps_ = time_.jumps();
    request_search();
}

float IssTracker::elements_age_days() const {
    if (pretend_age_days_ > 0.0f) return pretend_age_days_;
    if (!sat_.valid() || !time_.valid()) return 0.0f;
    return static_cast<float>((static_cast<double>(time_.now()) - sat_.epoch_unix()) / 86400.0);
}

bool IssTracker::offer_elements(const char *line1, const char *line2, uint32_t fetched_unix) {
    astro::Sgp4 candidate;
    if (!candidate.init(line1, line2)) return false;
    if (candidate.catalog_number() != 25544) return false;  // somebody else's satellite

    Settings &s = settings_.get();
    s.tle_fetched = fetched_unix;

    // The two sources update on their own schedules, so the answer can be a
    // set older than the one in hand. Keep the newer; either way remember
    // that the question was asked, so it is not asked again for a while.
    const bool newer = !sat_.valid() || candidate.epoch_unix() > sat_.epoch_unix() + 1.0;
    if (newer) {
        strncpy(s.tle_line1, line1, sizeof(s.tle_line1) - 1);
        s.tle_line1[sizeof(s.tle_line1) - 1] = '\0';
        strncpy(s.tle_line2, line2, sizeof(s.tle_line2) - 1);
        s.tle_line2[sizeof(s.tle_line2) - 1] = '\0';
        load(s.tle_line1, s.tle_line2);
        builtin_ = false;
        request_search();
    }
    settings_.save();
    return true;
}

void IssTracker::location_changed() {
    const Settings &s = settings_.get();
    finder_.cancel();
    observer_.set(s.latitude_deg, s.longitude_deg, s.altitude_m);
    // Passes worked out for the old place are simply wrong for the new one.
    count_ = 0;
    searched_ = false;
    first_search_ = true;
    disarm();
    request_search();
}

bool IssTracker::is_armed(const astro::Pass &p) const {
    if (!armed_) return false;
    const uint32_t d = p.start > armed_pass_.start ? p.start - armed_pass_.start
                                                   : armed_pass_.start - p.start;
    return d < 900;  // the same pass, give or take a re-prediction
}

void IssTracker::arm(const astro::Pass &p) {
    armed_pass_ = p;
    armed_ = true;
}

void IssTracker::disarm() { armed_ = false; }

const astro::Pass *IssTracker::target() const {
    if (demo_) return &demo_pass_;
    if (!time_.valid()) return nullptr;
    if (armed_) return &armed_pass_;

    const uint32_t now = time_.now();
    for (int i = 0; i < count_; i++) {
        if (passes_[i].end >= now) return &passes_[i];
    }
    return nullptr;
}

const astro::Pass *IssTracker::active() const {
    const astro::Pass *t = target();
    if (t == nullptr) return nullptr;
    const uint32_t now = time_.now();
    return (now >= t->start && now <= t->end) ? t : nullptr;
}

void IssTracker::start_demo(uint32_t in_seconds) {
    const uint32_t now = time_.valid() ? time_.now() : 0;
    demo_pass_ = astro::Pass{};
    demo_pass_.start = now + in_seconds;
    demo_pass_.end = demo_pass_.start + kDemoDurationS;
    demo_pass_.peak = demo_pass_.start + kDemoDurationS / 2;
    demo_pass_.start_az = kDemoStartAz;
    demo_pass_.start_el = 10.0f;
    demo_pass_.peak_az = fmodf(kDemoStartAz + kDemoSweepAz / 2.0f, 360.0f);
    demo_pass_.peak_el = kDemoPeakEl;
    demo_pass_.end_az = fmodf(kDemoStartAz + kDemoSweepAz, 360.0f);
    demo_pass_.end_el = 10.0f;
    demo_pass_.magnitude = -3.6f;
    demo_pass_.stars = 5;
    demo_ = true;
}

void IssTracker::stop_demo() { demo_ = false; }

void IssTracker::demo_look(uint32_t now, astro::Look &look) const {
    const float t = static_cast<float>(static_cast<int32_t>(now - demo_pass_.start)) +
                    static_cast<float>(time_.ms_in_second()) / 1000.0f;
    const float x = t / static_cast<float>(kDemoDurationS);
    if (x < 0.0f) {
        // Still on its way up from below the horizon.
        look.az_deg = kDemoStartAz;
        look.el_deg = 10.0f + t / 6.0f < -30.0f ? -30.0f : 10.0f + t / 6.0f;
    } else {
        const float xc = x > 1.0f ? 1.0f : x;
        look.az_deg = fmodf(kDemoStartAz + kDemoSweepAz * xc, 360.0f);
        look.el_deg = 10.0f + (kDemoPeakEl - 10.0f) * sinf(3.14159265f * xc);
    }
    look.range_km = 420.0 / sin((look.el_deg < 8.0 ? 8.0 : look.el_deg) * astro::kDegToRad);
}

void IssTracker::update_live(uint32_t now) {
    live_.valid = false;
    if (!sat_.valid() || !time_.valid()) return;

    const double t = static_cast<double>(now) + static_cast<double>(time_.ms_in_second()) / 1000.0;
    astro::Vec3  r;
    if (!sat_.position(t, r)) return;

    const double      gmst = astro::gmst_rad(t);
    const astro::Vec3 sun = astro::sun_direction(t);
    live_.look = observer_.look_at(r, gmst);
    live_.ground = astro::ground_point(r, gmst);
    live_.sunlit = astro::is_sunlit(r, sun);
    live_.valid = true;

    // During the demo the real station is somewhere else entirely; the
    // compass follows the pretend one.
    if (demo_) demo_look(now, live_.look);
}

void IssTracker::adopt_results() {
    count_ = finder_.count();
    for (int i = 0; i < count_; i++) passes_[i] = finder_.pass(i);

    // If a pass is armed, refresh it from the new prediction so its countdown
    // follows the newer elements. If it is no longer in the list — beyond the
    // sixteenth, or not predicted any more — the armed copy stands.
    if (armed_) {
        for (int i = 0; i < count_; i++) {
            if (is_armed(passes_[i])) {
                armed_pass_ = passes_[i];
                break;
            }
        }
    }
}

void IssTracker::poll(bool may_compute) {
    if (!time_.valid() || !sat_.valid()) return;
    const uint32_t now = time_.now();

    // The clock moved under us: everything planned against it is off.
    if (time_.jumps() != seen_jumps_) {
        seen_jumps_ = time_.jumps();
        request_search();
    }

    // Tidy away what is over.
    while (count_ > 0 && passes_[0].end + 30 < now) {
        for (int i = 1; i < count_; i++) passes_[i - 1] = passes_[i];
        count_--;
    }
    if (armed_ && armed_pass_.end + 30 < now) armed_ = false;
    if (demo_ && demo_pass_.end + 8 < now) demo_ = false;

    if (!finder_.busy() && !search_wanted_ && time_reached(next_routine_search_)) {
        request_search();
    }

    if (search_wanted_ && !finder_.busy()) {
        search_wanted_ = false;
        finder_.begin(&sat_, &observer_, now, kSearchSpanS);
        search_started_unix_ = now;
        search_started_at_ = get_absolute_time();
        next_routine_search_ = make_timeout_time_ms(kRoutineSearchMs);
        mirrored_ = 0;
    }

    if (finder_.busy() && may_compute) {
        const absolute_time_t slice = get_absolute_time();
        while (finder_.step()) {
            if (absolute_time_diff_us(slice, get_absolute_time()) >= kStepBudgetUs) break;
        }

        // The very first search has nothing to show until it finishes, and
        // the next pass is the first thing it finds — so let the list grow as
        // it goes rather than making somebody wait for the whole fortnight.
        if (first_search_ && finder_.count() != mirrored_) {
            mirrored_ = finder_.count();
            adopt_results();
        }

        if (finder_.done()) {
            adopt_results();
            searched_ = true;
            first_search_ = false;
            horizon_ = search_started_unix_ + kSearchSpanS;
            last_search_evals_ = finder_.evaluations();
            last_search_ms_ = static_cast<uint32_t>(
                absolute_time_diff_us(search_started_at_, get_absolute_time()) / 1000);
            printf("iss: %d visible passes in the next 14 days (%lu evaluations, %lu ms)\n", count_,
                   static_cast<unsigned long>(last_search_evals_),
                   static_cast<unsigned long>(last_search_ms_));
        }
    }

    if (time_reached(next_live_) && may_compute) {
        next_live_ = make_timeout_time_ms(active() != nullptr ? kLiveIntervalActiveMs
                                                              : kLiveIntervalMs);
        update_live(now);
    }
}

}  // namespace app
