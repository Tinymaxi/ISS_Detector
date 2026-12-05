// The kitchen timer, and the stopwatch it becomes when set to nought.
//
// It belongs to the box rather than to the TIMER screen, so that it keeps
// running while the knob is turned to anything else, and rings wherever the
// box happens to be when it runs out — the way the alarm clock does.
//
// All of it runs on the millisecond counter since start-up, by differences,
// so the counter wrapping after seven weeks changes nothing.

#pragma once

#include <cstdint>

namespace app {

class KitchenTimer {
public:
    enum class State : uint8_t { kIdle, kRunning, kPaused };

    static constexpr uint32_t kMaxSeconds = 99 * 60 + 59;
    static constexpr uint32_t kDefaultSeconds = 5 * 60;

    // Seconds to count down from; 0 makes it a stopwatch. Only takes effect
    // while it is not running.
    void set(uint32_t seconds) {
        if (state_ == State::kIdle) set_s_ = seconds > kMaxSeconds ? kMaxSeconds : seconds;
    }
    uint32_t set_seconds() const { return set_s_; }
    bool     stopwatch() const { return set_s_ == 0; }

    State state() const { return state_; }
    bool  idle() const { return state_ == State::kIdle; }
    bool  running() const { return state_ == State::kRunning; }
    bool  paused() const { return state_ == State::kPaused; }

    // Starts it, or carries on after a pause.
    void start(uint32_t now_ms) {
        if (state_ == State::kRunning) return;
        started_ms_ = now_ms;
        state_ = State::kRunning;
    }

    void pause(uint32_t now_ms) {
        if (state_ != State::kRunning) return;
        banked_ms_ += now_ms - started_ms_;
        state_ = State::kPaused;
    }

    // Back to the start, ready to go again.
    void reset() {
        state_ = State::kIdle;
        banked_ms_ = 0;
    }

    uint32_t elapsed_ms(uint32_t now_ms) const {
        return banked_ms_ + (state_ == State::kRunning ? now_ms - started_ms_ : 0);
    }

    // What the display shows: the time left for a countdown, the time gone
    // for the stopwatch.
    uint32_t shown_ms(uint32_t now_ms) const {
        if (stopwatch()) return elapsed_ms(now_ms);
        const uint32_t total = set_s_ * 1000u;
        const uint32_t gone = elapsed_ms(now_ms);
        return gone >= total ? 0 : total - gone;
    }

    // How much of a countdown is left, from 1 down to 0.
    float left_fraction(uint32_t now_ms) const {
        if (stopwatch() || set_s_ == 0) return 1.0f;
        return static_cast<float>(shown_ms(now_ms)) / static_cast<float>(set_s_ * 1000u);
    }

    // True once, when a countdown has run out. It is then back at the start,
    // ready to be used again.
    bool take_finished(uint32_t now_ms) {
        if (state_ != State::kRunning || stopwatch()) return false;
        if (elapsed_ms(now_ms) < set_s_ * 1000u) return false;
        reset();
        return true;
    }

private:
    State    state_ = State::kIdle;
    uint32_t set_s_ = kDefaultSeconds;
    uint32_t started_ms_ = 0;
    uint32_t banked_ms_ = 0;
};

}  // namespace app
