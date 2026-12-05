#include <cstdio>

#include "app/modes/modes.hpp"

namespace app {
namespace {

constexpr Colour kMint{40, 255, 140};

// The ring as a kitchen timer's dial: once round is an hour.
constexpr float kDialSeconds = 3600.0f;

// How much is left, as a colour: green with plenty, through yellow, to red
// for the last fifth.
Rgb left_colour(float left) {
    constexpr Rgb kGreen{0.0f, 1.0f, 0.30f};
    constexpr Rgb kYellow{1.0f, 0.85f, 0.0f};
    constexpr Rgb kRed{1.0f, 0.05f, 0.0f};
    if (left > 0.5f) return mix(kYellow, kGreen, (left - 0.5f) / 0.5f);
    if (left > 0.2f) return mix(kRed, kYellow, (left - 0.2f) / 0.3f);
    return kRed;
}

// Minutes and seconds on the digits, or hours and minutes past a hundred
// minutes, which only the stopwatch can reach.
void show_time(Digits &digits, uint32_t seconds, bool colon) {
    if (seconds < 100u * 60u) {
        digits.pair(static_cast<int>(seconds / 60), static_cast<int>(seconds % 60), colon);
    } else {
        digits.clock(static_cast<int>(seconds / 3600), static_cast<int>((seconds / 60) % 60), colon);
    }
}

}  // namespace

void TimerMode::handle(const Input &in) {
    KitchenTimer  &t = app_.timer;
    Sounds        &sounds = app_.sounds;
    const uint32_t now = app_.now_ms();

    if (field_ == Field::kNone) {
        if (in.button_tap) {
            if (t.running()) {
                t.pause(now);
                sounds.play(Sound::kBack);
            } else {
                t.start(now);  // from the start, or carrying on after a pause
                sounds.play(Sound::kSelect);
            }
        } else if (in.hold && !t.idle()) {
            t.reset();
            sounds.play(Sound::kBack);
            app_.toast("Timer", "zurück auf Start", 1500);
        } else if (in.click) {
            if (t.running()) {
                // The knob does not stop a running timer; say what does.
                app_.toast("Timer läuft", "Knopf = Pause", 1800);
                return;
            }
            // Setting a new time starts from the beginning.
            t.reset();
            const uint32_t s = t.set_seconds();
            minutes_ = static_cast<int>(s / 60);
            seconds_ = static_cast<int>(s % 60);
            field_ = Field::kMinutes;
            sounds.play(Sound::kSelect);
        }
        return;
    }

    if (in.hold || in.button) {
        field_ = Field::kNone;  // give up, leaving the timer as it was
        sounds.play(Sound::kBack);
        return;
    }

    if (in.turn != 0) {
        if (field_ == Field::kMinutes) {
            minutes_ = clamp_add(minutes_, app_.input.accelerated(in.turn), 0, 99);
        } else {
            seconds_ = wrap_index(seconds_, in.turn, 60);
        }
        sounds.tick(in.turn);
    }

    if (in.click) {
        if (field_ == Field::kMinutes) {
            field_ = Field::kSeconds;
            sounds.play(Sound::kSelect);
            return;
        }
        const uint32_t s = static_cast<uint32_t>(minutes_ * 60 + seconds_);
        t.set(s);
        Settings &cfg = app_.settings.get();
        cfg.timer_seconds = s == 0 ? kTimerStopwatch : static_cast<uint16_t>(s);
        app_.save_settings_soon();
        field_ = Field::kNone;
        sounds.play(Sound::kSaved);
        app_.toast(s == 0 ? "Stoppuhr" : "Timer gestellt", "Knopf = Start", 2000);
    }
}

void TimerMode::draw(uint32_t now_ms) {
    Screen             &lcd = app_.screen;
    Digits             &digits = app_.digits;
    Ring               &ring = app_.ring;
    const KitchenTimer &t = app_.timer;

    ring.clear();
    digits.colour(kMint);

    // --- setting the time ------------------------------------------------------
    if (field_ != Field::kNone) {
        const bool minutes = field_ == Field::kMinutes;
        lcd.line(0, "Timer stellen");
        lcd.linef(1, "%-9s  %02d:%02d", minutes ? "Minuten" : "Sekunden", minutes_, seconds_);
        lcd.cursor(minutes ? 12 : 15, 1);

        digits.pair(minutes_, seconds_, true);
        // The pair being set blinks.
        if ((now_ms / 350) % 3 == 0) {
            if (minutes) {
                digits.raw(0, 0, false);
                digits.raw(1, 0, true);  // keeping the colon, which is digit 1's dot
            } else {
                digits.raw(2, 0, false);
                digits.raw(3, 0, false);
            }
        }

        const float total = static_cast<float>(minutes_ * 60 + seconds_);
        if (total <= 0.0f) {
            lcd.line(0, "Stoppuhr (0:00)");
        } else {
            const float fill = total >= kDialSeconds ? 1.0f : total / kDialSeconds;
            ring.arc(0.0f, fill * Ring::kCount, Rgb{0.0f, 0.70f, 0.25f});
        }
        return;
    }

    // --- running, paused, or ready -----------------------------------------------
    const uint32_t shown = t.shown_ms(now_ms);
    // A countdown rounds up, so it shows the full time at the start and
    // reaches 00:00 only as it runs out; the stopwatch rounds down.
    const uint32_t seconds = t.stopwatch() ? shown / 1000 : (shown + 999) / 1000;
    const bool     colon = !t.running() || (shown % 1000) >= 500;
    show_time(digits, seconds, colon);

    const char *what = t.stopwatch() ? "Stoppuhr" : "Timer";
    const bool  alternate = (now_ms / 2500) % 2 == 0;
    switch (t.state()) {
        case KitchenTimer::State::kIdle:
            lcd.linef(0, "%s  bereit", what);
            lcd.line(1, alternate ? "Knopf = Start" : "drücken: stellen");
            break;
        case KitchenTimer::State::kRunning:
            lcd.linef(0, "%s  läuft", what);
            lcd.line(1, "Knopf = Pause");
            break;
        case KitchenTimer::State::kPaused:
            lcd.linef(0, "%s  Pause", what);
            lcd.line(1, alternate ? "Knopf = weiter" : "halten = zurück");
            // Paused: the digits blink slowly.
            if ((now_ms / 600) % 2 == 0) digits.clear();
            break;
    }

    if (t.stopwatch()) {
        // A hand going round once a minute, and a mark for every minute gone.
        const uint32_t ms = t.elapsed_ms(now_ms);
        const uint32_t whole_minutes = ms / 60000u;
        for (uint32_t m = 0; m < whole_minutes && m < static_cast<uint32_t>(Ring::kCount); m++) {
            ring.set(static_cast<int>(m), {0.0f, 0.18f, 0.22f});
        }
        ring.dot(static_cast<float>(ms % 60000u) / 2500.0f, {0.10f, 1.0f, 0.55f});
        return;
    }

    // The countdown: what is left as an arc that shrinks back to twelve
    // o'clock, changing colour as it goes, with its tip beating the seconds.
    const float left = t.left_fraction(now_ms);
    const Rgb   c = left_colour(left);
    const float length = left * static_cast<float>(Ring::kCount);
    ring.arc(0.0f, length, c.scaled(0.55f));
    if (t.running() && length > 0.0f) {
        const float beat = (shown % 1000) < 200 ? 1.0f : 0.6f;
        ring.dot(length - 1.0f < 0.0f ? 0.0f : length - 1.0f, c.scaled(beat));
    }
}

}  // namespace app
