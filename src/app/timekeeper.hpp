// What time it is, and what that means on the wall.
//
// Three clocks are in play and this is where they meet:
//
//   The Pico's own microsecond counter — always running, perfectly smooth,
//   and with no idea what the date is. It drifts a couple of seconds a day.
//
//   The DS3231 — knows the date, survives a pulled plug on its coin cell, and
//   drifts about a second a week. It is what makes the box "instant on": the
//   time is on the display before WiFi has even been asked for.
//
//   NTP — exactly right, but only when there is a network.
//
// So: the counter does the counting, anchored to UTC by an offset. That offset
// is taken from the DS3231 at boot and refreshed from it every half hour, and
// when NTP answers, NTP corrects both.
//
// Everything internal is UTC. Local time exists only at the edge, for the
// display and for the alarm, which is why a time zone change or the hour that
// moves twice a year never disturbs a countdown.

#pragma once

#include <cstdint>

#include "drivers/ds3231.hpp"
#include "pico/stdlib.h"

namespace app {

struct LocalTime {
    int  year = 2000, month = 1, day = 1;
    int  hour = 0, minute = 0, second = 0;
    int  weekday = 0;   // 0 = Monday ... 6 = Sunday
    bool summer = false;
};

// Which rule moves the clocks. Europe changes at 01:00 UTC on the last Sunday
// of March and of October, the same instant in every member state.
enum class DstRule : uint8_t { kNone = 0, kEurope = 1 };

class Timekeeper {
public:
    enum class Source { kNone, kRtc, kNtp, kManual };

    explicit Timekeeper(drivers::Ds3231 &rtc) : rtc_(rtc) {}

    // Reads the DS3231. If it holds a believable time, the box knows the time
    // from here on, to within a second; poll() then tightens that.
    void begin();

    // Call every time round the main loop.
    void poll();

    bool   valid() const { return source_ != Source::kNone; }
    Source source() const { return source_; }

    // Seconds since 1970, UTC. Zero while the time is not known.
    uint32_t now() const;
    uint32_t ms_in_second() const;

    // Adopts a time from the network and passes it on to the DS3231 at the
    // next second boundary.
    void set_from_ntp(uint32_t unix_s, uint32_t frac_ms);

    // Adopts a time somebody dialled in, taken to be exact at this instant.
    void set_manual(uint32_t unix_s);

    // When NTP last answered, as Unix time; zero if it never has this boot.
    uint32_t last_ntp() const { return last_ntp_; }

    // Counts the times the clock has been set to something materially
    // different — first becoming known, or corrected by more than a few
    // seconds. Anything that has planned against the old time (the list of
    // ISS passes, above all) watches this to know its plan is void.
    uint32_t jumps() const { return jumps_; }

    bool rtc_present() const { return rtc_present_; }

    void set_zone(int16_t utc_offset_min, DstRule rule) {
        offset_min_ = utc_offset_min;
        rule_ = rule;
    }

    LocalTime local(uint32_t unix_s) const;
    LocalTime local_now() const { return local(now()); }

    // The UTC instant of a wall-clock time in the current zone. The hour that
    // does not exist in spring resolves forward; the one that happens twice
    // in autumn resolves to the first.
    uint32_t from_local(int year, int month, int day, int hour, int minute, int second) const;

    // Seconds east of UTC at that instant, summer time included.
    int32_t utc_offset_s(uint32_t unix_s) const;

    static bool is_summer_time(uint32_t unix_s, DstRule rule);

private:
    void adopt(uint32_t unix_s, uint32_t frac_ms, Source source);
    bool read_rtc(uint32_t &unix_s);

    drivers::Ds3231 &rtc_;
    Source           source_ = Source::kNone;
    bool             rtc_present_ = false;

    // Unix time, in microseconds, at the moment the Pico's counter read zero.
    int64_t boot_unix_us_ = 0;

    int16_t offset_min_ = 60;
    DstRule rule_ = DstRule::kEurope;

    uint32_t last_ntp_ = 0;
    uint32_t jumps_ = 0;

    // Catching the DS3231 at the instant its seconds digit turns over, which
    // is the only moment its time is known to better than a second.
    bool            aligning_ = false;
    uint32_t        align_seen_ = 0;
    absolute_time_t align_next_{};
    absolute_time_t align_give_up_{};
    absolute_time_t next_resync_{};

    bool rtc_write_pending_ = false;
};

// --- calendar helpers, shared with anything that formats a date -------------

// Days since 1970-01-01 for a civil date, and back.
int64_t days_from_civil(int year, int month, int day);
void    civil_from_days(int64_t days, int &year, int &month, int &day);

// German two-letter weekday, 0 = Monday: "Mo", "Di", ...
const char *weekday_short(int weekday);
const char *weekday_long(int weekday);
const char *month_long(int month);  // 1-12

}  // namespace app
