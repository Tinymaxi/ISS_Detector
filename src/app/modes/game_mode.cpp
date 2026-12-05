#include <cmath>
#include <cstdio>

#include "app/modes/modes.hpp"
#include "pico/stdlib.h"

namespace app {
namespace {

// How long the runner spends on each pixel. It starts at a walk — a lap takes
// a little over two seconds — and every hit takes four per cent off: small
// enough steps that each lap feels only a little quicker than the last, and
// about thirty-three hits before the floor, where a lap is three fifths of a
// second and a pixel is on for less than a blink. From there on it stays at
// that speed for as long as anybody can keep hitting it.
constexpr uint64_t kStartStepUs = 95000;
constexpr uint64_t kMinStepUs = 25000;
constexpr float    kSpeedUp = 0.96f;
constexpr int      kHitsToTopSpeed = 33;

// The hit sound climbs a semitone at a time, fourteen of them, over the
// same thirty-three hits, so the pitch says how fast it has got.
constexpr int kTopPitch = 14;

constexpr int kLives = 3;

// The target is twelve o'clock and one pixel either side. Dead centre is
// "perfect"; the neighbours still count. Without them the window at full
// speed would be twenty-seven milliseconds, which is nobody's idea of fun.
constexpr int kTolerance = 1;

// Go round this many times without pressing and it costs a life, so the game
// cannot be left running for ever.
constexpr int kIdleLapLimit = 4;

constexpr uint64_t kFlashUs = 220000;
constexpr uint32_t kOverShowMs = 7000;

constexpr Colour kMagenta{255, 40, 200};

// Signed distance round the ring from twelve o'clock: -11 .. 12.
int from_top(int position) {
    int d = ((position % Ring::kCount) + Ring::kCount) % Ring::kCount;
    if (d > Ring::kCount / 2) d -= Ring::kCount;
    return d;
}

}  // namespace

void GameMode::enter() {
    state_ = State::kIdle;
    state_since_ms_ = app_.now_ms();
}

void GameMode::cancel() {
    // Called when nobody has touched anything for a while. A game in progress
    // is not idle just because the player is waiting for the light.
    if (state_ == State::kOver) state_ = State::kIdle;
}

int GameMode::lamp() const { return state_ == State::kPlaying ? 255 : -1; }

void GameMode::start() {
    state_ = State::kPlaying;
    state_since_ms_ = app_.now_ms();
    score_ = 0;
    lives_ = kLives;
    idle_laps_ = 0;
    can_hit_ = true;
    record_ = false;
    message_ = "Drück bei 12 Uhr";
    step_us_ = kStartStepUs;
    // Start at the bottom, half a lap from the target, so the first pass is
    // seen coming.
    position_ = Ring::kCount / 2;
    last_step_us_ = time_us_64();
    flash_until_us_ = 0;
    app_.sounds.play(Sound::kGameStart);
}

void GameMode::end_game() {
    Settings &cfg = app_.settings.get();
    record_ = score_ > cfg.game_best;
    if (record_) {
        cfg.game_best = static_cast<uint16_t>(score_);
        app_.settings.save();
    }
    printf("game: over with %d points%s\n", score_, record_ ? " (record)" : "");
    app_.sounds.play(record_ ? Sound::kGameRecord : Sound::kGameOver);
    state_ = State::kOver;
    state_since_ms_ = app_.now_ms();
}

void GameMode::lose_life(const char *why) {
    lives_--;
    message_ = why;
    flash_good_ = false;
    flash_until_us_ = time_us_64() + kFlashUs;
    idle_laps_ = 0;
    if (lives_ <= 0) {
        end_game();
    } else {
        app_.sounds.play(Sound::kGameMiss);
    }
}

void GameMode::handle(const Input &in) {
    switch (state_) {
        // Starting from scratch is a tap, so that holding the button from
        // here can still put the lights out. From then on the button belongs
        // to the game and counts the instant it goes down.
        case State::kIdle:
            if (in.button_tap) start();
            break;

        case State::kOver:
            if (in.button) {
                start();
            } else if (in.click || in.hold) {
                state_ = State::kIdle;
                app_.sounds.play(Sound::kBack);
            }
            break;

        case State::kPlaying: {
            if (in.click || in.hold) {
                state_ = State::kIdle;
                app_.sounds.play(Sound::kBack);
                break;
            }
            if (!in.button) break;

            // Score the press against where the light was when the button
            // went down, not where it has got to by the time the loop came
            // round: if it has hopped since, step back one.
            int at = position_;
            if (in.button_time_us != 0 && in.button_time_us < last_step_us_) at -= 1;
            const int off = from_top(at);
            idle_laps_ = 0;

            if (off >= -kTolerance && off <= kTolerance) {
                if (!can_hit_) break;  // a second press on the same pass: ignore it
                can_hit_ = false;
                score_++;
                const bool perfect = off == 0;
                message_ = perfect ? "Perfekt!" : "Treffer!";
                flash_good_ = true;
                flash_perfect_ = perfect;
                flash_until_us_ = time_us_64() + kFlashUs;
                if (perfect) {
                    app_.sounds.play(Sound::kGamePerfect);
                } else {
                    const int pitch = score_ * kTopPitch / kHitsToTopSpeed;
                    app_.sounds.game_hit(pitch > kTopPitch ? kTopPitch : pitch, false);
                }

                const uint64_t faster = static_cast<uint64_t>(static_cast<float>(step_us_) * kSpeedUp);
                step_us_ = faster < kMinStepUs ? kMinStepUs : faster;
            } else {
                lose_life("Daneben!");
            }
            break;
        }
    }
}

void GameMode::tick(uint32_t now_ms) {
    // The alarm clock, the timer or the gas alarm has taken the box: the
    // game cannot be played blind, so it is dropped rather than left to lose
    // its lives while nobody can see it.
    if (state_ == State::kPlaying && app_.ringing() != Ringing::kNone) {
        state_ = State::kIdle;
        return;
    }
    if (state_ == State::kOver && now_ms - state_since_ms_ >= kOverShowMs) {
        state_ = State::kIdle;
        return;
    }
    if (state_ != State::kPlaying) return;

    // Move the runner by the clock, not by the loop: however long a pass of
    // the main loop took, the light is where the time says it should be.
    const uint64_t now = time_us_64();
    while (now - last_step_us_ >= step_us_) {
        last_step_us_ += step_us_;
        position_ = (position_ + 1) % Ring::kCount;

        const int off = from_top(position_);
        if (off > kTolerance || off < -kTolerance) can_hit_ = true;  // clear of the target again

        // Coming round to the far side of the target without a press since
        // the last time is a lap wasted.
        if (off == kTolerance + 1) {
            idle_laps_++;
            if (idle_laps_ >= kIdleLapLimit) {
                lose_life("Zu langsam!");
                if (state_ != State::kPlaying) return;
            }
        }
    }
}

void GameMode::draw(uint32_t now_ms) {
    Screen &lcd = app_.screen;
    Digits &digits = app_.digits;
    Ring   &ring = app_.ring;
    const int best = app_.settings.get().game_best;

    ring.clear();
    digits.colour(kMagenta);

    // The target, always marked, so it is clear where "twelve o'clock" is.
    ring.add(0, {0.0f, 0.50f, 0.0f});
    ring.add(-1, {0.0f, 0.24f, 0.0f});
    ring.add(1, {0.0f, 0.24f, 0.0f});

    switch (state_) {
        case State::kIdle: {
            lcd.line(0, "Reaktionsspiel");
            switch ((now_ms / 2500) % 3) {
                case 0:  lcd.line(1, "Knopf = Start"); break;
                case 1:  lcd.line(1, "Drück bei 12 Uhr"); break;
                default: lcd.linef(1, "Rekord: %d", best); break;
            }
            digits.text("PLAY");
            // A slow demonstration lap.
            ring.dot(static_cast<float>(now_ms % 3600) / 150.0f, {0.55f, 0.10f, 0.45f});
            break;
        }

        case State::kPlaying: {
            lcd.linef(0, "Punkte %-2d Leben%d", score_, lives_);
            lcd.line(1, message_);

            digits.number(score_);
            // The dots under the digits are the lives left.
            for (int i = 0; i < kLives; i++) digits.dot(i, i < lives_);

            const uint64_t now = time_us_64();
            if (now < flash_until_us_) {
                const float k = static_cast<float>(flash_until_us_ - now) / static_cast<float>(kFlashUs);
                // Gold for dead on twelve, green for a hit, red for a miss.
                const Rgb flash = !flash_good_     ? Rgb{0.85f, 0.0f, 0.0f}
                                  : flash_perfect_ ? Rgb{0.95f, 0.65f, 0.05f}
                                                   : Rgb{0.0f, 0.75f, 0.0f};
                ring.fill(flash.scaled(k));
            }
            // The runner, with a short tail so the eye can follow it at speed.
            ring.add(position_ - 2, {0.10f, 0.14f, 0.22f});
            ring.add(position_ - 1, {0.28f, 0.34f, 0.45f});
            ring.add(position_, {1.0f, 1.0f, 1.0f});
            break;
        }

        case State::kOver: {
            lcd.linef(0, "Aus! Punkte: %d", score_);
            if (record_) {
                lcd.line(1, "NEUER REKORD!");
            } else {
                lcd.linef(1, "Rekord: %d", best);
            }
            if ((now_ms / 300) % 2 == 0 || now_ms - state_since_ms_ > 2400) {
                digits.number(score_);
            } else {
                digits.clear();
            }
            if (record_) {
                for (int i = 0; i < Ring::kCount; i++) {
                    ring.set(i, hsv(static_cast<float>(now_ms) * 0.6f + static_cast<float>(i) * 15.0f,
                                    1.0f, 0.8f));
                }
            } else {
                const float k = 0.25f + 0.20f * sinf(static_cast<float>(now_ms) / 250.0f);
                ring.fill({k, 0.0f, 0.0f});
            }
            break;
        }
    }
}

}  // namespace app
