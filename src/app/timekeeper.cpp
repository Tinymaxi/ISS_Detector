#include "app/timekeeper.hpp"

#include <cstdio>

namespace app {
namespace {

// The DS3231 has no notion of "never set": after losing power it restarts at
// the turn of the century. Anything before this firmware existed is that, or
// garbage. 2026-01-01.
constexpr uint32_t kEarliestPlausible = 1767225600u;

constexpr uint32_t kAlignPollMs = 40;
constexpr uint32_t kAlignGiveUpMs = 1500;
constexpr uint32_t kResyncIntervalMs = 30 * 60 * 1000;

// A correction bigger than this counts as the clock having been wrong, rather
// than merely trimmed.
constexpr uint32_t kJumpThresholdS = 5;

// Write the DS3231 this close after a second boundary, so that its own
// seconds start in step with ours.
constexpr uint32_t kRtcWriteWindowMs = 25;

}  // namespace

// Howard Hinnant's civil-date algorithms: exact for the whole proleptic
// Gregorian calendar, and free of loops and tables.
int64_t days_from_civil(int y, int m, int d) {
    y -= m <= 2;
    const int64_t  era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153u * static_cast<unsigned>(m + (m > 2 ? -3 : 9)) + 2u) / 5u +
                         static_cast<unsigned>(d) - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

void civil_from_days(int64_t z, int &year, int &month, int &day) {
    z += 719468;
    const int64_t  era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    const int64_t  y = static_cast<int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const unsigned mp = (5u * doy + 2u) / 153u;
    day = static_cast<int>(doy - (153u * mp + 2u) / 5u + 1u);
    month = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
    year = static_cast<int>(y + (month <= 2));
}

const char *weekday_short(int weekday) {
    static const char *const k[7] = {"Mo", "Di", "Mi", "Do", "Fr", "Sa", "So"};
    return k[((weekday % 7) + 7) % 7];
}

const char *weekday_long(int weekday) {
    static const char *const k[7] = {"Montag",  "Dienstag", "Mittwoch", "Donnerstag",
                                     "Freitag", "Samstag",  "Sonntag"};
    return k[((weekday % 7) + 7) % 7];
}

const char *month_long(int month) {
    static const char *const k[12] = {"Januar",  "Februar", "März",      "April",
                                      "Mai",     "Juni",    "Juli",      "August",
                                      "September", "Oktober", "November", "Dezember"};
    return k[((month - 1) % 12 + 12) % 12];
}

namespace {

// 01:00 UTC on the last Sunday of a month.
uint32_t last_sunday_1am_utc(int year, int month) {
    const int     days_in_month = 31;  // only ever asked about March and October
    const int64_t last = days_from_civil(year, month, days_in_month);
    // 1970-01-01 was a Thursday, so day 3 was the first Sunday.
    const int64_t weekday_sun0 = ((last % 7) + 7 + 4) % 7;  // 0 = Sunday
    return static_cast<uint32_t>((last - weekday_sun0) * 86400 + 3600);
}

}  // namespace

bool Timekeeper::is_summer_time(uint32_t unix_s, DstRule rule) {
    if (rule != DstRule::kEurope) return false;
    int y, m, d;
    civil_from_days(unix_s / 86400u, y, m, d);
    return unix_s >= last_sunday_1am_utc(y, 3) && unix_s < last_sunday_1am_utc(y, 10);
}

int32_t Timekeeper::utc_offset_s(uint32_t unix_s) const {
    return static_cast<int32_t>(offset_min_) * 60 + (is_summer_time(unix_s, rule_) ? 3600 : 0);
}

LocalTime Timekeeper::local(uint32_t unix_s) const {
    LocalTime t;
    t.summer = is_summer_time(unix_s, rule_);
    const int64_t local_s = static_cast<int64_t>(unix_s) + utc_offset_s(unix_s);
    int64_t       days = local_s / 86400;
    int64_t       rem = local_s % 86400;
    if (rem < 0) {
        rem += 86400;
        days -= 1;
    }
    civil_from_days(days, t.year, t.month, t.day);
    t.hour = static_cast<int>(rem / 3600);
    t.minute = static_cast<int>((rem % 3600) / 60);
    t.second = static_cast<int>(rem % 60);
    t.weekday = static_cast<int>(((days % 7) + 7 + 3) % 7);  // day 0 was a Thursday
    return t;
}

uint32_t Timekeeper::from_local(int year, int month, int day, int hour, int minute,
                                int second) const {
    const int64_t wall = days_from_civil(year, month, day) * 86400 + hour * 3600 + minute * 60 + second;

    // The offset depends on the instant, which is what is being solved for.
    // Guess with winter time, then correct once: that settles every case
    // except the two ambiguous hours, which fall the way the header promises.
    int64_t utc = wall - static_cast<int64_t>(offset_min_) * 60;
    if (utc < 0) utc = 0;
    utc = wall - utc_offset_s(static_cast<uint32_t>(utc));
    if (utc < 0) utc = 0;
    return static_cast<uint32_t>(utc);
}

bool Timekeeper::read_rtc(uint32_t &unix_s) {
    drivers::DateTime t;
    if (!rtc_.read(t)) return false;
    rtc_present_ = true;

    bool lost = false;
    if (rtc_.lost_power(lost) && lost) return false;  // the oscillator stopped: not a time

    const int64_t s = days_from_civil(t.year, t.month, t.day) * 86400 + t.hour * 3600 +
                      t.minute * 60 + t.second;
    if (s < static_cast<int64_t>(kEarliestPlausible)) return false;
    unix_s = static_cast<uint32_t>(s);
    return true;
}

void Timekeeper::adopt(uint32_t unix_s, uint32_t frac_ms, Source source) {
    const uint32_t before = now();
    const uint32_t shift = before > unix_s ? before - unix_s : unix_s - before;
    if (!valid() || shift > kJumpThresholdS) jumps_++;

    boot_unix_us_ = static_cast<int64_t>(unix_s) * 1000000 + static_cast<int64_t>(frac_ms) * 1000 -
                    static_cast<int64_t>(time_us_64());
    // A better source is never displaced by a worse one: once NTP has spoken,
    // a later reading of the DS3231 refines the offset but not the label.
    if (source == Source::kNtp || source == Source::kManual || source_ == Source::kNone) {
        source_ = source;
    }
}

void Timekeeper::begin() {
    rtc_present_ = rtc_.present();

    uint32_t unix_s = 0;
    if (read_rtc(unix_s)) {
        // Half a second is the best guess for a reading that could be
        // anywhere in its second. The alignment below replaces it.
        adopt(unix_s, 500, Source::kRtc);
        aligning_ = true;
        align_seen_ = unix_s;
        align_next_ = make_timeout_time_ms(kAlignPollMs);
        align_give_up_ = make_timeout_time_ms(kAlignGiveUpMs);
    }
    next_resync_ = make_timeout_time_ms(kResyncIntervalMs);
}

uint32_t Timekeeper::now() const {
    if (!valid()) return 0;
    const int64_t us = boot_unix_us_ + static_cast<int64_t>(time_us_64());
    return us <= 0 ? 0 : static_cast<uint32_t>(us / 1000000);
}

uint32_t Timekeeper::ms_in_second() const {
    if (!valid()) return 0;
    const int64_t us = boot_unix_us_ + static_cast<int64_t>(time_us_64());
    return us <= 0 ? 0 : static_cast<uint32_t>((us % 1000000) / 1000);
}

void Timekeeper::set_from_ntp(uint32_t unix_s, uint32_t frac_ms) {
    adopt(unix_s, frac_ms, Source::kNtp);
    last_ntp_ = unix_s;
    aligning_ = false;
    rtc_write_pending_ = true;
    next_resync_ = make_timeout_time_ms(kResyncIntervalMs);
}

void Timekeeper::set_manual(uint32_t unix_s) {
    adopt(unix_s, 0, Source::kManual);
    aligning_ = false;
    rtc_write_pending_ = true;
}

void Timekeeper::poll() {
    // Pass a fresh time on to the DS3231, just after a second begins.
    if (rtc_write_pending_ && valid() && ms_in_second() < kRtcWriteWindowMs) {
        rtc_write_pending_ = false;
        const uint32_t    s = now();
        int               y, mo, d;
        civil_from_days(s / 86400u, y, mo, d);
        drivers::DateTime t;
        t.year = y;
        t.month = mo;
        t.day = d;
        t.hour = static_cast<int>((s % 86400u) / 3600u);
        t.minute = static_cast<int>((s % 3600u) / 60u);
        t.second = static_cast<int>(s % 60u);
        if (rtc_.write(t)) {
            rtc_present_ = true;
            printf("time: DS3231 set to %04d-%02d-%02d %02d:%02d:%02d UTC\n", t.year, t.month,
                   t.day, t.hour, t.minute, t.second);
        } else {
            printf("time: DS3231 did not accept the time\n");
        }
        next_resync_ = make_timeout_time_ms(kResyncIntervalMs);
        return;
    }

    // Watch the DS3231 until its seconds change. That instant is a true
    // second boundary, so the offset can be set to a few tens of milliseconds.
    if (aligning_) {
        if (time_reached(align_give_up_)) {
            aligning_ = false;  // not ticking; keep the half-second guess
        } else if (time_reached(align_next_)) {
            align_next_ = make_timeout_time_ms(kAlignPollMs);
            uint32_t unix_s = 0;
            if (read_rtc(unix_s) && unix_s != align_seen_) {
                aligning_ = false;
                adopt(unix_s, kAlignPollMs / 2, Source::kRtc);
            }
        }
        return;
    }

    // Every half hour, lean on the DS3231 again to take out the Pico's drift.
    // Not while a write to it is waiting — that would read back the old time.
    if (!rtc_write_pending_ && rtc_present_ && time_reached(next_resync_)) {
        next_resync_ = make_timeout_time_ms(kResyncIntervalMs);
        uint32_t unix_s = 0;
        if (read_rtc(unix_s)) {
            aligning_ = true;
            align_seen_ = unix_s;
            align_next_ = make_timeout_time_ms(kAlignPollMs);
            align_give_up_ = make_timeout_time_ms(kAlignGiveUpMs);
        }
    }
}

}  // namespace app
