#include "app/app.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "app/boot_guard.hpp"
#include "app/modes/modes.hpp"
#include "hardware/watchdog.h"
#include "pico/stdlib.h"

namespace app {
namespace {

constexpr uint32_t kFrameMs = 40;           // 25 frames a second
constexpr uint32_t kRefreshMs = 1000;       // resend the pixels this often regardless
constexpr uint32_t kBannerMs = 900;
constexpr uint32_t kIdleCancelMs = 5 * 60 * 1000;
constexpr uint32_t kSaveSoonMs = 4000;

// A part of the loop that takes longer than this says so on the console.
// Saving the settings, the slowest thing it does on purpose, takes a tenth.
constexpr uint64_t kSlowStepUs = 300000;

// Holding the big button says nothing for the first second and a half, like
// any other press. From then until the lights go out, the box counts down.
constexpr uint32_t kNightCueMs = InputReader::kButtonHoldMs;

// How long "Uhr stellen > aus dem Internet" waits before saying it got no
// answer: long enough for the first try and the retry twenty seconds later.
constexpr uint32_t kTimeAskMs = 45 * 1000;

// The big button's lamp when it is set to glow without breathing: about the
// middle of the breath, which runs from 12 to 200.
constexpr uint8_t kLampSteady = 100;

// Einstellungen > Knopflicht > bei Benutzung: how long after the last turn
// or press the lamp stays on.
constexpr uint32_t kLampIdleMs = 5 * 60 * 1000;

// With the WiFi once a day, the day's sync waits until nobody has touched the
// box for this long: waking the radio holds everything up for most of a
// second, which is better spent while nobody is watching.
constexpr uint32_t kSyncQuietMs = 2 * 60 * 1000;

// The night clock comes on after this long untouched, in the hours set for it.
constexpr uint32_t kNightIdleMs = 60 * 1000;

// At night the time is on the digits in red at the LEDs' lowest step — 60 here
// becomes 1 out of 255 once the digits' master brightness and the gamma curve
// have had it. It is sent like any other frame, only when it changes, which
// with the colon blinking is once a second, and it is perfectly steady.
//
// There is nothing between that step and off. Lighting each segment for only
// one short frame in `night_dim_` goes dimmer still, but the LEDs dim by
// flashing about 400 times a second, and taking turns leaves each segment so
// few of those flashes that it flickers, at 8 turns as at 30. It stays
// available from the console (`nightdim`) and is off — 1 — by default. Those
// frames are sent by a hardware timer and DMA so that the main loop's busy
// moments cannot make them stutter.
constexpr Colour   kNightRed{60, 0, 0};
constexpr uint     kNightFrameUs = 2500;

// The ring runs at full master brightness, so there a red of 30 is what
// reaches the LEDs as their lowest step.
constexpr Rgb kFaintRed{30.0f / 255.0f, 0.0f, 0.0f};
constexpr int      kNightDimMax = 32;

// Lights out: a short press shows the time in that red for this long — the
// four dots under the digits counting it down, one going out each second
// from the right — and after this long the lights come back by themselves:
// a night's sleep and some to spare.
constexpr uint32_t kPeekMs = 4 * 1000;
constexpr uint32_t kDarkMaxMs = 10u * 60u * 60u * 1000u;

// CO2. The warning comes where the guidance says a room should be aired, and
// where the screens say "Bitte lüften!" (Air::level 3), and does not clear
// until the air is back to good, so it cannot chatter on and off around one
// number.
constexpr uint16_t kCo2WarnPpm = 1000;
constexpr uint16_t kCo2ClearPpm = 800;
constexpr uint32_t kAirCheckMs = 5000;      // the sensor's own rhythm
constexpr int      kStuffySamples = 3;      // fifteen seconds over, not one breath

// How long each kind of ringing goes on if nobody stops it.
constexpr uint32_t kAlarmMaxMs = 3 * 60 * 1000;
constexpr uint32_t kTimerMaxMs = 2 * 60 * 1000;
constexpr uint32_t kGasMaxMs = 2 * 60 * 1000;

// The gas watch.
//
// The sensor's own baseline follows the room within a minute or two, which is
// right for the Pups-o-Meter and no use here: gas that stays would simply
// become the new normal. So the watch keeps a reference of its own, which
// falls as fast as the air clears but rises only over hours, and sounds when
// the reading has stood at twice that for two minutes. A small change on a
// sensor that reads next to nothing is not counted, whatever the ratio.
//
// A metal-oxide sensor takes a while to settle after the power comes on, so
// for the first ten minutes the watch only learns.
constexpr uint32_t kGasCheckMs = 1000;
constexpr uint32_t kGasWarmUpMs = 10 * 60 * 1000;
constexpr float    kGasWarmUpTauS = 30.0f;
constexpr float    kGasFallTauS = 120.0f;
constexpr float    kGasRiseTauS = 3.0f * 3600.0f;
constexpr float    kGasHighRatio = 2.0f;
constexpr float    kGasClearRatio = 1.5f;
constexpr float    kGasMinExcessV = 0.05f;
constexpr float    kGasMinReferenceV = 0.02f;
constexpr uint32_t kGasAlarmAfterMs = 2 * 60 * 1000;
constexpr uint32_t kGasRepeatMs = 10 * 60 * 1000;

constexpr int kWakingFromHour = 7;
constexpr int kWakingUntilHour = 21;

// Seconds before a pass at which the box speaks up.
constexpr int32_t kIssSoonS = 600;
constexpr int32_t kIssMinuteS = 60;
constexpr int32_t kIssBeepsS = 10;

const char *ringing_name(Ringing r) {
    switch (r) {
        case Ringing::kAlarm: return "alarm";
        case Ringing::kTimer: return "timer";
        case Ringing::kGas:   return "gas alarm";
        default:              return "nothing";
    }
}

}  // namespace

App::App(const Hardware &h)
    : hw(h),
      screen(h.lcd),
      ring(h.ring_pixels),
      digits(h.digit_pixels),
      sounds(h.buzzer),
      input(h.encoder, h.button),
      time(h.rtc),
      iss(settings, time),
      network(h.wifi, time, iss, settings),
      orbit(h.ring_pixels) {
    // There is one App and it lives for ever, so the modes can simply be
    // statics here: no heap, and no header has to spell out their sizes.
    static ClockMode clock(*this);
    static IssMode   iss_mode(*this);
    static AirMode   air(*this);
    static PupsMode  pups(*this);
    static GameMode  game(*this);
    static MathMode  math(*this);
    static JokeMode  joke(*this);
    static DiscoMode disco(*this);
    static AlarmMode alarm(*this);
    static TimerMode timer_mode(*this);
    static SkyMode   sky_mode(*this);
    static SleepMode sleep(*this);
    static SetupMode setup(*this);

    modes_[static_cast<int>(ModeId::kClock)] = &clock;
    modes_[static_cast<int>(ModeId::kIss)] = &iss_mode;
    modes_[static_cast<int>(ModeId::kAir)] = &air;
    modes_[static_cast<int>(ModeId::kPups)] = &pups;
    modes_[static_cast<int>(ModeId::kGame)] = &game;
    modes_[static_cast<int>(ModeId::kMath)] = &math;
    modes_[static_cast<int>(ModeId::kJoke)] = &joke;
    modes_[static_cast<int>(ModeId::kDisco)] = &disco;
    modes_[static_cast<int>(ModeId::kAlarm)] = &alarm;
    modes_[static_cast<int>(ModeId::kTimer)] = &timer_mode;
    modes_[static_cast<int>(ModeId::kSky)] = &sky_mode;
    modes_[static_cast<int>(ModeId::kSleep)] = &sleep;
    modes_[static_cast<int>(ModeId::kSetup)] = &setup;
}

void App::apply_settings() {
    const Settings &cfg = settings.get();
    sounds.set_volume(cfg.volume);
    time.set_zone(cfg.utc_offset_min, static_cast<DstRule>(cfg.dst_rule));
    ring.set_orientation(cfg.ring_offset, cfg.ring_reversed);
}

void App::begin_display() {
    const bool had_settings = settings.load();
    apply_settings();
    printf("settings: %s\n", had_settings ? "loaded from flash" : "none saved, using defaults");

    screen.begin();
    screen.backlight(255, 170, 60, false);
    screen.center(0, "Die ISS-Box");
    screen.center(1, "Hallo!");
    screen.flush(Screen::kCols * Screen::kRows);

    // The DS3231 answers at once, so the time can be on the digits before
    // anything slower has even been started — and in the colours it was last
    // left in, rather than amber for the three seconds the radio takes.
    time.begin();
    static_cast<ClockMode &>(mode(ModeId::kClock)).draw_digits(0, true);
    digits.show(true);
}

void App::begin(bool co2_sensor_present) {
    air_.sensor = co2_sensor_present;

    iss.begin();
    const bool wifi_hung = BootGuard::watchdog_restart() && (BootGuard::died_in() == LoopStep::kWifi ||
                                                             BootGuard::died_in() == LoopStep::kNetwork);
    network.begin(wifi_hung);

    // RECHNEN's levels were renumbered when counting went and times and
    // divide came: the level chosen before keeps its meaning. Counting to
    // ten goes to plus to ten, the nearest there is now.
    {
        Settings &cfg = settings.get();
        if (cfg.math_levels_v2 == 0) {
            constexpr uint8_t kOldToNew[6] = {0, 0, 1, 2, 3, 6};
            cfg.math_level = cfg.math_level < 6 ? kOldToNew[cfg.math_level] : 0;
            cfg.math_levels_v2 = 1;
            settings.save();
        }
    }

    // The kitchen timer starts where it was last set.
    const uint16_t saved = settings.get().timer_seconds;
    timer.set(saved == kTimerUnset       ? KitchenTimer::kDefaultSeconds
              : saved == kTimerStopwatch ? 0
                                         : saved);

    current_ = ModeId::kClock;
    mode(current_).enter();

    now_ms_ = to_ms_since_boot(get_absolute_time());
    last_input_ms_ = now_ms_;
    if (BootGuard::watchdog_restart()) {
        // Back from a hang, perhaps in the middle of the night: quietly, and
        // with the lights out again if they were.
        printf("boot: starting quietly after the watchdog\n");
        note_event(BoxEvent::kWatchdog, static_cast<uint8_t>(BootGuard::died_in()));
        if (BootGuard::was_dark()) lights_out(true);
    } else {
        toast("Die ISS-Box", "Hallo!", 1600);
        sounds.play(Sound::kStartup);
    }

    // A box that has never been told a network walks its owner through
    // setting one up, as soon as it has said hello.
    wizard_pending_ = !settings.wifi_configured() && hw.wifi.radio_ok() && network.enabled();
}

void App::toast(const char *line0, const char *line1, uint32_t ms) {
    strncpy(toast_[0], line0 ? line0 : "", sizeof(toast_[0]) - 1);
    toast_[0][sizeof(toast_[0]) - 1] = '\0';
    strncpy(toast_[1], line1 ? line1 : "", sizeof(toast_[1]) - 1);
    toast_[1][sizeof(toast_[1]) - 1] = '\0';
    toast_until_ms_ = to_ms_since_boot(get_absolute_time()) + ms;
}

bool App::toast_showing() const { return now_ms_ < toast_until_ms_; }

void App::save_settings_soon() {
    save_pending_ = true;
    save_due_ms_ = now_ms_ + kSaveSoonMs;
}

// --- lights out ------------------------------------------------------------------

void App::lights_out(bool quiet) {
    if (dark_) return;
    night_ = false;
    night_forced_ = false;

    // Whatever was half done is dropped, as it is when nobody has touched the
    // box for five minutes: a game or a measurement should not carry on
    // unseen, and nobody should wake up inside a menu.
    Mode &m = mode(current_);
    if (m.busy()) m.cancel();
    toast_until_ms_ = 0;
    banner_until_ms_ = 0;

    // In the morning it wakes to the clock, not to whatever was in front at
    // bedtime — a disco with its music on, say.
    if (current_ != ModeId::kClock) go(ModeId::kClock);

    sounds.stop();
    if (!quiet) sounds.play(Sound::kNight);
    input.ignore_press();
    dark_ = true;
    BootGuard::remember_dark(true);
    dark_since_ms_ = now_ms_;
    peek_until_ms_ = 0;
    printf("dark: lights out\n");
}

void App::wake_up(bool quiet) {
    if (!dark_) return;
    dark_ = false;
    BootGuard::remember_dark(false);
    peek_until_ms_ = 0;
    input.ignore_press();  // the press that woke the box does nothing else
    last_input_ms_ = now_ms_;
    if (!quiet) sounds.play(Sound::kWake);
    printf("dark: lights on\n");
}

// The countdown shown while the big button is being held towards lights out,
// so that whoever is holding it knows to keep going — or to let go.
void App::draw_night_cue() {
    const uint32_t held = input.button_held_ms();
    if (held < kNightCueMs || mode(current_).busy()) return;

    const uint32_t total = InputReader::kButtonLongMs - kNightCueMs;
    const uint32_t left_ms = held >= InputReader::kButtonLongMs ? 0 : InputReader::kButtonLongMs - held;

    screen.cursor(-1, 0);
    screen.center(0, "Gute Nacht ...");
    char line[24];
    snprintf(line, sizeof(line), "Licht aus in %lu", static_cast<unsigned long>((left_ms + 999) / 1000));
    screen.center(1, line);

    // The ring runs out with it, like a fuse burning back to twelve o'clock.
    ring.clear();
    ring.arc(0.0f, static_cast<float>(Ring::kCount) * static_cast<float>(left_ms) / static_cast<float>(total),
             {0.0f, 0.10f, 0.34f});
    ring_external_ = false;
}

// The four dots under the digits as a bar counting the peek down: all four
// lit at first, then one going out each second, from the right, until the
// last goes and the display with it.
void App::draw_peek_dots() {
    const uint32_t left_ms = peek_until_ms_ - now_ms_;
    const int      lit = static_cast<int>((left_ms + 999) / 1000);
    for (int i = 0; i < Digits::kDigits; i++) digits.dot(i, i < lit);
}

// While the big button is held in the dark, the ring fills up over the five
// seconds it takes to bring the box back, in the faintest red there is — the
// way the blue arc counts down to lights out, but the other way round.
void App::draw_wake_cue() {
    const uint32_t held = input.button_held_ms();
    if (held == 0) return;
    const uint32_t full = InputReader::kButtonLongMs;
    const int      lit = static_cast<int>(static_cast<uint64_t>(held >= full ? full : held) *
                                          Ring::kCount / full);
    for (int i = 0; i < lit; i++) ring.set(i, kFaintRed);
}

// --- the night clock ----------------------------------------------------------------

bool App::night_hours() const {
    if (!time.valid()) return false;
    const Settings &cfg = settings.get();
    if (static_cast<NightMode>(cfg.night_mode) != NightMode::kAuto) return false;
    return in_night_hours(time.local_now().hour, cfg.night_from_hour, cfg.night_to_hour);
}

bool App::iss_has_the_box() const { return iss_took_over_ || (iss_was_active_ && iss_announced_); }

bool App::sleep_light_on() { return current_ == ModeId::kSleep && mode(current_).busy(); }

void App::enter_night(bool forced) {
    if (night_ || dark_) return;
    night_ = true;
    night_forced_ = forced;
    toast_until_ms_ = 0;
    banner_until_ms_ = 0;
    // Waking it shows the clock, whatever was in front at bedtime.
    if (current_ != ModeId::kClock) go(ModeId::kClock);
    printf("night: the night clock is on\n");
}

void App::leave_night(bool woken) {
    if (!night_) return;
    night_ = false;
    night_forced_ = false;
    if (woken) {
        last_input_ms_ = now_ms_;  // a minute's grace before it comes back
        input.ignore_press();
    }
    printf("night: %s\n", woken ? "woken" : "the night clock is off");
}

// Comes on after a minute untouched in the night hours, and goes off when
// they end. Never in the middle of something: a game, a menu, a pass.
void App::update_night() {
    // Lights out lasts a night at most: ten hours on, the box comes back by
    // itself, without a sound in case somebody is still asleep.
    if (dark_ && now_ms_ - dark_since_ms_ >= kDarkMaxMs) {
        printf("dark: ten hours are up\n");
        wake_up(true);
    }

    const bool hours = night_hours();
    if (night_) {
        if (!hours && !night_forced_) leave_night(false);
        return;
    }
    if (!hours || dark_ || ringing_ != Ringing::kNone || iss_has_the_box()) return;
    Mode &m = mode(current_);
    if (m.busy() || m.realtime() || toast_showing()) return;
    if (now_ms_ - last_input_ms_ < kNightIdleMs) return;
    enter_night();
}

// Everything dark but the time on the digits, with the colon blinking once a
// second, as on the Sevensegment clock. With `night_dim_` above 1 the digits
// are update_night_frames()'s instead.
void App::draw_night() {
    screen.clear();
    screen.backlight(0, 0, 0);
    ring.clear();
    if (night_dim_ > 1) return;
    digits.colour(kNightRed);
    if (time.valid()) {
        const LocalTime t = time.local_now();
        digits.clock(t.hour, t.minute, t.second % 2 == 0);
    } else {
        digits.text("----");
    }
}

void App::set_night_dim(int n) {
    night_dim_ = n < 1 ? 1 : (n > kNightDimMax ? kNightDimMax : n);
}

// Keeps the timer-driven night frames going while the night clock or a peek
// in the dark is showing: one frame per turn, each lighting the segments of
// that turn. They are worked out again only when the minute or `night_dim_`
// changes; in between the timer sends them on its own.
void App::update_night_frames() {
    int key = -1;
    if (time.valid()) {
        const LocalTime t = time.local_now();
        key = t.hour * 60 + t.minute;
    }
    drivers::NeoPixels &pixels = hw.digit_pixels;
    if (pixels.frames_running() && key == frames_key_ && night_dim_ == frames_dim_) return;

    digits.colour(kNightRed);
    if (key >= 0) {
        digits.clock(key / 60, key % 60, true);  // no blinking colon in the dark
    } else {
        digits.text("----");
    }
    uint8_t full[board::DIGIT_PIXELS][3];
    digits.frame(full);

    // Neighbouring segments are in different turns, so the light moves
    // evenly over the whole display rather than in blocks.
    for (int turn = 0; turn < night_dim_; turn++) {
        for (uint i = 0; i < board::DIGIT_PIXELS; i++) {
            const bool mine = static_cast<int>(i) % night_dim_ == turn;
            night_frames_[turn][i] = mine ? pixels.encode(full[i][0], full[i][1], full[i][2]) : 0;
        }
    }

    // The frames are read in place, so a new minute needs no restart; a new
    // number of turns does.
    if (!pixels.frames_running() || night_dim_ != frames_dim_) {
        pixels.start_frames(&night_frames_[0][0], static_cast<uint>(night_dim_), kNightFrameUs);
    }
    frames_key_ = key;
    frames_dim_ = night_dim_;
}

void App::stop_night_frames() {
    if (!hw.digit_pixels.frames_running()) return;
    hw.digit_pixels.stop_frames();
    digits.invalidate();  // the LEDs hold the timer's last frame: send ours again
}

// --- odds and ends ---------------------------------------------------------------------

void App::orbit_frame(uint32_t now_ms) {
    orbit.draw(now_ms);
    ring.invalidate();
    ring_external_ = true;
}

bool App::waking_hours() const {
    if (!time.valid()) return true;
    const LocalTime t = time.local_now();
    return t.hour >= kWakingFromHour && t.hour < kWakingUntilHour;
}

void App::format_until(char *out, size_t len, uint32_t seconds) {
    const unsigned long s = seconds;
    if (s >= 2 * 86400ul) {
        snprintf(out, len, "%luT %luh", s / 86400ul, (s % 86400ul) / 3600ul);
    } else if (s >= 3600ul) {
        snprintf(out, len, "%luh %02lumin", s / 3600ul, (s % 3600ul) / 60ul);
    } else if (s >= 60ul) {
        snprintf(out, len, "%lumin %02lus", s / 60ul, s % 60ul);
    } else {
        snprintf(out, len, "%lu s", s);
    }
}

void App::go(ModeId id) {
    if (id == current_ || id >= ModeId::kCount) return;
    mode(current_).leave();
    current_ = id;
    mode(current_).enter();
}

void App::switch_mode(int direction) {
    const int n = static_cast<int>(ModeId::kCount);
    const int next = ((static_cast<int>(current_) + (direction > 0 ? 1 : -1)) % n + n) % n;
    go(static_cast<ModeId>(next));
    banner_until_ms_ = now_ms_ + kBannerMs;
    toast_until_ms_ = 0;  // a toast from the mode just left has nothing to say here
    sounds.play(Sound::kMode);
}

void App::start_setup_wizard() {
    go(ModeId::kSetup);
    static_cast<SetupMode &>(mode(ModeId::kSetup)).start_wizard();
}

void App::clear_records() {
    Settings &cfg = settings.get();
    cfg.game_best = 0;
    cfg.pups_best = 0;
    cfg.math_stars = 0;
    static_cast<MathMode &>(mode(ModeId::kMath)).forget_stars();
    settings.save();
}

// --- air -----------------------------------------------------------------------

void App::poll_air() {
    if (air_.sensor && hw.scd.poll()) {
        air_.valid = true;
        air_.co2_ppm = hw.scd.co2_ppm();
        air_.temperature_c = hw.scd.temperature_c();
        air_.humidity_pct = hw.scd.humidity_pct();
    }
    if (fake_co2_ != 0) {
        // A reading typed at the console stands in for the sensor.
        if (!air_.valid) {
            air_.temperature_c = 21.0f;
            air_.humidity_pct = 45.0f;
        }
        air_.sensor = true;
        air_.valid = true;
        air_.co2_ppm = fake_co2_;
    }

    if (now_ms_ - last_air_check_ms_ < kAirCheckMs) return;
    last_air_check_ms_ = now_ms_;
    if (!air_.valid) return;

    if (air_.co2_ppm >= kCo2WarnPpm) {
        if (stuffy_samples_ < kStuffySamples) stuffy_samples_++;
    } else {
        stuffy_samples_ = 0;
    }

    if (air_.stuffy && air_.co2_ppm < kCo2ClearPpm) {
        air_.stuffy = false;
        printf("air: fresh again, %u ppm\n", air_.co2_ppm);
    } else if (!air_.stuffy && stuffy_samples_ >= kStuffySamples) {
        air_.stuffy = true;
        air_.stuffy_since_ms = now_ms_;
        printf("air: stuffy, %u ppm\n", air_.co2_ppm);
    }

    // Stale air is shown, never sounded: the clock's ring fills with red
    // (ClockMode), at any hour the clock is lit. No chime — it could be the
    // middle of the night.
}

// --- gas -----------------------------------------------------------------------------

bool App::gas_learning() const { return now_ms_ < kGasWarmUpMs && gas_fake_ <= 0.0f; }

void App::poll_gas() {
    if (gas_last_ms_ != 0 && now_ms_ - gas_last_ms_ < kGasCheckMs) return;
    float dt = gas_last_ms_ == 0 ? 0.0f : static_cast<float>(now_ms_ - gas_last_ms_) / 1000.0f;
    if (dt > 5.0f) dt = 5.0f;
    gas_last_ms_ = now_ms_;

    const float v = hw.gas.latest_volts();
    if (!gas_ref_ready_) {
        gas_ref_ = v;
        gas_ref_ready_ = true;
    }
    const bool  learning = now_ms_ < kGasWarmUpMs;
    const float tau = learning ? kGasWarmUpTauS : (v < gas_ref_ ? kGasFallTauS : kGasRiseTauS);
    gas_ref_ += (dt / tau) * (v - gas_ref_);

    const float ref = gas_ref_ > kGasMinReferenceV ? gas_ref_ : kGasMinReferenceV;
    bool        high_now;
    if (gas_fake_ > 0.0f) {
        gas_ratio_ = gas_fake_;
        high_now = gas_fake_ >= kGasHighRatio;
    } else {
        gas_ratio_ = v / ref;
        high_now = gas_ratio_ >= kGasHighRatio && v - ref >= kGasMinExcessV;
    }

    if (!gas_high_ && high_now) {
        gas_high_ = true;
        gas_high_since_ms_ = now_ms_;
        printf("gas: high, %.2f x the reference\n", static_cast<double>(gas_ratio_));
    } else if (gas_high_ && gas_ratio_ < kGasClearRatio) {
        gas_high_ = false;
        gas_alarmed_ = false;  // the next time is a new episode
        printf("gas: back to normal\n");
    }

    if (gas_learning() || (settings.get().flags & kFlagGasAlarmOff) != 0) return;
    if (!gas_high_ || ringing_ != Ringing::kNone) return;
    if (now_ms_ - gas_high_since_ms_ < kGasAlarmAfterMs) return;
    if (gas_alarmed_ && static_cast<int32_t>(now_ms_ - gas_quiet_until_ms_) < 0) return;
    gas_alarmed_ = true;
    gas_quiet_until_ms_ = now_ms_ + kGasRepeatMs;
    ring_now(Ringing::kGas);
}

// --- network news ----------------------------------------------------------------

void App::poll_net_events() {
    if (network.take_connected() && !announced_wifi_) {
        announced_wifi_ = true;
        // Said once after switching on, so it is clear the network is there.
        // The settings screen has its own, louder, "it worked".
        if (current_ != ModeId::kSetup && !night_ && !dark_) {
            toast("WLAN verbunden", hw.wifi.ssid(), 2000);
        }
    }
    if (network.take_time_synced() && time_asked_) {
        time_asked_ = false;
        sounds.play(Sound::kSaved);
        const LocalTime t = time.local_now();
        char            line[24];
        snprintf(line, sizeof(line), "Es ist %02d:%02d", t.hour, t.minute);
        toast("Uhr gestellt", line, 2500);
    } else if (time_asked_ && now_ms_ - time_asked_ms_ > kTimeAskMs) {
        // Two tries at least have gone unanswered.
        time_asked_ = false;
        sounds.play(Sound::kError);
        toast("Keine Antwort", "vom Zeitserver", 2500);
    }
    network.take_elements_updated();
}

bool App::fetch_time_now() {
    if (!network.enabled()) return false;
    if (network.daily()) {
        // The radio is asleep: the day's sync wakes it, joins and asks.
        if (!settings.wifi_configured()) return false;
        network.sync_now();
    } else {
        if (!wifi().up()) return false;
        network.sync_time_now();
    }
    time_asked_ = true;
    time_asked_ms_ = now_ms_;
    printf("time: asking a time server now\n");
    return true;
}

// --- the alarm clock and the timer ------------------------------------------------

void App::poll_alarm_clock() {
    const Settings &cfg = settings.get();
    if (!cfg.alarm_on || !time.valid() || ringing_ != Ringing::kNone) return;

    const LocalTime t = time.local_now();
    const int       minute_of_day = t.hour * 60 + t.minute;
    if (t.hour != cfg.alarm_hour || t.minute != cfg.alarm_minute) {
        alarm_fired_minute_ = -1;
        return;
    }
    // Only in the first seconds of the minute, so setting the alarm to the
    // minute it already is does not set it off there and then.
    if (alarm_fired_minute_ == minute_of_day || t.second >= 10) return;
    alarm_fired_minute_ = minute_of_day;
    ring_now(Ringing::kAlarm);
}

void App::poll_timer() {
    // A timer that runs out while something else rings waits its turn: it
    // stays at nought until the button has stopped the first.
    if (ringing_ != Ringing::kNone) return;
    if (timer.take_finished(now_ms_)) ring_now(Ringing::kTimer);
}

bool App::birthday_today() const {
    const Settings &cfg = settings.get();
    if (cfg.birthday_day == 0 || !time.valid()) return false;
    const LocalTime t = time.local_now();
    return t.day == cfg.birthday_day && t.month == cfg.birthday_month;
}

void App::note_event(BoxEvent what, uint8_t detail) {
    Settings &cfg = settings.get();
    cfg.last_event = static_cast<uint8_t>(what);
    cfg.last_event_detail = detail;
    cfg.last_event_time = time.valid() ? time.now() : 0;
    settings.save();
}

void App::ring_now(Ringing what) {
    if (what == Ringing::kNone) return;
    // These ring through the dark and through the night clock, and bring the
    // lights back with them: an alarm clock that stayed silent because it
    // had been told to be dark would be worse than no alarm clock.
    if (dark_) printf("dark: lights on, for the %s\n", ringing_name(what));
    note_event(what == Ringing::kAlarm   ? BoxEvent::kAlarm
               : what == Ringing::kTimer ? BoxEvent::kTimer
                                         : BoxEvent::kGas,
               0);
    dark_ = false;
    night_ = false;
    night_forced_ = false;
    ringing_ = what;
    ring_started_ms_ = now_ms_;
    // Decided once, so the song and the lights agree even if midnight comes
    // while it rings.
    ring_birthday_ = what == Ringing::kAlarm && birthday_today();
    sounds.stop();
    printf("%s: ringing%s\n", ringing_name(what), ring_birthday_ ? ", with the birthday song" : "");
}

void App::stop_ringing() {
    const Ringing what = ringing_;
    ringing_ = Ringing::kNone;
    last_input_ms_ = now_ms_;
    sounds.stop();
    sounds.play(Sound::kAlarmOff);
    printf("%s: stopped\n", ringing_name(what));

    switch (what) {
        case Ringing::kAlarm:
            if (ring_birthday_) {
                toast("Alles Gute zum", "Geburtstag!", 5000);
            } else if (time.valid()) {
                const LocalTime t = time.local_now();
                char            line[24];
                snprintf(line, sizeof(line), "Es ist %02d:%02d", t.hour, t.minute);
                toast("Guten Morgen!", line, 3000);
            }
            break;
        case Ringing::kTimer:
            toast("Timer", "ist abgelaufen", 2500);
            break;
        case Ringing::kGas:
            // It may sound again if the gas is still there in ten minutes.
            gas_quiet_until_ms_ = now_ms_ + kGasRepeatMs;
            toast("Bitte lüften!", "Gas-Alarm aus", 3500);
            break;
        default:
            break;
    }
}

void App::draw_ringing(uint32_t now_ms) {
    const uint32_t elapsed = now_ms - ring_started_ms_;
    const bool     beat = (elapsed / 350) % 2 == 0;
    screen.cursor(-1, 0);
    ring.clear();

    switch (ringing_) {
        case Ringing::kTimer: {
            screen.line(0, "  Zeit ist um!");
            screen.line(1, "  Knopf = aus");
            screen.backlight(beat ? 80 : 20, 255, beat ? 120 : 40, false);
            digits.colour({40, 255, 80});
            if (beat) {
                digits.pair(0, 0, true);
            } else {
                digits.clear();
            }
            // Green and white chasing round, quickly.
            for (int i = 0; i < Ring::kCount; i++) {
                const bool on = ((i + static_cast<int>(elapsed / 80)) % 4) < 2;
                ring.set(i, on ? Rgb{0.10f, 0.85f, 0.25f} : Rgb{0.30f, 0.30f, 0.30f});
            }
            break;
        }

        case Ringing::kGas: {
            screen.line(0, "  Gas-Alarm!");
            screen.line(1, (elapsed / 2000) % 2 == 0 ? "Fenster öffnen!" : "  Knopf = aus");
            screen.backlight(255, beat ? 60 : 0, 0, false);
            digits.colour({255, 40, 0});
            if (beat) {
                digits.text("GAS");
            } else {
                digits.clear();
            }
            // A turning beacon: a bright orange sweep over a dim red ring.
            ring.fill({0.30f, 0.0f, 0.0f});
            const float sweep = static_cast<float>(elapsed % 900) / 900.0f * Ring::kCount;
            ring.dot(sweep, {1.0f, 0.45f, 0.0f});
            ring.dot(sweep - 1.0f, {0.6f, 0.15f, 0.0f});
            ring.dot(sweep + 12.0f, {1.0f, 0.45f, 0.0f});
            ring.dot(sweep + 11.0f, {0.6f, 0.15f, 0.0f});
            break;
        }

        case Ringing::kAlarm:
            if (ring_birthday_) {
                // A party: the ring a turning rainbow, the time on the digits
                // changing colour with every beat, the LCD flashing along.
                screen.line(0, " Alles Gute zum");
                screen.line(1, (elapsed / 2500) % 2 == 0 ? "  Geburtstag!" : "  Knopf = aus");
                screen.backlight(beat ? 255 : 90, beat ? 255 : 90, beat ? 255 : 90, false);
                digits.colour(to_colour(hsv(static_cast<float>((elapsed / 350) * 47 % 360), 1.0f, 1.0f)));
                if (time.valid()) {
                    const LocalTime t = time.local_now();
                    digits.clock(t.hour, t.minute, beat);
                }
                const float turn = static_cast<float>(elapsed % 3000) / 3000.0f * 360.0f;
                for (int i = 0; i < Ring::kCount; i++) {
                    ring.set(i, hsv(turn + static_cast<float>(i) * (360.0f / Ring::kCount), 1.0f, 0.55f));
                }
                break;
            }
            [[fallthrough]];

        default: {
            screen.line(0, SYM_BELL " Guten Morgen!");
            screen.line(1, "  Knopf = aus");
            screen.backlight(255, beat ? 150 : 60, 0, false);
            digits.colour(kAmber);
            if (time.valid() && beat) {
                const LocalTime t = time.local_now();
                digits.clock(t.hour, t.minute, true);
            } else {
                digits.clear();
            }
            // A sunrise: the whole ring glowing warm, a bright sun going round it.
            const float glow = 0.30f + 0.12f * sinf(static_cast<float>(elapsed % 1885u) / 300.0f);
            ring.fill({glow, glow * 0.45f, 0.0f});
            const float sun = static_cast<float>(elapsed % 2400) / 100.0f;
            ring.dot(sun, {1.0f, 0.85f, 0.30f});
            ring.dot(sun - 1.0f, {0.60f, 0.40f, 0.05f});
            break;
        }
    }
}

// --- the ISS -----------------------------------------------------------------------

bool App::iss_alert_allowed(const astro::Pass &pass) const {
    switch (static_cast<IssAlert>(settings.get().iss_alert)) {
        case IssAlert::kOff:
            return false;
        case IssAlert::kChosen:
            return iss.armed();
        case IssAlert::kDaytime: {
            if (iss.armed()) return true;  // asked for by name: any hour
            const LocalTime t = time.local(pass.start);
            return t.hour >= kWakingFromHour && t.hour < kWakingUntilHour;
        }
    }
    return false;
}

void App::poll_iss_events() {
    if (!time.valid()) return;
    const uint32_t now = time.now();

    // Every announcement brings the box out of the night clock first, so
    // that what it says can be seen.
    auto announce = [&](Sound s) {
        if (night_) leave_night(true);
        sounds.play(s);
    };

    // A pass that was up has finished. Checked first, and against a time
    // remembered when it started, because by now the tracker's target has
    // already moved on to the next pass.
    if (iss_was_active_ && now > iss_active_end_) {
        iss_was_active_ = false;
        if (iss_announced_ && !dark_) {
            announce(Sound::kIssBye);
            toast("Tschüss ISS!", "Bis zum nächsten", 3500);
        }
        if (iss_took_over_) {
            iss_took_over_ = false;
            if (current_ == ModeId::kIss) go(iss_return_to_);
        }
    }

    const astro::Pass *p = iss.target();
    if (p == nullptr) return;

    if (p->start != iss_pass_start_) {
        iss_pass_start_ = p->start;
        iss_said_minute_ = iss_said_now_ = iss_announced_ = false;
        iss_last_beep_s_ = -1;
        // A pass first seen with less than ten minutes to go — the box was
        // only just switched on, or this is the demo — skips "in ten minutes".
        iss_said_soon_ = now + static_cast<uint32_t>(kIssSoonS) > p->start;
    }

    const int32_t until = static_cast<int32_t>(p->start - now);  // negative once it is up
    const bool    active = now >= p->start && now <= p->end;
    // With the lights out the box says nothing about a pass, not even one
    // that was asked for by name: dark means dark until the button says
    // otherwise. The ten-minute warning that passes in the dark is not
    // caught up on afterwards, when it would no longer be true.
    const bool allowed = !dark_ && (iss.demo() || iss_alert_allowed(*p));
    if (dark_ && until <= kIssSoonS) iss_said_soon_ = true;

    // Bringing the ISS mode to the front. Not while somebody is in the middle
    // of the settings: losing a half-typed WiFi password to a pass would be
    // a poor trade.
    auto take_over = [&]() {
        if (current_ == ModeId::kSetup && mode(current_).busy()) return;
        if (current_ != ModeId::kIss) {
            iss_return_to_ = current_;
            iss_took_over_ = true;
            go(ModeId::kIss);
        }
        static_cast<IssMode &>(mode(ModeId::kIss)).show_countdown();
    };

    if (allowed && ringing_ == Ringing::kNone) {
        if (!iss_said_soon_ && until <= kIssSoonS && until > kIssMinuteS) {
            iss_said_soon_ = true;
            announce(Sound::kIssSoon);
            toast(SYM_ISS " ISS kommt", "in 10 Minuten!", 4500);
        }
        if (!iss_said_minute_ && until <= kIssMinuteS && until > 0) {
            iss_said_minute_ = true;
            announce(Sound::kIssMinute);
            take_over();
        }
        if (until <= kIssBeepsS && until > 0 && until != iss_last_beep_s_) {
            iss_last_beep_s_ = until;
            announce(until <= 3 ? Sound::kIssBeepHigh : Sound::kIssBeep);
        }
        if (!iss_said_now_ && active) {
            iss_said_now_ = true;
            iss_announced_ = true;
            announce(Sound::kIssAlarm);
            take_over();
        }
    }

    if (active) {
        iss_was_active_ = true;
        iss_active_end_ = p->end;
    }
}

// --- the loop ------------------------------------------------------------------------

void App::mark(LoopStep s) {
    const uint64_t now = time_us_64();
    if (step_ != LoopStep::kNone && now - step_started_us_ > kSlowStepUs) {
        printf("loop: %s took %lu ms\n", BootGuard::name(step_),
               static_cast<unsigned long>((now - step_started_us_) / 1000));
    }
    step_ = s;
    step_started_us_ = now;
    BootGuard::loop_step(s);
}

void App::run_once() {
    now_ms_ = to_ms_since_boot(get_absolute_time());
    Mode *m = &mode(current_);

    mark(LoopStep::kInput);
    Input in = input.read();

    mark(LoopStep::kSounds);
    sounds.update();
    mark(LoopStep::kGas);
    hw.gas.update();
    mark(LoopStep::kWifi);
    hw.wifi.poll();
    mark(LoopStep::kNetwork);
    network.hold_awake(m->wants_radio());
    network.set_in_use(now_ms_ - last_input_ms_ < kSyncQuietMs);
    network.poll();
    mark(LoopStep::kTime);
    time.poll();
    mark(LoopStep::kAir);
    poll_air();
    mark(LoopStep::kAlarms);
    poll_gas();
    poll_net_events();
    poll_alarm_clock();
    poll_timer();
    poll_iss_events();
    m = &mode(current_);  // an ISS announcement may have changed the mode

    // The pass search and the live position are the only heavy sums in the
    // box. They wait while the game is running, where a few milliseconds late
    // is the difference between a hit and a miss.
    mark(LoopStep::kIss);
    iss.poll(!m->realtime());
    mark(LoopStep::kSky);
    if (!m->realtime()) sky.update(time, settings.get(), now_ms_);
    mark(LoopStep::kControls);

    if (wizard_pending_ && !toast_showing() && !dark_ && !night_) {
        wizard_pending_ = false;
        start_setup_wizard();
        m = &mode(current_);
    }

    // A setting that asked to be saved "soon". Not during the game, where
    // the tenth of a second it takes would cost a hit.
    if (save_pending_ && static_cast<int32_t>(now_ms_ - save_due_ms_) >= 0 && !m->realtime()) {
        save_pending_ = false;
        settings.save();
    }

    // --- controls ------------------------------------------------------------
    if (in.any()) last_input_ms_ = now_ms_;

    if (ringing_ != Ringing::kNone) {
        // Anything at all stops it, and does nothing else — the rest of a
        // press of the big button included.
        if (in.click || in.hold || in.button) {
            stop_ringing();
            input.ignore_press();
        }
        in = Input{};
    } else if (dark_) {
        // Lights out. The big button has two answers here. Pressed, it shows
        // the time in the faint night red for four seconds — a look at the
        // clock without lighting the room — counted from when it is let go,
        // so that a five-second hold does not go dark on the way. Held for
        // the five seconds, it brings the box back. The knob does nothing.
        if (in.button_long) {
            wake_up();
        } else if (in.button || input.button_held_ms() > 0) {
            peek_until_ms_ = now_ms_ + kPeekMs;
        }
        in = Input{};
    } else if (night_) {
        // The night clock. Holding the big button for the five seconds puts
        // it out altogether, without the whole box lighting up on the way;
        // anything else wakes the box, and does nothing more.
        if (in.button_long) {
            leave_night(false);
            lights_out();
        } else if (in.turn != 0 || in.click || in.hold || in.button_release) {
            leave_night(true);
        }
        in = Input{};
    } else if (in.button_long && !m->busy()) {
        // Only from the top of a mode. In the middle of a game, a
        // measurement or a password, a button held down is part of that.
        lights_out();
        in = Input{};
    } else if (toast_showing() && in.any()) {
        toast_until_ms_ = 0;  // seen; get out of the way
    }

    if (!dark_ && !night_) {
        if (!m->busy() && in.turn != 0) {
            switch_mode(in.turn);
            in.turn = 0;
            m = &mode(current_);
        }
        // A press of the big button that goes down while a mode is in the
        // middle of something belongs to that something, whole: it is acted
        // on at once, and nothing more comes of it — no tap when it is let
        // go, to be mistaken for a fresh instruction by whatever screen it
        // led back to, and no lights out however long it is held.
        if (in.button && m->busy()) {
            in.button_tap = false;
            in.button_release = false;
            input.ignore_press();
        }
        m->handle(in);
        m = &mode(current_);  // a mode may hand over to another (the demo does)
        m->tick(now_ms_);

        if (m->busy() && now_ms_ - last_input_ms_ > kIdleCancelMs) {
            m->cancel();
            last_input_ms_ = now_ms_;
        }
    }

    mark(LoopStep::kNight);
    update_night();
    m = &mode(current_);  // the night clock goes back to UHR

    if (ringing_ != Ringing::kNone) {
        const uint32_t max = ringing_ == Ringing::kAlarm   ? kAlarmMaxMs
                             : ringing_ == Ringing::kTimer ? kTimerMaxMs
                                                           : kGasMaxMs;
        if (now_ms_ - ring_started_ms_ > max) {
            stop_ringing();
        } else if (!sounds.playing()) {
            // Again, until somebody comes.
            switch (ringing_) {
                case Ringing::kAlarm:
                    sounds.play_ringtone(ring_birthday_ ? Sounds::birthday_ringtone()
                                                        : settings.get().alarm_tone);
                    break;
                case Ringing::kTimer: sounds.play(Sound::kTimerDone); break;
                default:              sounds.play(Sound::kGasAlarm); break;
            }
        }
    }

    // --- drawing ---------------------------------------------------------------
    mark(LoopStep::kDraw);
    if (m->realtime() || now_ms_ - last_frame_ms_ >= kFrameMs) {
        last_frame_ms_ = now_ms_;
        ring_external_ = false;
        ring.set_dim(255);  // full every frame; UHR may dim it again

        screen.cursor(-1, 0);
        const bool normal = ringing_ == Ringing::kNone && !dark_ && !night_;
        if (ringing_ != Ringing::kNone) {
            // Whatever rings has the whole box to itself until it is stopped.
            draw_ringing(now_ms_);
        } else if (dark_ && static_cast<int32_t>(now_ms_ - peek_until_ms_) < 0) {
            draw_night();  // a peek at the time
            draw_peek_dots();
            draw_wake_cue();
        } else if (dark_) {
            // Nothing lit and nothing written. The frame is still sent like
            // any other, so a pixel that a glitch lit goes out again.
            screen.clear();
            screen.backlight(0, 0, 0);
            ring.clear();
            digits.clear();
            draw_wake_cue();
        } else if (night_) {
            draw_night();
        } else {
            const Colour bl = m->backlight();
            screen.backlight(bl.r, bl.g, bl.b);
            m->draw(now_ms_);
        }

        if (normal && now_ms_ < banner_until_ms_) {
            // The name of the mode just arrived at, and where it sits among
            // the others: a dot for each, spaced out if they fit.
            screen.cursor(-1, 0);
            screen.center(0, m->title());
            constexpr int kModes = static_cast<int>(ModeId::kCount);
            constexpr bool kSpaced = 2 * kModes - 1 <= Screen::kCols;
            char dots[2 * kModes + 1];
            int  n = 0;
            for (int i = 0; i < kModes; i++) {
                if (kSpaced && i > 0) dots[n++] = ' ';
                dots[n++] = i == static_cast<int>(current_) ? 'o' : '.';
            }
            dots[n] = '\0';
            screen.center(1, dots);
        }
        if (normal && toast_showing()) {
            screen.cursor(-1, 0);
            screen.center(0, toast_[0]);
            screen.center(1, toast_[1]);
        }
        if (normal) draw_night_cue();

        const bool refresh = now_ms_ - last_refresh_ms_ >= kRefreshMs;
        if (refresh) last_refresh_ms_ = now_ms_;
        if (!ring_external_) ring.show(refresh);
        digits.show(refresh);
    }

    mark(LoopStep::kLcd);
    screen.flush();
    screen.poll();

    // --- the button's lamp -------------------------------------------------------
    mark(LoopStep::kLamp);
    const int lamp = m->lamp();
    if (ringing_ != Ringing::kNone) {
        hw.button.set_lamp_brightness(((now_ms_ - ring_started_ms_) / 250) % 2 == 0 ? 255 : 0);
    } else if (dark_ || night_) {
        hw.button.set_lamp_brightness(0);
    } else if (lamp >= 0) {
        hw.button.set_lamp_brightness(static_cast<uint8_t>(lamp > 255 ? 255 : lamp));
    } else {
        // Otherwise as chosen under Einstellungen > Knopflicht.
        switch (static_cast<ButtonLamp>(settings.get().button_lamp)) {
            case ButtonLamp::kSteady: hw.button.set_lamp_brightness(kLampSteady); break;
            case ButtonLamp::kOff:    hw.button.set_lamp_brightness(0); break;
            case ButtonLamp::kWhenUsed:
                if (now_ms_ - last_input_ms_ < kLampIdleMs) {
                    hw.button.breathe_lamp();
                } else {
                    hw.button.set_lamp_brightness(0);
                }
                break;
            default:                  hw.button.breathe_lamp(); break;
        }
    }

    mark(LoopStep::kDraw);
    if (ringing_ == Ringing::kNone && (night_ || peeking()) && night_dim_ > 1) {
        update_night_frames();
    } else {
        stop_night_frames();
    }

    mark(LoopStep::kConsole);  // what main.cpp does next
    BootGuard::feed();
}

void App::dump_display() {
    char row0[80], row1[80], seg[16], ringbar[Ring::kCount + 1];
    screen.row_text(0, row0, sizeof(row0));
    screen.row_text(1, row1, sizeof(row1));
    digits.describe(seg, sizeof(seg));
    ring.describe(ringbar);
    printf("  +----------------+\n  |%s|   digits [%s]\n  |%s|   ring   [%s]%s\n  +----------------+\n",
           row0, seg, row1, ringbar, ring_external_ ? " (orbit animation)" : "");
    const char *state = ringing_ == Ringing::kAlarm   ? "  ALARM RINGING"
                        : ringing_ == Ringing::kTimer ? "  TIMER RINGING"
                        : ringing_ == Ringing::kGas   ? "  GAS ALARM"
                        : dark_                       ? "  LIGHTS OUT"
                        : night_                      ? "  NIGHT CLOCK"
                                                      : "";
    printf("  mode %s%s%s\n", mode(current_).title(), mode(current_).busy() ? " (busy)" : "", state);
}

}  // namespace app
