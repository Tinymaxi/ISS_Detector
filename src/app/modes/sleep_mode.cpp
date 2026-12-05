#include <cstdio>

#include "app/modes/modes.hpp"

namespace app {
namespace {

constexpr int kChoices[] = {5, 10, 15, 20, 30};  // minutes
constexpr int kChoiceCount = sizeof(kChoices) / sizeof(kChoices[0]);

// One breath: in for four seconds, out for five.
constexpr uint32_t kInMs = 4000;
constexpr uint32_t kOutMs = 5000;

// The LCD's words and light last this long into it, then go.
constexpr uint32_t kWordsMs = 8000;

// From the bottom of the ring, deep red; towards the top, amber. Warm light
// only: blue is the colour that keeps people awake.
constexpr Rgb kDeep{0.55f, 0.04f, 0.0f};
constexpr Rgb kWarm{1.0f, 0.42f, 0.04f};

constexpr Colour kWarmDigits{255, 110, 20};

float ease(float x) { return x * x * (3.0f - 2.0f * x); }

// How full the ring is, 0 to 1, a moment into the breathing.
float breath(uint32_t elapsed_ms) {
    const uint32_t c = elapsed_ms % (kInMs + kOutMs);
    if (c < kInMs) return ease(static_cast<float>(c) / kInMs);
    return 1.0f - ease(static_cast<float>(c - kInMs) / kOutMs);
}

// The ring filled from six o'clock up both sides, `fill` of the way to twelve.
void draw_fill(Ring &ring, float fill, float level) {
    const float height = fill * (Ring::kCount / 2.0f);
    for (int i = 0; i < Ring::kCount; i++) {
        // How far up from the bottom this pixel is: 0 at six o'clock, 12 at twelve.
        const int   from_bottom = i <= Ring::kCount / 2 ? Ring::kCount / 2 - i : i - Ring::kCount / 2;
        const float cover = height - static_cast<float>(from_bottom) + 0.5f;
        if (cover <= 0.0f) continue;
        const float k = cover >= 1.0f ? 1.0f : cover;
        const Rgb   c = mix(kDeep, kWarm, static_cast<float>(from_bottom) / (Ring::kCount / 2.0f));
        ring.set(i, c.scaled(level * k));
    }
}

}  // namespace

Colour SleepMode::backlight() const {
    if (!running_) return {255, 140, 60};
    // Fades out with the words.
    const uint32_t elapsed = app_.now_ms() - started_ms_;
    if (elapsed >= kWordsMs) return {0, 0, 0};
    const float k = 1.0f - static_cast<float>(elapsed) / kWordsMs;
    return {static_cast<uint8_t>(120.0f * k), static_cast<uint8_t>(50.0f * k),
            static_cast<uint8_t>(15.0f * k)};
}

void SleepMode::handle(const Input &in) {
    if (!running_) {
        if (in.button_tap) {
            running_ = true;
            started_ms_ = app_.now_ms();
        } else if (in.click) {
            int i = 0;
            while (i < kChoiceCount && kChoices[i] != minutes_) i++;
            minutes_ = kChoices[(i + 1) % kChoiceCount];
            app_.sounds.play(Sound::kSelect);
        }
        return;
    }
    // While it runs, the big button and holding the knob both stop it. The
    // button counts as it goes down: see the busy rule in app.cpp.
    if (in.button || in.hold) {
        running_ = false;
        app_.sounds.play(Sound::kBack);
    }
}

void SleepMode::tick(uint32_t now_ms) {
    if (!running_) return;
    if (now_ms - started_ms_ >= static_cast<uint32_t>(minutes_) * 60000u) {
        running_ = false;
        printf("sleep light: gone out after %d minutes\n", minutes_);
        app_.lights_out(true);  // dark, and no "good night" tune to wake anybody
    }
}

void SleepMode::draw(uint32_t now_ms) {
    Screen &lcd = app_.screen;
    Digits &digits = app_.digits;
    Ring   &ring = app_.ring;

    ring.clear();

    if (!running_) {
        lcd.line(0, "Schlaflicht");
        if ((now_ms / 3000) % 2 == 0) {
            lcd.line(1, "Knopf = Start");
        } else {
            lcd.linef(1, "drücken: %d Min.", minutes_);
        }
        digits.colour(kWarmDigits);
        digits.pair(minutes_, 0, true);
        // A gentle sample of what is to come.
        draw_fill(ring, breath(now_ms), 0.45f);
        return;
    }

    const uint32_t elapsed = now_ms - started_ms_;
    const float    total = static_cast<float>(minutes_) * 60000.0f;
    // Dimmer all the way through, and dimmest of all towards the end.
    const float    left = 1.0f - static_cast<float>(elapsed) / total;
    const float    level = 0.15f + 0.55f * (left < 0.0f ? 0.0f : left);

    if (elapsed < kWordsMs) {
        lcd.line(0, "Atme mit dem");
        lcd.line(1, "Licht ...");
    } else {
        lcd.clear();
    }
    digits.clear();

    // In the last minute it fades away altogether.
    const float last = (total - static_cast<float>(elapsed)) / 60000.0f;
    const float fade = last >= 1.0f ? 1.0f : (last <= 0.0f ? 0.0f : last);
    draw_fill(ring, breath(elapsed), level * fade);
}

}  // namespace app
