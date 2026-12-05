#include <cstdio>

#include "app/anim.hpp"
#include "app/modes/modes.hpp"
#include "pico/rand.h"

namespace app {
namespace {

constexpr uint32_t kScrollMs = 2500;  // a long one moves up a line this often
constexpr uint32_t kLaughMs = 2500;   // the ring and the digits laugh this long

constexpr Colour kViolet{180, 60, 255};
constexpr Rgb    kSmile{0.9f, 0.6f, 0.0f};  // yellow, as smileys are

static_assert(jokes::kWidth == Screen::kCols, "the jokes are wrapped for this LCD");

// A face on the ring: eyes at half past ten and half past one, and a smile
// along the bottom from `mouth_from` to `mouth_to`. `wobble` shakes it
// sideways, in pixels.
void smiley(Ring &ring, const Rgb &c, float wobble, bool eyes, int mouth_from, int mouth_to) {
    if (eyes) {
        ring.dot(-3.0f + wobble, c);
        ring.dot(3.0f + wobble, c);
    }
    for (int i = mouth_from; i <= mouth_to; i++) ring.dot(static_cast<float>(i) + wobble, c.scaled(0.8f));
}

}  // namespace

void JokeMode::next_joke() {
    const int n = jokes::count();
    if (!shuffled_ || next_ >= n) {
        // A new order, every joke once. Not starting with the one just told.
        const int last = shuffled_ ? order_[n - 1] : -1;
        for (int i = 0; i < n; i++) order_[i] = static_cast<uint8_t>(i);
        for (int i = n - 1; i > 0; i--) {
            const int     j = static_cast<int>(get_rand_32() % static_cast<uint32_t>(i + 1));
            const uint8_t t = order_[i];
            order_[i] = order_[j];
            order_[j] = t;
        }
        if (n > 1 && order_[0] == last) {
            order_[0] = order_[n - 1];
            order_[n - 1] = static_cast<uint8_t>(last);
        }
        next_ = 0;
        shuffled_ = true;
    }
    joke_ = order_[next_++];
    show(State::kQuestion);
    app_.sounds.play(Sound::kSelect);
}

void JokeMode::show(State part) {
    const jokes::Joke &j = jokes::get(joke_);
    const char        *text = part == State::kQuestion ? j.question : j.answer;
    line_count_ = jokes::wrap(text, jokes::kWidth, lines_, jokes::kMaxLines);
    if (line_count_ <= 0) {
        // tests/kids_host sees to it that this never happens.
        snprintf(lines_[0], sizeof lines_[0], "?");
        line_count_ = 1;
    }
    printf("joke %d: %s\n", joke_, text);
    top_ = 0;
    state_ = part;
    since_ms_ = scrolled_ms_ = app_.now_ms();
}

void JokeMode::handle(const Input &in) {
    if (state_ == State::kIdle) {
        if (in.button_tap || in.click) next_joke();
        return;
    }
    if (in.hold) {
        state_ = State::kIdle;
        app_.sounds.play(Sound::kBack);
        return;
    }
    if (in.turn != 0) {
        const int t = top_ + in.turn;
        const int to = t < 0 ? 0 : t > last_top() ? last_top() : t;
        if (to != top_) app_.sounds.tick(in.turn);
        top_ = to;
        scrolled_ms_ = app_.now_ms();
    }
    if (in.button || in.click) {
        if (top_ < last_top()) {
            // The rest of it first, a screen at a time.
            top_ = top_ + 2 < last_top() ? top_ + 2 : last_top();
            scrolled_ms_ = app_.now_ms();
        } else if (state_ == State::kQuestion) {
            show(State::kAnswer);
            app_.sounds.play(Sound::kJokeDrum);
        } else {
            next_joke();
        }
    }
}

void JokeMode::tick(uint32_t now_ms) {
    if (state_ == State::kIdle) return;
    if (top_ < last_top() && now_ms - scrolled_ms_ >= kScrollMs) {
        top_++;
        scrolled_ms_ = now_ms;
    }
}

void JokeMode::draw(uint32_t now_ms) {
    Screen &lcd = app_.screen;
    Digits &digits = app_.digits;
    Ring   &ring = app_.ring;

    ring.clear();
    digits.colour(kViolet);

    switch (state_) {
        case State::kIdle: {
            lcd.center(0, "Witze und Rätsel");
            lcd.center(1, "Knopf = Witz");
            digits.text("HAHA");
            const bool blink = now_ms % 4000 < 160;  // now and then
            smiley(ring, kSmile.scaled(0.7f), 0.0f, !blink, 9, 15);
            break;
        }

        case State::kQuestion:
        case State::kAnswer: {
            lcd.center(0, lines_[top_]);
            lcd.center(1, top_ + 1 < line_count_ ? lines_[top_ + 1] : "");

            if (state_ == State::kQuestion) {
                digits.text(" ?? ");
                // Thinking: a light going round.
                const float pos = anim::phase(now_ms, 1600) * Ring::kCount;
                ring.dot(pos, {0.45f, 0.15f, 0.80f});
                ring.dot(pos - 1.0f, {0.15f, 0.05f, 0.30f});
                ring.dot(pos - 2.0f, {0.05f, 0.02f, 0.10f});
                break;
            }

            // The answer: HA HA, hopping from side to side in every colour,
            // and the face on the ring shaking with laughter; then a smile.
            const uint32_t t = now_ms - since_ms_;
            if (t < kLaughMs) {
                digits.colour(to_colour(anim::hue_rgb(anim::phase(now_ms, 900), 1.0f)));
                digits.text((now_ms / 200) % 2 == 0 ? "HA  " : "  HA");
                const float wobble = (anim::swell(anim::phase(now_ms, 260)) - 0.5f) * 1.4f;
                smiley(ring, kSmile, wobble, true, 8, 16);
            } else {
                digits.text("HAHA");
                smiley(ring, kSmile.scaled(0.7f), 0.0f, true, 8, 16);
            }
            break;
        }
    }
}

}  // namespace app
