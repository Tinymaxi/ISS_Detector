#include <cmath>
#include <cstdio>

#include "app/modes/modes.hpp"

namespace app {
namespace {

constexpr uint32_t kCountdownMs = 3000;
constexpr uint32_t kMeasureMs = 5000;
constexpr uint32_t kResultMs = 10000;

constexpr Colour kGreen{60, 255, 60};

// One line for each band of marks. Sixteen columns, so they are short; and a
// mark of nought still gets a verdict, because a device that tells a proud
// five-year-old nothing at all is a broken toy.
const char *verdict(int score) {
    if (score < 6) return "Nix zu riechen";
    if (score < 26) return "Laues Lüftchen";
    if (score < 51) return "Nicht schlecht!";
    if (score < 76) return "Puh, das müffelt";
    if (score < 95) return "STINKBOMBE!!";
    return "ALARM! Fenster!";
}

// Green for a breath of nothing, through yellow and orange, to red.
Colour score_colour(int score) {
    const float f = static_cast<float>(score) / 99.0f;
    const Rgb   c = hsv(120.0f * (1.0f - f), 1.0f, 1.0f);
    return {static_cast<uint8_t>(c.r * 255.0f), static_cast<uint8_t>(c.g * 255.0f),
            static_cast<uint8_t>(c.b * 255.0f)};
}

// The ring as a bar graph: `score` of 99 is all the way round.
void draw_bar(Ring &ring, int score, float brightness) {
    const float lit = static_cast<float>(score) / 99.0f * static_cast<float>(Ring::kCount);
    for (int i = 0; i < Ring::kCount; i++) {
        const float cover = lit - static_cast<float>(i);
        if (cover <= 0.0f) break;
        const float hue = 120.0f * (1.0f - static_cast<float>(i) / static_cast<float>(Ring::kCount - 1));
        ring.add(i, hsv(hue, 1.0f, brightness * (cover > 1.0f ? 1.0f : cover)));
    }
}

}  // namespace

void PupsMode::enter() { state_ = State::kIdle; }

void PupsMode::leave() {
    // Never walk away with the baseline frozen: it would stop following the
    // room and every later reading would be measured against stale air.
    app_.gas().hold_baseline(false);
    state_ = State::kIdle;
}

void PupsMode::cancel() {
    if (state_ == State::kResult) state_ = State::kIdle;
}

int PupsMode::lamp() const {
    switch (state_) {
        case State::kCountdown: return 110;
        case State::kMeasuring: return 255;
        default:                return -1;
    }
}

void PupsMode::handle(const Input &in) {
    // From idle it is a tap, so that holding the button from here can still
    // put the lights out; with a result showing, the press itself.
    const bool again = state_ == State::kResult && in.button;
    if ((state_ == State::kIdle && in.button_tap) || again) {
        state_ = State::kCountdown;
        state_since_ms_ = app_.now_ms();
        beeps_done_ = 0;
        return;
    }
    if (state_ == State::kResult && (in.click || in.hold)) {
        state_ = State::kIdle;
        app_.sounds.play(Sound::kBack);
    }
}

void PupsMode::finish(uint32_t now_ms) {
    drivers::GasSensor &gas = app_.gas();
    gas.hold_baseline(false);
    score_ = gas.score(peak_excess_);

    Settings &cfg = app_.settings.get();
    record_ = score_ > cfg.pups_best;
    if (record_) {
        cfg.pups_best = static_cast<uint8_t>(score_);
        app_.settings.save();
    }

    printf("pups: peak %+.3f V over baseline -> %d%s\n", static_cast<double>(peak_excess_), score_,
           record_ ? " (record)" : "");

    if (record_ && score_ >= 40) {
        app_.sounds.play(Sound::kPupsRecord);
    } else if (score_ < 6) {
        app_.sounds.play(Sound::kPupsNothing);
    } else if (score_ < 26) {
        app_.sounds.play(Sound::kPupsSmall);
    } else if (score_ < 60) {
        app_.sounds.play(Sound::kPupsGood);
    } else {
        app_.sounds.play(Sound::kPupsBig);
    }

    state_ = State::kResult;
    state_since_ms_ = now_ms;
}

void PupsMode::tick(uint32_t now_ms) {
    const uint32_t      elapsed = now_ms - state_since_ms_;
    drivers::GasSensor &gas = app_.gas();

    switch (state_) {
        case State::kIdle:
            break;

        case State::kCountdown: {
            // Three beeps, a second apart, then the long one that means go.
            const int beat = static_cast<int>(elapsed / 1000);
            if (beat < 3 && beat >= beeps_done_) {
                beeps_done_ = beat + 1;
                app_.sounds.play(Sound::kPupsBeep);
            }
            if (elapsed >= kCountdownMs) {
                state_ = State::kMeasuring;
                state_since_ms_ = now_ms;
                peak_excess_ = 0.0f;
                // Freeze the reference, so that what is being measured cannot
                // creep into the thing it is measured against.
                gas.hold_baseline(true);
                app_.sounds.play(Sound::kPupsGo);
                next_click_ms_ = now_ms + 450;
            }
            break;
        }

        case State::kMeasuring: {
            const float excess = gas.excess_volts();
            if (excess > peak_excess_) peak_excess_ = excess;

            // A Geiger counter: slow and low over clean air, a rising rattle
            // as the reading climbs.
            if (now_ms >= next_click_ms_) {
                const int live = gas.score(excess);
                app_.sounds.geiger(live);
                next_click_ms_ = now_ms + 330 - static_cast<uint32_t>(2.8f * static_cast<float>(live));
            }
            if (elapsed >= kMeasureMs) finish(now_ms);
            break;
        }

        case State::kResult:
            if (elapsed >= kResultMs) state_ = State::kIdle;
            break;
    }
}

void PupsMode::draw(uint32_t now_ms) {
    Screen             &lcd = app_.screen;
    Digits             &digits = app_.digits;
    Ring               &ring = app_.ring;
    drivers::GasSensor &gas = app_.gas();
    const uint32_t      elapsed = now_ms - state_since_ms_;

    ring.clear();

    switch (state_) {
        case State::kIdle: {
            const int best = app_.settings.get().pups_best;
            lcd.line(0, "Pups-o-Meter");
            if (best > 0 && (now_ms / 3000) % 2 == 1) {
                lcd.linef(1, "Rekord: %d", best);
            } else {
                lcd.line(1, "Knopf = messen");
            }

            // It is always sniffing: the bar follows the air even before the
            // button is pressed, so breathing on the box does something.
            const int live = gas.score(gas.excess_volts());
            digits.colour(kGreen);
            if (live >= 3) {
                digits.number(live);
            } else {
                digits.text("PUPS");
            }
            ring.dot(static_cast<float>(now_ms % 4800) / 200.0f, {0.0f, 0.30f, 0.05f});
            draw_bar(ring, live, 0.55f);
            break;
        }

        case State::kCountdown: {
            const int left = 3 - static_cast<int>(elapsed / 1000);
            lcd.line(0, "Achtung...");
            lcd.linef(1, "       %d", left < 1 ? 1 : left);
            digits.colour({255, 220, 0});
            digits.number(left < 1 ? 1 : left);
            ring.arc(0.0f, Ring::kCount * (1.0f - static_cast<float>(elapsed) / kCountdownMs),
                     {0.8f, 0.65f, 0.0f});
            break;
        }

        case State::kMeasuring: {
            const int peak = gas.score(peak_excess_);
            lcd.line(0, "Schnüffel...");

            // The bottom row fills from the left as the mark rises.
            char      bar[Screen::kCols + 1];
            const int cells = (peak * Screen::kCols + 98) / 99;
            for (int i = 0; i < Screen::kCols; i++) bar[i] = i < cells ? '#' : ' ';
            bar[Screen::kCols] = '\0';
            lcd.line(1, bar);

            digits.colour(score_colour(peak));
            digits.number(peak);

            // A fuse round the ring for the five seconds, under the bar.
            ring.arc(0.0f, Ring::kCount * (1.0f - static_cast<float>(elapsed) / kMeasureMs),
                     {0.0f, 0.0f, 0.22f});
            draw_bar(ring, peak, 0.9f);
            break;
        }

        case State::kResult: {
            lcd.linef(0, record_ ? "Rekord! Note: %d" : "Pups-Note: %d", score_);
            lcd.line(1, verdict(score_));

            digits.colour(score_colour(score_));
            if (elapsed < 2400 && (elapsed / 200) % 2 == 1) {
                digits.clear();  // it flashes a few times as it lands
            } else {
                digits.number(score_);
            }

            const float t = static_cast<float>(now_ms);
            if (score_ >= 60) {
                // A rainbow chasing round, faster the worse it was.
                const float speed = score_ >= 90 ? 0.9f : 0.45f;
                for (int i = 0; i < Ring::kCount; i++) {
                    ring.set(i, hsv(t * speed + static_cast<float>(i) * 15.0f, 1.0f, 0.8f));
                }
            } else {
                draw_bar(ring, score_, 0.65f + 0.25f * sinf(t / 300.0f));
            }
            break;
        }
    }
}

}  // namespace app
