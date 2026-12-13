// The box itself: everything that is not a driver.
//
// App owns the services the modes share — the screen, the ring, the digits,
// the sounds, the clock, the ISS tracker, the network, the kitchen timer — and
// runs the one main loop that feeds them all. On top of that sit thirteen
// modes, of which exactly one is in front at a time:
//
//   UHR      the clock, and a summary of everything else
//   ISS      the countdown to the next pass, the list to pick one from, and
//            the compass while it is overhead
//   HIMMEL   tonight's Moon, and sunrise and sunset
//   LUFT     CO2, temperature and humidity
//   PUPS     the Pups-o-Meter
//   SPIEL    the reaction game on the ring
//   RECHNEN  sums to twenty, with dots on the ring to count
//   WITZE    jokes and riddles
//   DISCO    a light show on the ring and the digits, with a beat if wanted
//   WECKER   the alarm clock
//   TIMER    the kitchen timer, which is a stopwatch when set to nought
//   SCHLAFLICHT   a slow light to breathe along with, fading out
//   EINSTELLUNGEN   WiFi, location, and the rest
//
// Turning the knob walks between modes. Pressing it goes into whatever the
// mode has underneath (the pass list, the alarm time, the settings menu), and
// from then on the knob belongs to that screen until it is left — by finishing,
// or by holding the knob down, which is "back" everywhere.
//
// A few things cut across every mode and so live here rather than in one: the
// alarm clock going off, the kitchen timer running out, the gas sensor reading
// high for minutes on end, the ISS arriving, and the air going stale. Whatever
// the box is doing, those interrupt it.
//
// And two things dim all of it. In the night hours — 23:00 to 06:00 unless
// they have been set otherwise — once nobody has touched the box for a minute,
// it shows only the time, very faintly in red on the digits, until somebody
// touches something: the night clock. And holding the big button down for
// five seconds puts the lights out altogether — the ring, the digits, the LCD
// and the button's own lamp. A short press then shows the time in that same
// faint red for four seconds, the four dots counting them down; holding it
// for five seconds again brings the box back, and so do ten hours. In the dark the box keeps the time and keeps
// tracking the station, but it makes no announcements; only the alarm clock,
// the kitchen timer and the gas alarm still ring, and they bring the lights
// back with them.

#pragma once

#include <cstdint>

#include "app/boot_guard.hpp"
#include "app/digits.hpp"
#include "app/input.hpp"
#include "app/iss_tracker.hpp"
#include "app/kitchen_timer.hpp"
#include "app/net_tasks.hpp"
#include "app/ring.hpp"
#include "app/screen.hpp"
#include "app/settings.hpp"
#include "app/sky_info.hpp"
#include "app/sounds.hpp"
#include "app/timekeeper.hpp"
#include "drivers/button.hpp"
#include "drivers/buzzer.hpp"
#include "drivers/ds3231.hpp"
#include "drivers/gas_sensor.hpp"
#include "drivers/lcd1602_rgb.hpp"
#include "drivers/neopixels.hpp"
#include "drivers/rotary_encoder.hpp"
#include "drivers/scd4x.hpp"
#include "effects/ring_orbit.hpp"
#include "net/wifi.hpp"

namespace app {

// The parts, built and initialised by main.cpp and handed over.
struct Hardware {
    drivers::Lcd1602Rgb    &lcd;
    drivers::NeoPixels     &ring_pixels;
    drivers::NeoPixels     &digit_pixels;
    drivers::RotaryEncoder &encoder;
    drivers::Button        &button;
    drivers::Buzzer        &buzzer;
    drivers::GasSensor     &gas;
    drivers::Scd4x         &scd;
    drivers::Ds3231        &rtc;
    net::Wifi              &wifi;
};

// In the order the knob reaches them.
enum class ModeId : uint8_t {
    kClock,
    kIss,
    kSky,
    kAir,
    kPups,
    kGame,
    kMath,
    kJoke,
    kDisco,
    kAlarm,
    kTimer,
    kSleep,
    kSetup,
    kCount,
};

// What is ringing, if anything. Each has the whole box to itself until a
// button stops it or it gives up.
enum class Ringing : uint8_t { kNone, kAlarm, kTimer, kGas };

// The latest word from the CO2 sensor.
struct Air {
    bool     sensor = false;  // one is fitted and answering
    bool     valid = false;   // and has produced a reading
    uint16_t co2_ppm = 0;
    float    temperature_c = 0.0f;
    float    humidity_pct = 0.0f;
    bool     stuffy = false;  // above the warning level, with hysteresis
    uint32_t stuffy_since_ms = 0;  // when it last turned stale: the airing reminder keeps time from it

    // 0 fresh, 1 good, 2 air it soon, 3 air it now. The German guidance for
    // rooms people live and work in (Umweltbundesamt; ASR A3.6) calls under
    // 1000 ppm fine and says a room should be aired from 1000; air outdoors
    // is about 420. So "air it now" starts at 1000, and the step before it at
    // 800, where the usual CO2 traffic lights turn yellow.
    int level() const {
        if (!valid) return 0;
        return co2_ppm < 600 ? 0 : co2_ppm < 800 ? 1 : co2_ppm < 1000 ? 2 : 3;
    }
};

class App;

class Mode {
public:
    explicit Mode(App &app) : app_(app) {}

    // Shown for a moment when the knob lands on this mode.
    virtual const char *title() const = 0;

    // The LCD backlight while this mode is in front.
    virtual Colour backlight() const = 0;

    virtual void enter() {}
    virtual void leave() {}

    // True while the mode is in a sub-screen or in the middle of something.
    // The knob then stays with the mode instead of switching to the next.
    virtual bool busy() const { return false; }

    // True while timing matters more than anything else (the game). The app
    // then redraws on every pass of the loop and pauses background work.
    virtual bool realtime() const { return false; }

    // True while the mode needs the WiFi radio awake: Einstellungen, while it
    // looks for a network or joins one. With the WiFi on once a day the radio
    // otherwise sleeps, and waking it holds the box up for most of a second —
    // so it is woken for what needs it, not for walking past.
    virtual bool wants_radio() const { return false; }

    // Brightness for the big button's lamp, 0-255, or negative to let it
    // breathe as it does when idle.
    virtual int lamp() const { return -1; }

    virtual void handle(const Input &in) = 0;

    // Runs every pass of the loop, for anything that follows the clock
    // rather than a control.
    virtual void tick(uint32_t now_ms) { (void)now_ms; }

    // Draws the LCD, the ring and the digits. Called at frame rate.
    virtual void draw(uint32_t now_ms) = 0;

    // Nobody has touched anything for a while: drop back to the top level.
    virtual void cancel() {}

protected:
    // The modes are built once and never destroyed, and nothing ever deletes
    // one through this base class — so the destructor is neither public nor
    // virtual, which also spares registering exit handlers at start-up for
    // objects that have nothing to tear down.
    ~Mode() = default;

    App &app_;
};

class App {
public:
    explicit App(const Hardware &hw);

    // Start-up comes in two halves so that the display is alive within a
    // tenth of a second of the plug going in. begin_display() loads the
    // settings and puts a greeting on the LCD and the time on the digits —
    // the DS3231 already knows it. Then main.cpp brings up the slow parts
    // (the radio takes a second or two), and begin() starts everything else.
    void begin_display();
    void begin(bool co2_sensor_present);

    // One pass of the main loop. Never blocks for more than a few
    // milliseconds, except while saving settings.
    void run_once();

    // --- shared by the modes -------------------------------------------------
    Hardware           hw;
    Screen             screen;
    Ring               ring;
    Digits             digits;
    Sounds             sounds;
    InputReader        input;
    SettingsStore      settings;
    Timekeeper         time;
    IssTracker         iss;
    NetTasks           network;
    effects::RingOrbit orbit;
    KitchenTimer       timer;
    SkyInfo            sky;

    net::Wifi         &wifi() { return hw.wifi; }

    // How bright the big button's lamp is right now, 0-255; for the console.
    uint8_t button_lamp_level() const { return hw.button.lamp_brightness(); }

    // "Uhr stellen > aus dem Internet": asks a time server now, and says on
    // the LCD when the answer has set the clock. False, asking nothing, when
    // the WiFi is off or not connected.
    bool fetch_time_now();
    const Air         &air() const { return air_; }
    drivers::GasSensor &gas() { return hw.gas; }

    // Hands the ring to the idle "orbit" animation for this frame. It draws
    // straight to the pixels, so the usual ring buffer is skipped.
    void orbit_frame(uint32_t now_ms);

    // True between seven in the morning and nine at night, or when the time
    // is not known. Outside that, the box may show things but not sound them:
    // a bedroom with the door shut passes the CO2 limit most nights, and that
    // is not a reason to wake anybody.
    bool waking_hours() const;

    // A two-line message that takes over the LCD for a moment.
    void toast(const char *line0, const char *line1, uint32_t ms = 2500);
    bool toast_showing() const;

    // Lights out, and on again. See the top of this file. `quiet` leaves out
    // the little tune: for the sleep light going out by itself, and for the
    // lights coming back after ten hours.
    void lights_out(bool quiet = false);

    // Writes down what the box just did of its own accord; see
    // Settings::last_event.
    void note_event(BoxEvent what, uint8_t detail);
    void wake_up(bool quiet = false);
    bool dark() const { return dark_; }
    bool peeking() const { return dark_ && static_cast<int32_t>(now_ms_ - peek_until_ms_) < 0; }

    // How much dimmer than the LEDs' lowest step the night digits are: each
    // segment is lit one frame in this many. 1, the default, is the lowest
    // step itself and steady; anything above flickers.
    void set_night_dim(int n);
    int  night_dim() const { return night_dim_; }

    // The night clock. It comes and goes by itself; these are for the
    // console, to see it without waiting for the night.
    void enter_night(bool forced = false);
    void leave_night(bool woken);
    bool night() const { return night_; }

    // Saves the settings in a few seconds' time, or a few seconds after the
    // last call if there are several. For a setting that is changed by
    // pressing something over and over, where saving on every press would
    // stop the box for a tenth of a second each time.
    void save_settings_soon();

    void   go(ModeId id);
    ModeId mode_id() const { return current_; }
    Mode  &mode(ModeId id) { return *modes_[static_cast<int>(id)]; }

    // Pushes the saved settings out to the parts that act on them. Call
    // after changing any.
    void apply_settings();

    // Starts the first-run walk through WiFi and location.
    void start_setup_wizard();

    // The game's and the Pups-o-Meter's best and RECHNEN's stars back to
    // nothing, for a fresh start once the grown-ups have had their go. The
    // level RECHNEN is set to stays: that is a choice, not a score.
    void clear_records();

    // Sets something ringing — the alarm clock, the timer or the gas alarm —
    // as if its moment had come. The console uses it for testing.
    void    ring_now(Ringing what);
    void    ring_alarm() { ring_now(Ringing::kAlarm); }
    Ringing ringing() const { return ringing_; }

    // Whether today is the birthday set under Einstellungen. An alarm then
    // plays the birthday song and throws a little party on the lights.
    bool birthday_today() const;

    // Overrides the CO2 reading (0 switches the override off). For testing
    // the warning without holding your breath.
    void fake_co2(uint16_t ppm) { fake_co2_ = ppm; }

    // The gas watch: the reading as a multiple of the reference it keeps,
    // the reference itself, and how long the reading has been high (0 if it
    // is not). fake_gas() stands in a multiple for the sensor; 0 stops it.
    float    gas_ratio() const { return gas_ratio_; }
    float    gas_reference() const { return gas_ref_; }
    uint32_t gas_high_ms() const { return gas_high_ ? now_ms_ - gas_high_since_ms_ : 0; }
    bool     gas_learning() const;
    void     fake_gas(float ratio) { gas_fake_ = ratio; }

    // Prints what is on the LCD, the digits and the ring to the console.
    void dump_display();

    // "5h 12min", "12min 05s", "45 s" — how long until something.
    static void format_until(char *out, size_t len, uint32_t seconds);

    uint32_t now_ms() const { return now_ms_; }

private:
    // Notes which part of the loop starts now, for the watchdog's report, and
    // says on the console if the part before it was slow.
    void mark(LoopStep s);

    void poll_air();
    void poll_gas();
    void poll_net_events();
    void poll_alarm_clock();
    void poll_timer();
    void poll_iss_events();
    void update_night();
    bool night_hours() const;
    bool iss_has_the_box() const;
    bool sleep_light_on();
    void stop_ringing();
    void draw_ringing(uint32_t now_ms);
    void draw_night();
    void update_night_frames();
    void stop_night_frames();
    void draw_night_cue();
    void draw_wake_cue();
    void draw_peek_dots();
    void switch_mode(int direction);
    bool iss_alert_allowed(const astro::Pass &pass) const;

    Mode  *modes_[static_cast<int>(ModeId::kCount)] = {};
    ModeId current_ = ModeId::kClock;
    bool   ring_external_ = false;   // this frame's ring was drawn by orbit_frame()
    bool   wizard_pending_ = false;
    bool   announced_wifi_ = false;
    bool     time_asked_ = false;   // fetch_time_now() is waiting for its answer
    uint32_t time_asked_ms_ = 0;
    bool   dark_ = false;            // lights out
    uint32_t dark_since_ms_ = 0;
    uint32_t peek_until_ms_ = 0;     // showing the time in the dark until then
    int      night_dim_ = 1;  // 1: steady at the lowest step; see app.cpp
    int      frames_key_ = -2;   // the minute the night frames were worked out for
    int      frames_dim_ = 0;
    uint32_t night_frames_[32][board::DIGIT_PIXELS] = {};  // kNightDimMax turns
    bool   night_ = false;           // the night clock
    bool   night_forced_ = false;    // ...started from the console, outside its hours

    bool     save_pending_ = false;
    uint32_t save_due_ms_ = 0;

    LoopStep step_ = LoopStep::kNone;
    uint64_t step_started_us_ = 0;

    uint32_t now_ms_ = 0;
    uint32_t last_frame_ms_ = 0;
    uint32_t last_input_ms_ = 0;
    uint32_t last_refresh_ms_ = 0;

    // Toast and mode banner.
    char     toast_[2][48] = {};
    uint32_t toast_until_ms_ = 0;
    uint32_t banner_until_ms_ = 0;

    // Air.
    Air      air_;
    uint16_t fake_co2_ = 0;
    uint32_t last_air_check_ms_ = 0;
    int      stuffy_samples_ = 0;

    // Gas.
    float    gas_ref_ = 0.0f;
    bool     gas_ref_ready_ = false;
    float    gas_ratio_ = 1.0f;
    float    gas_fake_ = 0.0f;
    uint32_t gas_last_ms_ = 0;
    bool     gas_high_ = false;
    uint32_t gas_high_since_ms_ = 0;
    bool     gas_alarmed_ = false;        // this episode has sounded already
    uint32_t gas_quiet_until_ms_ = 0;     // ...and may sound again from here

    // Whatever is ringing.
    Ringing  ringing_ = Ringing::kNone;
    uint32_t ring_started_ms_ = 0;
    bool     ring_birthday_ = false;    // the alarm ringing is the birthday one
    int      alarm_fired_minute_ = -1;  // minute of the day the alarm clock last went off

    // ISS announcements, each made once per pass.
    uint32_t iss_pass_start_ = 0;       // which pass the flags below refer to
    bool     iss_said_soon_ = false;
    bool     iss_said_minute_ = false;
    bool     iss_said_now_ = false;
    bool     iss_was_active_ = false;
    bool     iss_announced_ = false;    // this pass was sounded, so say goodbye too
    uint32_t iss_active_end_ = 0;
    int      iss_last_beep_s_ = -1;
    bool     iss_took_over_ = false;    // we switched to ISS mode ourselves
    ModeId   iss_return_to_ = ModeId::kClock;
};

}  // namespace app
