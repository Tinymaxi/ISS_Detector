#include "app/input.hpp"

#include "pico/stdlib.h"

namespace app {
namespace {

constexpr uint32_t kKnobHoldMs = 650;

}  // namespace

Input InputReader::read() {
    const uint32_t now = to_ms_since_boot(get_absolute_time());
    last_read_ms_ = now;

    encoder_.poll();
    button_.poll();

    Input in = pending_;
    pending_ = Input{};

    in.turn += encoder_.take_delta();
    encoder_.take_click();  // the driver's own press edge is not used; drain it

    // Knob: a click on release, unless it was held long enough to be a hold.
    const bool down = encoder_.is_pressed();
    if (down && !knob_down_) {
        knob_down_ms_ = now;
        knob_hold_fired_ = false;
    } else if (down && !knob_hold_fired_ && now - knob_down_ms_ >= kKnobHoldMs) {
        knob_hold_fired_ = true;
        in.hold = true;
    } else if (!down && knob_down_ && !knob_hold_fired_) {
        in.click = true;
    }
    knob_down_ = down;

    // The big button: down at once, then a tap, a hold or the long hold,
    // whichever the press turns out to be.
    if (button_.take_click()) {
        in.button = true;
        in.button_time_us = button_.press_time_us();
        button_down_ = true;
        button_spent_ = false;
        button_hold_fired_ = false;
        button_long_fired_ = false;
        button_down_ms_ = now;
    }
    if (button_down_ && !button_.is_pressed()) {
        button_down_ = false;
        if (!button_spent_) {
            in.button_release = true;
            if (!button_hold_fired_) in.button_tap = true;
        }
    } else if (button_down_ && !button_spent_) {
        const uint32_t held = now - button_down_ms_;
        if (!button_hold_fired_ && held >= kButtonHoldMs) {
            button_hold_fired_ = true;
            in.button_hold = true;
        }
        if (!button_long_fired_ && held >= kButtonLongMs) {
            button_long_fired_ = true;
            in.button_long = true;
        }
    }

    return in;
}

uint32_t InputReader::button_held_ms() const {
    return button_down_ && !button_spent_ ? last_read_ms_ - button_down_ms_ : 0;
}

void InputReader::inject(const Input &in) {
    pending_.turn += in.turn;
    pending_.click |= in.click;
    pending_.hold |= in.hold;
    pending_.button_tap |= in.button_tap;
    pending_.button_release |= in.button_release;
    pending_.button_hold |= in.button_hold;
    pending_.button_long |= in.button_long;
    if (in.button) {
        pending_.button = true;
        pending_.button_time_us = in.button_time_us ? in.button_time_us : time_us_64();
    }
}

int InputReader::accelerated(int turn) {
    if (turn == 0) return 0;
    const uint32_t now = to_ms_since_boot(get_absolute_time());
    const uint32_t gap = now - last_turn_ms_;
    last_turn_ms_ = now;

    // A pause resets the rate; otherwise it follows the knob with a little
    // smoothing so one quick pair of clicks does not jump the value.
    const int   steps = turn < 0 ? -turn : turn;
    const float instant = gap > 0 ? 1000.0f * static_cast<float>(steps) / static_cast<float>(gap)
                                  : 60.0f;
    turn_rate_ = gap > 300 ? 0.0f : 0.6f * turn_rate_ + 0.4f * instant;

    int factor = 1;
    if (turn_rate_ > 45.0f) {
        factor = 10;
    } else if (turn_rate_ > 28.0f) {
        factor = 5;
    } else if (turn_rate_ > 16.0f) {
        factor = 2;
    }
    return turn * factor;
}

}  // namespace app
