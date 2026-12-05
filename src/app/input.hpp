// What the person did this time round the loop.
//
// Two controls, and a deliberate split between them:
//
//   The knob navigates. Turning moves, a press chooses, and holding it down
//   goes back — the one gesture that works from anywhere.
//
//   The big button acts. It is the thing a five-year-old hits, so in every
//   mode it does that mode's one obvious thing: start the game, measure the
//   pups, stop the alarm.
//
// The knob's press is reported when it is let go, so that a press and a hold
// can be told apart. The button's is reported the instant it goes down,
// together with the time it did, because the reaction game is scored on that.
//
// The button says three more things after that. Let go again soon, it was a
// tap — which is what the modes listen for where acting on the way down would
// be wrong, because the same press may turn out to be the long one. Kept
// down, it is a hold. And kept down for five seconds, it is the long hold
// that puts the lights out, which belongs to the box and not to any mode.

#pragma once

#include <cstdint>

#include "drivers/button.hpp"
#include "drivers/rotary_encoder.hpp"

namespace app {

struct Input {
    int  turn = 0;            // detents, clockwise positive
    bool click = false;       // knob pressed and released
    bool hold = false;        // knob held down
    bool button = false;      // big button went down
    bool button_tap = false;  // ...and came up again before it counted as held
    bool button_hold = false; // ...or stayed down a second and a half
    bool button_long = false; // ...and was still down after five seconds
    bool button_release = false;  // came up, however long it was down
    uint64_t button_time_us = 0;  // when it went down

    bool any() const {
        return turn != 0 || click || hold || button || button_tap || button_hold || button_long ||
               button_release;
    }
};

class InputReader {
public:
    // How long the big button has to stay down to count as held, and how
    // long for the long hold.
    static constexpr uint32_t kButtonHoldMs = 1500;
    static constexpr uint32_t kButtonLongMs = 5000;

    InputReader(drivers::RotaryEncoder &encoder, drivers::Button &button)
        : encoder_(encoder), button_(button) {}

    // Polls both controls and returns what happened since the last call.
    Input read();

    // Adds an event as if it had come from the hardware — the serial console
    // uses this, so the menus can be driven without touching the box.
    void inject(const Input &in);

    // The press of the big button now in progress has been used up — it woke
    // the box, or stopped the alarm — and nothing more is to come of it: no
    // tap when it is let go, no hold however long it stays down.
    void ignore_press() { button_spent_ = true; }

    // How long the big button has been down, or 0 if it is up or its press
    // has been used up.
    uint32_t button_held_ms() const;

    // How many detents a turn should count for, given how fast the knob is
    // being spun. Lets a long range be crossed in a flick and still be set to
    // the exact value with slow clicks.
    int accelerated(int turn);

private:
    drivers::RotaryEncoder &encoder_;
    drivers::Button        &button_;

    bool     knob_down_ = false;
    bool     knob_hold_fired_ = false;
    uint32_t knob_down_ms_ = 0;

    bool     button_down_ = false;
    bool     button_spent_ = false;
    bool     button_hold_fired_ = false;
    bool     button_long_fired_ = false;
    uint32_t button_down_ms_ = 0;
    uint32_t last_read_ms_ = 0;

    uint32_t last_turn_ms_ = 0;
    float    turn_rate_ = 0.0f;  // smoothed detents per second

    Input pending_;
};

}  // namespace app
