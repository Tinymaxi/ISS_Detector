// Everything the box has to remember with the power off.
//
// The WiFi network and its password, where home is, the alarm, how loud to be,
// which way round the ring was fitted, the best scores, and the last orbital
// elements it downloaded — so that after a power cut it can go straight back
// to predicting passes without waiting for the network.
//
// It lives in the Pico's own flash, in two sectors near the top that the
// program never reaches. Two, because flash can only be rewritten by erasing
// a whole sector first, and a plug pulled between the erase and the write
// would otherwise take every setting with it. Each save goes to whichever
// sector does not hold the current copy, so there is always one good one.
//
// The password is stored as typed, in the clear. There is nowhere on a Pico
// to hide a key from somebody holding the board, so encrypting it would be
// theatre; the honest position is that whoever has the box has the password.

#pragma once

#include <cstdint>

namespace app {

enum class IssAlert : uint8_t {
    kOff = 0,      // never make a noise about a pass
    kChosen = 1,   // only for a pass picked from the list
    kDaytime = 2,  // any visible pass between 07:00 and 21:00, plus picked ones
};

// The night clock: in the night hours (23:00 to 06:00 unless set otherwise)
// the box shows only the time, in a faint red, once nobody has touched it for
// a minute. Zero is "on", so that a box with settings saved before there was
// a night clock has one.
enum class NightMode : uint8_t {
    kAuto = 0,
    kOff = 1,
};

// Whether `hour` falls in a night that starts at `from` o'clock and is over at
// `to`. Across midnight (21 to 9) or not (1 to 5); the same hour twice is no
// night at all, which the settings menu does not offer.
inline bool in_night_hours(int hour, int from, int to) {
    if (from == to) return false;
    if (from < to) return hour >= from && hour < to;
    return hour >= from || hour < to;
}

// Settings::button_lamp: what the big button's lamp does while nothing in
// particular calls for it. Zero is the breathing it always had. The game,
// and anything ringing, light it their own way whatever this says.
// kWhenUsed breathes too, but goes out once nobody has turned or pressed
// anything for five minutes, and comes back with the next touch.
enum class ButtonLamp : uint8_t {
    kBreathe = 0,
    kSteady = 1,
    kOff = 2,
    kWhenUsed = 3,
};
constexpr int kButtonLampChoices = 4;

// The order the menu steps through them: on, on, while used, off.
constexpr ButtonLamp kButtonLampOrder[kButtonLampChoices] = {
    ButtonLamp::kBreathe, ButtonLamp::kSteady, ButtonLamp::kWhenUsed, ButtonLamp::kOff};

// Settings::flags.
constexpr uint8_t kFlagDiscoSound = 1u << 0;   // the disco plays its beat
constexpr uint8_t kFlagGasAlarmOff = 1u << 1;  // the gas watch keeps quiet
constexpr uint8_t kFlagWifiOff = 1u << 2;      // the WiFi radio is switched off
constexpr uint8_t kFlagWifiDaily = 1u << 5;    // ...or wakes once a day to fetch what it needs
// Two bits for how bright the ring is in UHR: 0 full, 1 dimmed, 2 faint.
constexpr int     kClockRingDimShift = 3;
constexpr uint8_t kClockRingDimMask = 3u << kClockRingDimShift;
constexpr int     kClockRingDimChoices = 3;
inline int        clock_ring_dim(uint8_t flags) { return ((flags & kClockRingDimMask) >> kClockRingDimShift) % kClockRingDimChoices; }
inline uint8_t    with_clock_ring_dim(uint8_t flags, int dim) {
    return static_cast<uint8_t>((flags & ~kClockRingDimMask) | ((dim << kClockRingDimShift) & kClockRingDimMask));
}

// Settings::timer_seconds.
constexpr uint16_t kTimerUnset = 0;          // never set: start at five minutes
constexpr uint16_t kTimerStopwatch = 0xFFFF; // set to 0:00, which counts up

struct Settings {
    char wifi_ssid[33];
    char wifi_password[65];

    // The kitchen timer's last setting, in seconds, or one of the kTimer
    // values above. In two bytes that were padding until now, for the same
    // reason as clock_theme below.
    uint16_t timer_seconds;

    // Home. `location_set` is false until somebody has confirmed it, so the
    // box can tell a real Bern from the default one.
    float   latitude_deg;
    float   longitude_deg;
    int16_t altitude_m;
    bool    location_set;

    // Which of the clock's colour themes is showing; see app/clock_themes.hpp.
    //
    // It sits here, and not at the end where a new setting would normally
    // go, because this byte was there all along as padding in front of the
    // sixteen-bit number below, and saved as zero. Using it leaves every
    // other setting exactly where it was, so a box that has its WiFi password
    // typed in keeps it across the firmware that added this — and reads
    // theme 0, the amber it always had. settings.cpp holds the layout to that.
    uint8_t clock_theme;

    int16_t utc_offset_min;  // before summer time
    uint8_t dst_rule;        // app::DstRule

    uint8_t alarm_hour;
    uint8_t alarm_minute;
    bool    alarm_on;

    uint8_t volume;     // 0 off, 1 quiet, 2 medium, 3 loud
    uint8_t iss_alert;  // app::IssAlert

    // Which physical pixel sits at twelve o'clock, and whether the ring
    // counts clockwise seen from the front.
    uint8_t ring_offset;
    bool    ring_reversed;

    uint16_t game_best;
    uint8_t  pups_best;

    // The most recent orbital elements and when they were fetched (Unix).
    char     tle_line1[70];
    char     tle_line2[70];

    // Three more bytes of old padding, saved as zero, so zero is what each
    // of these means on a box that has never set them.
    uint8_t night_mode;  // app::NightMode
    uint8_t alarm_tone;  // which ringtone the alarm clock plays; 0 the beeps it always had
    uint8_t flags;       // kFlag... above

    uint32_t tle_fetched;

    // --- version 2 ----------------------------------------------------------
    // The padding above is used up, so from here on new settings go on the
    // end. A copy saved by older firmware is shorter, and SettingsStore::load()
    // gives whatever it is too old to have its default; see settings.cpp.

    // The night clock's hours: on from `night_from_hour` o'clock until
    // `night_to_hour`, normally 23 and 6.
    uint8_t night_from_hour;
    uint8_t night_to_hour;

    // Whose birthday the box knows: on that day an alarm plays the birthday
    // song, whatever ringtone was chosen. Day 0 is nobody's.
    uint8_t birthday_day;
    uint8_t birthday_month;

    uint8_t button_lamp;  // app::ButtonLamp; was spare, so zero: breathing

    // RECHNEN: the level last chosen (0, plus to ten, on a box that never
    // chose one; see app/math_problems.hpp) and every star earned so far —
    // one for each sum answered right the first time.
    uint8_t  math_level;
    uint16_t math_stars;

    // The last thing the box did on its own that could be heard: when (unix
    // seconds, 0 for not known), what (app::BoxEvent), and for a restart the
    // part of the main loop that hung. Kept so that "it made a noise in the
    // night" can be looked up afterwards with 'status', even after the plug
    // has been pulled.
    uint32_t last_event_time;
    uint8_t  last_event;
    uint8_t  last_event_detail;

    // 1 once math_level counts the levels as they are now. Until December
    // 2026 the first was counting to ten and there was no times or divide;
    // App::begin() moves an older choice to the same level in the new list.
    uint8_t math_levels_v2;

    // What the ring shows in UHR (app::ClockFace). It was the last spare
    // byte, so zero, the clock hands, is what a box that never chose has.
    // Anything later goes on the end with a new version.
    uint8_t clock_face;
};

// Settings::last_event. Zero, on a box that has never recorded one, is none.
enum class BoxEvent : uint8_t { kNone, kAlarm, kTimer, kGas, kWatchdog };

class SettingsStore {
public:
    // Loads the newer valid copy, or falls back to defaults. True if a saved
    // copy was found.
    bool load();

    // Writes the current values. Blocks for up to about a tenth of a second
    // with interrupts off, which is how long erasing a flash sector takes.
    bool save();

    // Back to defaults, in memory and in flash.
    void reset();

    Settings       &get() { return data_; }
    const Settings &get() const { return data_; }

    bool wifi_configured() const { return data_.wifi_ssid[0] != '\0'; }

private:
    void set_defaults();

    Settings data_{};
    uint32_t sequence_ = 0;
    int      current_slot_ = -1;  // which sector holds the copy in use
};

}  // namespace app
