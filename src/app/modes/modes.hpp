// The thirteen modes. Each is one file in this directory; see app.hpp for how
// they fit together and what the knob and the button mean.

#pragma once

#include <cstdint>

#include "app/app.hpp"
#include "app/clock_themes.hpp"
#include "app/jokes.hpp"
#include "app/math_problems.hpp"
#include "app/widgets.hpp"

namespace app {

// --- ring pictures, shared ---------------------------------------------------
// Pictures more than one mode puts on the ring: UHR can show any of them in
// place of its hands. In app/modes/ring_faces.cpp.

// The Moon as it looks from here: an arc as long as the part that is lit, on
// the right while it grows and on the left as it wanes.
void moon_ring(Ring &ring, const astro::MoonPhase &m);

// The phase's German name, sixteen columns at most: "zunehm. Sichel".
const char *moon_phase_name(const astro::MoonPhase &m);

// The colour of a CO2 reading: green, yellow from about 800 ppm, orange, red.
Rgb co2_colour(float ppm);

// CO2 as an arc in that colour, the whole ring 2000 ppm, breathing slowly
// when the air is good and faster as it gets worse.
void co2_ring(Ring &ring, uint16_t ppm, int level, uint32_t now_ms);

// A compass with the station on it: twelve o'clock north (in red), a pixel
// every fifteen degrees, deep blue under the horizon and whiter the higher.
void compass_ring(Ring &ring, const astro::Look &look, bool pulsing, uint32_t now_ms);

// --- UHR ---------------------------------------------------------------------
// The home screen. Digits: the time, the hours in one colour and the minutes
// in another, and the seconds as a dot stepping to and fro along the bottom
// of them, one dot a second. Ring: one of six faces, chosen with the knob —
// the clock's hands, a sundial, the Moon, the air, warmth and humidity, or
// where the ISS is. LCD: the date, and underneath what the ring is showing,
// with anything urgent (a timer, the air) in between.
//   Button       the next set of colours; see app/clock_themes.hpp
//   Knob press   the next face for the ring; remembered
// (ClockFace is in app/clock_themes.hpp, where the console can see it.)
class ClockMode final : public Mode {
public:
    using Mode::Mode;
    const char *title() const override { return "UHR"; }
    Colour      backlight() const override;  // follows the ring's face
    void        handle(const Input &in) override;
    void        draw(uint32_t now_ms) override;

    // Puts the time on the digits in the chosen colours, or dashes if the
    // time is not known. The app also calls this once at start-up, before
    // the loop runs, with the colon held on.
    void draw_digits(uint32_t now_ms, bool steady_colon = false);

private:
    // The bottom line's choices, worked out each frame: the face's own lines
    // and anything urgent, taken in turn.
    static constexpr int kInfoMax = 10;
    using Info = char[48];
    void face_info(Info *info, int &n, uint32_t now_ms);
    void clock_info(Info *info, int &n, uint32_t now_ms);

    void draw_hands(const LocalTime &t, uint32_t ms, uint32_t now_ms);
    void draw_sundial(const LocalTime &t);
    void draw_warmth(uint32_t now_ms);

    ClockLook look_;  // this frame's colours; a member because it is too big for the stack
};

// --- ISS ---------------------------------------------------------------------
// The countdown to the next visible pass; a list of the coming ones to choose
// from; and, while the station is up, a compass on the ring pointing at it.
//   Knob press   the list of passes — press again on one to be called for it
//   Button       where the station is right now, anywhere over the world
class IssMode final : public Mode {
public:
    using Mode::Mode;
    const char *title() const override { return "ISS"; }
    Colour      backlight() const override { return {60, 120, 255}; }
    void        enter() override;
    bool        busy() const override { return view_ != View::kCountdown; }
    void        handle(const Input &in) override;
    void        draw(uint32_t now_ms) override;
    void        cancel() override { view_ = View::kCountdown; }

    // Jumps straight to the countdown, whatever was showing.
    void show_countdown() { view_ = View::kCountdown; }

private:
    enum class View { kCountdown, kList, kWhere };

    void draw_countdown(uint32_t now_ms);
    void draw_list();
    void draw_where();
    void draw_compass(const astro::Look &look, bool pulsing, uint32_t now_ms);
    bool stale() const;
    void draw_stale();
    void pass_lines(const astro::Pass &pass, char marker, char *line0, char *line1) const;

    View view_ = View::kCountdown;
    int  list_index_ = 0;  // -1 is "automatic", 0.. are passes
};

// --- HIMMEL ------------------------------------------------------------------
// The sky over home. First the Moon: drawn on the ring the way it looks
// tonight — lit on the right while it grows, on the left as it wanes — with
// the days until it is full. Then the Sun: sunrise and sunset, and the ring as
// a 24-hour dial with noon at the top, the daylight in yellow and the night in
// blue, and a white mark for now.
//   Button / knob press   the Moon, then the Sun
class SkyMode final : public Mode {
public:
    using Mode::Mode;
    const char *title() const override { return "HIMMEL"; }
    Colour      backlight() const override;
    void        handle(const Input &in) override;
    void        draw(uint32_t now_ms) override;

private:
    void draw_moon(uint32_t now_ms);
    void draw_sun(uint32_t now_ms);

    int page_ = 0;  // 0 the Moon, 1 the Sun
};

// --- LUFT --------------------------------------------------------------------
// CO2 as an arc round the ring, green through yellow to red, with the number
// on the digits and temperature and humidity on the LCD.
//   Button / knob press   digits show ppm, then degrees, then humidity
class AirMode final : public Mode {
public:
    using Mode::Mode;
    const char *title() const override { return "LUFT"; }
    Colour      backlight() const override;
    void        handle(const Input &in) override;
    void        draw(uint32_t now_ms) override;

private:
    int show_ = 0;  // 0 ppm, 1 temperature, 2 humidity
};

// --- PUPS --------------------------------------------------------------------
// The Pups-o-Meter. A countdown, five seconds of sniffing with a Geiger
// counter's click, then a mark out of 99 and a verdict.
//   Button   measure
class PupsMode final : public Mode {
public:
    using Mode::Mode;
    const char *title() const override { return "PUPS"; }
    Colour      backlight() const override { return {150, 255, 40}; }
    void        enter() override;
    void        leave() override;
    bool        busy() const override { return state_ != State::kIdle; }
    int         lamp() const override;
    void        handle(const Input &in) override;
    void        tick(uint32_t now_ms) override;
    void        draw(uint32_t now_ms) override;
    void        cancel() override;

private:
    enum class State { kIdle, kCountdown, kMeasuring, kResult };

    void finish(uint32_t now_ms);

    State    state_ = State::kIdle;
    uint32_t state_since_ms_ = 0;
    int      beeps_done_ = 0;
    float    peak_excess_ = 0.0f;
    int      score_ = 0;
    bool     record_ = false;
    uint32_t next_click_ms_ = 0;
};

// --- SPIEL -------------------------------------------------------------------
// A light runs round the ring. Hit the button as it passes twelve o'clock and
// it speeds up; miss three times and the game is over.
//   Button       start, and hit
//   Knob press   give up
class GameMode final : public Mode {
public:
    using Mode::Mode;
    const char *title() const override { return "SPIEL"; }
    Colour      backlight() const override { return {255, 40, 200}; }
    void        enter() override;
    bool        busy() const override { return state_ != State::kIdle; }
    bool        realtime() const override { return state_ == State::kPlaying; }
    int         lamp() const override;
    void        handle(const Input &in) override;
    void        tick(uint32_t now_ms) override;
    void        draw(uint32_t now_ms) override;
    void        cancel() override;

private:
    enum class State { kIdle, kPlaying, kOver };

    void start();
    void end_game();
    void lose_life(const char *why);

    State    state_ = State::kIdle;
    uint32_t state_since_ms_ = 0;

    int      position_ = 0;          // where the runner is, 0 at twelve o'clock
    uint64_t step_us_ = 0;           // time per pixel
    uint64_t last_step_us_ = 0;      // when it arrived where it is
    int      score_ = 0;
    int      lives_ = 0;
    int      idle_laps_ = 0;         // laps since the button was last pressed
    bool     can_hit_ = true;        // false until the runner has left the target
    bool     record_ = false;

    uint64_t    flash_until_us_ = 0;
    bool        flash_good_ = false;
    bool        flash_perfect_ = false;
    const char *message_ = "";
};

// --- RECHNEN -----------------------------------------------------------------
// Sums, ten to a round: plus, minus, times and share-outs. The LCD writes one
// down and the knob turns the answer up on the digits; the ring keeps the
// answer to itself until it is given, then shows it as dots. Right the first
// time is a star; wrong says "too many" or "too few"; wrong twice and the box
// counts it out itself. Seven levels, from plus to ten to all four kinds to
// twenty; see app/math_problems.hpp.
//   Button       start a round; in a round, that is the answer
//   Knob press   choose the level; in a round, also the answer
//   Knob hold    stop
class MathMode final : public Mode {
public:
    using Mode::Mode;
    const char *title() const override { return "RECHNEN"; }
    Colour      backlight() const override { return {255, 220, 40}; }
    void        leave() override;
    bool        busy() const override { return state_ != State::kIdle; }
    void        handle(const Input &in) override;
    void        tick(uint32_t now_ms) override;
    void        draw(uint32_t now_ms) override;
    void        cancel() override;

    // The records are being cleared: the stars of a round under way count
    // as added already, so none of them come back when it ends.
    void forget_stars() { stars_banked_ = stars_; }

private:
    enum class State { kIdle, kChoose, kAsk, kRight, kReveal, kDone };

    int  level() const;
    void enter_state(State s);
    void start_round();
    void ask();
    void submit();
    void next();
    void stop();
    void bank_stars();
    void say(const char *message, uint32_t ms = 2000);

    int  counted_out(uint32_t now_ms) const;  // how far the box has counted, revealing
    bool can_go_on(uint32_t now_ms) const;    // whether a press moves on from the answer
    bool press_hint(uint32_t now_ms) const;   // time to say so on the LCD
    void problem_text(char *out, size_t len, int shown_answer, bool blink_off) const;
    void marks_text(char *out, size_t len) const;
    void draw_dots(uint32_t now_ms, int counted, bool answered);
    Rgb  answer_colour(uint32_t now_ms, int k) const;  // a dot once answered
    void draw_idle_dots(uint32_t now_ms, int n);

    State    state_ = State::kIdle;
    uint32_t state_since_ms_ = 0;
    int      choice_ = 0;  // the level the menu is on

    maths::Problem problem_{};
    maths::Problem round_[maths::kRound] = {};  // this round's sums so far
    uint32_t       asked_ms_ = 0;
    uint32_t       rng_ = 0;
    int            index_ = 0;   // which sum of the round, from 0
    int            answer_ = 0;  // as turned up so far; 0 is none yet
    int            tries_ = 0;   // wrong answers to this sum
    int            counted_ticked_ = 0;  // the last number the count-out ticked for

    // Each sum's result: kNotYet, or how it went.
    static constexpr uint8_t kMarkNotYet = 0, kMarkShown = 1, kMarkSecond = 2, kMarkFirst = 3;
    uint8_t marks_[maths::kRound] = {};
    int     stars_ = 0;         // this round's stars
    int     stars_banked_ = 0;  // ...of which already added to the saved total

    const char *message_ = "";
    uint32_t    message_until_ms_ = 0;
    uint32_t    wrong_until_ms_ = 0;  // the digits are red until then
};

// --- WITZE -------------------------------------------------------------------
// Jokes and riddles, in German, for children: a question, and on a press the
// answer, to a drummer's ba-dum-tss and the ring laughing. Shuffled, so that
// all of them come round before any comes again. Longer ones move up a line
// every few seconds; see app/jokes.hpp.
//   Button / knob press   a joke; then the answer; then the next joke
//   Knob turn             back and forth through a long one's lines
//   Knob hold             stop
class JokeMode final : public Mode {
public:
    using Mode::Mode;
    const char *title() const override { return "WITZE"; }
    Colour      backlight() const override { return {180, 90, 255}; }
    bool        busy() const override { return state_ != State::kIdle; }
    void        handle(const Input &in) override;
    void        tick(uint32_t now_ms) override;
    void        draw(uint32_t now_ms) override;
    void        cancel() override { state_ = State::kIdle; }

private:
    enum class State { kIdle, kQuestion, kAnswer };

    void next_joke();
    void show(State part);
    int  last_top() const { return line_count_ > 2 ? line_count_ - 2 : 0; }

    State    state_ = State::kIdle;
    uint32_t since_ms_ = 0;     // when this part came up
    uint32_t scrolled_ms_ = 0;  // when its lines last moved
    int      joke_ = 0;
    char     lines_[jokes::kMaxLines][jokes::kLineBytes] = {};
    int      line_count_ = 0;
    int      top_ = 0;  // the line at the top of the screen

    uint8_t order_[jokes::kMaxJokes] = {};
    int     next_ = 0;  // where in order_ the next joke is
    bool    shuffled_ = false;
};

// --- WECKER ------------------------------------------------------------------
// One alarm, every day, with a choice of ringtones.
//   Button       on / off
//   Knob press   set it: hours, press, minutes, press, the ringtone (each one
//                plays as the knob reaches it), press
class AlarmMode final : public Mode {
public:
    using Mode::Mode;
    const char *title() const override { return "WECKER"; }
    Colour      backlight() const override { return {255, 100, 20}; }
    bool        busy() const override { return field_ != Field::kNone; }
    void        handle(const Input &in) override;
    void        draw(uint32_t now_ms) override;
    void        cancel() override { field_ = Field::kNone; }

private:
    enum class Field { kNone, kHour, kMinute, kTone };

    Field field_ = Field::kNone;
    int   hour_ = 7, minute_ = 0, tone_ = 0;  // the values being edited
};

// --- TIMER -------------------------------------------------------------------
// The kitchen timer. It keeps running while the knob is turned to anything
// else, and rings wherever the box is when it runs out. Set to 0:00 it is a
// stopwatch instead, and counts up.
//   Button       start, pause, carry on
//   Knob press   set the time: minutes, press, seconds, press
//   Knob hold    back to the start
class TimerMode final : public Mode {
public:
    using Mode::Mode;
    const char *title() const override { return "TIMER"; }
    Colour      backlight() const override { return {90, 255, 180}; }
    bool        busy() const override { return field_ != Field::kNone; }
    void        handle(const Input &in) override;
    void        draw(uint32_t now_ms) override;
    void        cancel() override { field_ = Field::kNone; }

private:
    enum class Field { kNone, kMinutes, kSeconds };

    Field field_ = Field::kNone;
    int   minutes_ = 5, seconds_ = 0;  // the values being edited
};

// --- SCHLAFLICHT -------------------------------------------------------------
// A light to fall asleep by. The ring fills slowly from the bottom and empties
// again — four seconds in, five out — for breathing along with, and grows
// dimmer the whole time, until at the end it has gone out and the box is dark
// until the big button is pressed. Warm colours only, and nothing else lit.
//   Button       start; while it runs, stop
//   Knob press   how long: 5, 10, 15, 20 or 30 minutes
//   Knob hold    stop
class SleepMode final : public Mode {
public:
    using Mode::Mode;
    const char *title() const override { return "SCHLAFLICHT"; }
    Colour      backlight() const override;
    bool        busy() const override { return running_; }
    int         lamp() const override { return running_ ? 0 : -1; }
    void        handle(const Input &in) override;
    void        tick(uint32_t now_ms) override;
    void        draw(uint32_t now_ms) override;
    // Nobody touching anything is the whole idea, so being left alone does
    // not stop it.
    void        cancel() override {}

private:
    bool     running_ = false;
    uint32_t started_ms_ = 0;
    int      minutes_ = 10;
};

// --- DISCO -------------------------------------------------------------------
// A light show on the ring and the digits that goes on for as long as the
// mode is in front: ten shows, each running until the button moves it on, the
// last of them one that makes itself up and is never the same twice. With the
// sound on, each has its own beat on the buzzer.
//   Button       the next show
//   Knob press   sound on / off
class DiscoMode final : public Mode {
public:
    using Mode::Mode;
    const char *title() const override { return "DISCO"; }
    Colour      backlight() const override;
    void        enter() override;
    int         lamp() const override;
    void        handle(const Input &in) override;
    void        tick(uint32_t now_ms) override;
    void        draw(uint32_t now_ms) override;

private:
    void next_show(uint32_t now_ms);
    bool sound_on() const;

    int      show_ = 0;
    uint32_t show_started_ms_ = 0;
    int32_t  last_step_ = -1;
};

// --- EINSTELLUNGEN -----------------------------------------------------------
// WiFi, location, time zone, how the box announces the ISS, the volume, the
// ring's orientation, setting the clock by hand, a demonstration pass, and a
// page of facts about the box.
//   Knob press   open the menu, then choose
//   Button / hold   back
class SetupMode final : public Mode {
public:
    using Mode::Mode;
    const char *title() const override { return "EINSTELLUNGEN"; }
    Colour      backlight() const override { return {220, 220, 220}; }
    void        enter() override;
    bool        busy() const override { return state_ != State::kTop; }
    bool        wants_radio() const override;
    void        handle(const Input &in) override;
    void        tick(uint32_t now_ms) override;
    void        draw(uint32_t now_ms) override;
    void        cancel() override;

    // First-run: go straight to choosing a network, and on to the location
    // once that has worked.
    void start_wizard();

private:
    enum class State {
        kTop,
        kMenu,
        kWifiScan,
        kWifiList,
        kWifiPassword,
        kWifiConnecting,
        kWifiDone,
        kWifiFailed,
        kPlaceList,
        kLatitude,
        kLongitude,
        kZoneOffset,
        kZoneRule,
        kNightOnOff,
        kNightFrom,
        kNightTo,
        kRingTop,
        kRingDirection,
        kClockHow,
        kClockSet,
        kBirthdayDay,
        kBirthdayMonth,
        kInfo,
    };

    void open_menu();
    void activate(int item);
    void start_wifi_scan();
    void begin_scan();
    void wifi_list_select();
    void wifi_connect();
    void leave_wifi(bool restore);
    void place_select();
    void save_location(float lat, float lon, int alt_m, const char *name);
    void save_night();
    void save_birthday();
    void start_clock_by_hand();
    void menu_value(int item, char *out, size_t len) const;
    int  wifi_list_count() const;

    State    state_ = State::kTop;
    uint32_t state_since_ms_ = 0;
    bool     wizard_ = false;
    bool     scan_started_ = false;  // false while the radio is still waking

    int menu_index_ = 0;
    int list_index_ = 0;

    // WiFi.
    TextEntry entry_;
    char      ssid_[33] = {};
    char      password_[65] = {};
    bool      ssid_secured_ = true;

    // Coordinates, in hundredths of a degree, and whether the whole degrees
    // or the hundredths are being turned.
    int  lat_centi_ = 0, lon_centi_ = 0;
    bool fine_ = false;

    // Time zone.
    int zone_min_ = 60;
    int zone_rule_ = 1;

    // The night clock: whether it comes on, and from when until when.
    bool night_on_ = true;
    int  night_from_ = 23;
    int  night_to_ = 6;

    // Ring orientation.
    int  ring_offset_ = 0;
    bool ring_reversed_ = false;

    // Setting the clock: from the internet, or by hand — day, month, year,
    // hour, minute.
    bool clock_by_hand_ = false;
    int  clock_[5] = {1, 1, 2026, 12, 0};
    int clock_field_ = 0;

    // The birthday: day 0 is nobody's.
    int birthday_day_ = 0;
    int birthday_month_ = 1;

    int info_page_ = 0;
};

}  // namespace app
