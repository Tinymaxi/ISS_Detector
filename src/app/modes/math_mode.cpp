#include <cstdio>
#include <cstring>

#include "app/anim.hpp"
#include "app/modes/modes.hpp"
#include "pico/rand.h"

namespace app {
namespace {

using maths::Kind;

// The answer stays up until somebody presses: time to look at the dots and
// see why, and the next sum comes when whoever is playing is ready for it.
// A press this soon after is the same press that answered, or one too eager,
// and does nothing.
constexpr uint32_t kPressAfterMs = 1000;
constexpr uint32_t kCountStartMs = 600;   // wrong twice: a moment, then the box counts
constexpr uint32_t kCountStepMs = 330;    // ...a dot at a time
constexpr uint32_t kDoneMs = 12000;       // the end of a round, before going back
constexpr uint32_t kGoneStartMs = 900;    // a take-away shows all of its dots first,
constexpr uint32_t kGoneFadeMs = 700;     // ...then puts out the ones taken away

// On the ring, before its gamma curve (see app/ring.hpp): dots waiting to be
// counted at half, counted ones at full and whitened, which tells them apart
// even in daylight.
constexpr float kDotLevel = 0.5f;
constexpr Rgb   kFirst{0.0f, 0.25f, 1.0f};      // a sum's first number: blue
constexpr Rgb   kSecond{1.0f, 0.45f, 0.0f};     // its second: orange

// The colours an answer is shown in: strong ones, in an order where any two
// next to each other are far apart on the colour wheel. Each sum starts
// somewhere else in the list, so that one answer does not look like the last.
constexpr Rgb kPalette[] = {
    {1.0f, 0.38f, 0.0f},   // orange
    {0.55f, 0.0f, 1.0f},   // purple
    {0.0f, 1.0f, 0.55f},   // turquoise
    {1.0f, 0.0f, 0.45f},   // raspberry
    {0.45f, 1.0f, 0.0f},   // lime
    {0.0f, 0.45f, 1.0f},   // sky blue
    {1.0f, 0.78f, 0.0f},   // gold
    {1.0f, 0.0f, 1.0f},    // magenta
};
constexpr int kPaletteCount = sizeof(kPalette) / sizeof(kPalette[0]);

// How an answer breathes: slowly, and only a little, so that it can be
// looked at in peace. Full is 1; the low point of a breath is kBreathLow.
constexpr uint32_t kBreathMs = 2600;
constexpr float    kBreathLow = 0.80f;
constexpr Rgb   kGone{0.32f, 0.0f, 0.0f};       // taken away: a dim red
constexpr Rgb   kBeyond{0.55f, 0.55f, 0.55f};   // counted, but no dot to count

constexpr Colour kYellow{255, 190, 0};
constexpr Colour kGreen{0, 255, 40};
constexpr Colour kRed{255, 0, 0};
constexpr Colour kGold{255, 150, 0};

// Twenty dots and the gap between a sum's two numbers.
static_assert(Ring::kCount > maths::kMaxAnswer, "every answer has to fit on the ring");

const char *const kPraise[] = {"Richtig!", "Super!", "Toll!", "Genau!", "Prima!", "Bravo!"};
constexpr int     kPraiseCount = sizeof(kPraise) / sizeof(kPraise[0]);

Rgb whiten(const Rgb &c) { return mix(c, {1.0f, 1.0f, 1.0f}, 0.45f); }

// "12 ★ gesammelt": the stars saved so far. From five figures on there is no
// room for the word as well.
void stars_line(char *out, size_t len, unsigned stars) {
    if (stars < 10000) {
        snprintf(out, len, "%u " SYM_STAR " gesammelt", stars);
    } else {
        snprintf(out, len, "%u " SYM_STAR, stars);
    }
}

// Whether `until` is still to come. Zero is "not set", which a bare signed
// difference would read as to come for the half of every 49 days that the
// millisecond count spends with its top bit set.
bool before(uint32_t now_ms, uint32_t until_ms) {
    return until_ms != 0 && static_cast<int32_t>(now_ms - until_ms) < 0;
}

}  // namespace

int MathMode::level() const {
    const int l = app_.settings.get().math_level;
    return l < maths::kLevels ? l : 0;
}

void MathMode::enter_state(State s) {
    state_ = s;
    state_since_ms_ = app_.now_ms();
}

void MathMode::say(const char *message, uint32_t ms) {
    message_ = message;
    message_until_ms_ = app_.now_ms() + ms;
}

void MathMode::leave() {
    // Only the ISS or the demonstration take the box away in the middle of a
    // round. The stars earned so far are kept.
    if (state_ != State::kIdle) stop();
}

void MathMode::cancel() {
    if (state_ != State::kIdle) stop();
}

void MathMode::stop() {
    bank_stars();
    enter_state(State::kIdle);
}

void MathMode::bank_stars() {
    if (stars_ <= stars_banked_) return;
    Settings      &cfg = app_.settings.get();
    const uint32_t total = static_cast<uint32_t>(cfg.math_stars) + static_cast<uint32_t>(stars_ - stars_banked_);
    cfg.math_stars = static_cast<uint16_t>(total > 0xFFFFu ? 0xFFFFu : total);
    stars_banked_ = stars_;
    app_.settings.save();
}

void MathMode::start_round() {
    if (rng_ == 0) rng_ = get_rand_32() | 1u;
    index_ = 0;
    stars_ = stars_banked_ = 0;
    for (uint8_t &m : marks_) m = kMarkNotYet;
    ask();
    app_.sounds.play(Sound::kSelect);
}

void MathMode::ask() {
    // None of this round's sums again, and for the first not the last of the
    // round before. (The very first time that is the empty one, which matches
    // nothing.)
    maths::Problem recent[maths::kRound];
    int            n = 0;
    for (int i = 0; i < index_; i++) recent[n++] = round_[i];
    if (index_ == 0) recent[n++] = problem_;
    problem_ = maths::make_problem(level(), rng_, recent, n);
    round_[index_] = problem_;
    asked_ms_ = app_.now_ms();
    answer_ = 0;
    tries_ = 0;
    counted_ticked_ = 0;
    message_until_ms_ = 0;
    wrong_until_ms_ = 0;
    enter_state(State::kAsk);
}

void MathMode::submit() {
    if (answer_ == 0) {
        // Pressed before turning: nought is never the answer here.
        say("Dreh am Knopf!");
        app_.sounds.tick(-1);
        return;
    }
    if (answer_ == problem_.answer) {
        marks_[index_] = tries_ == 0 ? kMarkFirst : kMarkSecond;
        if (tries_ == 0) stars_++;
        enter_state(State::kRight);
        app_.sounds.play(Sound::kMathRight);
        return;
    }

    tries_++;
    app_.sounds.play(Sound::kMathWrong);
    if (tries_ >= 2) {
        // Twice is enough: the box counts it out, and on to the next.
        marks_[index_] = kMarkShown;
        counted_ticked_ = 0;
        enter_state(State::kReveal);
        return;
    }
    // Once: only which way it is off. The dots would give the answer away.
    say(answer_ > problem_.answer ? "Zu viel!" : "Zu wenig!", 2500);
    wrong_until_ms_ = app_.now_ms() + 700;
}

void MathMode::next() {
    index_++;
    if (index_ < maths::kRound) {
        ask();
        return;
    }
    bank_stars();
    printf("maths: round over, %d stars, %u in all\n", stars_,
           static_cast<unsigned>(app_.settings.get().math_stars));
    enter_state(State::kDone);
    app_.sounds.play(stars_ == maths::kRound ? Sound::kGameRecord : Sound::kMathDone);
}

void MathMode::handle(const Input &in) {
    switch (state_) {
        // Starting is a tap, so that holding the button here can still put
        // the lights out. In a round the button belongs to the round.
        case State::kIdle:
            if (in.button_tap) {
                start_round();
            } else if (in.click) {
                choice_ = level();
                enter_state(State::kChoose);
                app_.sounds.play(Sound::kSelect);
            }
            break;

        case State::kChoose:
            if (in.hold) {
                enter_state(State::kIdle);
                app_.sounds.play(Sound::kBack);
                break;
            }
            if (in.turn != 0) {
                const int c = choice_ + in.turn;
                choice_ = c < 0 ? 0 : c >= maths::kLevels ? maths::kLevels - 1 : c;
                app_.sounds.tick(in.turn);
            }
            if (in.click || in.button) {
                Settings &cfg = app_.settings.get();
                if (cfg.math_level != choice_) {
                    cfg.math_level = static_cast<uint8_t>(choice_);
                    app_.settings.save();
                }
                start_round();
            }
            break;

        case State::kAsk:
            if (in.hold) {
                stop();
                app_.sounds.play(Sound::kBack);
                break;
            }
            if (in.turn != 0) {
                const int a = answer_ + in.turn;
                answer_ = a < 0 ? 0 : a > maths::kMaxAnswer ? maths::kMaxAnswer : a;
                app_.sounds.tick(in.turn);
                message_until_ms_ = 0;  // a new go: the word on the last one is old news
            }
            if (in.click || in.button) submit();
            break;

        case State::kRight:
        case State::kReveal:
            if (in.hold) {
                stop();
                app_.sounds.play(Sound::kBack);
            } else if ((in.click || in.button) && can_go_on(app_.now_ms())) {
                next();
            }
            break;

        case State::kDone:
            if (in.button) {
                start_round();
            } else if (in.click || in.hold) {
                enter_state(State::kIdle);
                app_.sounds.play(Sound::kBack);
            }
            break;
    }
}

// Whether the bottom line says how to go on: from three seconds after the
// answer could be left, every other two and a half seconds.
bool MathMode::press_hint(uint32_t now_ms) const {
    if (!can_go_on(now_ms)) return false;
    const uint32_t t = now_ms - state_since_ms_;
    return t > 3000 && (t / 2500) % 2 == 1;
}

bool MathMode::can_go_on(uint32_t now_ms) const {
    if (now_ms - state_since_ms_ < kPressAfterMs) return false;
    // Counting the answer out is not cut short: the dots are the point.
    return state_ != State::kReveal || counted_out(now_ms) >= problem_.answer;
}

int MathMode::counted_out(uint32_t now_ms) const {
    const uint32_t t = now_ms - state_since_ms_;
    if (t < kCountStartMs) return 0;
    const int n = 1 + static_cast<int>((t - kCountStartMs) / kCountStepMs);
    return n > problem_.answer ? problem_.answer : n;
}

void MathMode::tick(uint32_t now_ms) {
    const uint32_t t = now_ms - state_since_ms_;
    switch (state_) {

        case State::kReveal: {
            // A click for every dot the box counts, as the knob would.
            const int n = counted_out(now_ms);
            if (n > counted_ticked_) {
                counted_ticked_ = n;
                app_.sounds.tick(1);
            }
            break;
        }

        case State::kDone:
            if (t >= kDoneMs) enter_state(State::kIdle);
            break;

        default:
            break;
    }
}

// "3 + 4 = ?", "3 + 4 = 7", or for counting "Wie viele? 7". A `shown`
// answer of nought is the question mark, or a space while it blinks off.
void MathMode::problem_text(char *out, size_t len, int shown, bool blink_off) const {
    char answer[12];
    if (shown > 0) {
        snprintf(answer, sizeof answer, "%d", shown);
    } else {
        snprintf(answer, sizeof answer, "%s", blink_off ? " " : "?");
    }
    switch (problem_.kind) {
        case Kind::kPlus:   snprintf(out, len, "%d + %d = %s", problem_.a, problem_.b, answer); break;
        case Kind::kMinus:  snprintf(out, len, "%d - %d = %s", problem_.a, problem_.b, answer); break;
        case Kind::kTimes:  snprintf(out, len, "%d mal %d = %s", problem_.a, problem_.b, answer); break;
        case Kind::kDivide: snprintf(out, len, "%d : %d = %s", problem_.a, problem_.b, answer); break;
    }
}

// The round so far, one character a sum: a star for right the first time, a
// tick for the second, a dash for one the box had to count out, a line under
// the one being asked, and dots for those to come.
void MathMode::marks_text(char *out, size_t len) const {
    size_t n = 0;
    for (int i = 0; i < maths::kRound; i++) {
        const char *m = marks_[i] == kMarkFirst    ? SYM_STAR
                        : marks_[i] == kMarkSecond ? SYM_TICK
                        : marks_[i] == kMarkShown  ? "-"
                        : (i == index_ && state_ == State::kAsk) ? "_"
                                                                  : ".";
        const size_t ml = strlen(m);
        if (n + ml + 1 > len) break;
        memcpy(out + n, m, ml);
        n += ml;
    }
    out[n] = '\0';
}

// The sum on the ring: its dots at half brightness, and the first `counted`
// things counted lit up, whitened. Once `answered`, every dot at full
// brightness in its own colour and nothing moving, so that the groups can be
// looked at and counted.
// The k-th dot of an answer. A sum: the first number steady and what is
// added breathing gently. A take-away: what is left steady and what was taken
// away breathing faintly, on its way out. A times or a share-out: a slow
// ripple from group to group, each in a colour of its own.
Rgb MathMode::answer_colour(uint32_t now_ms, int k) const {
    const maths::Problem &p = problem_;
    // Where this sum starts in the palette: the same all the while it is up.
    const int   start = (p.a * 7 + p.b * 3 + static_cast<int>(p.kind)) % kPaletteCount;
    const float breath = anim::phase(now_ms, kBreathMs);
    auto        level = [](float swell) { return kBreathLow + (1.0f - kBreathLow) * swell; };

    switch (p.kind) {
        case Kind::kPlus: {
            const Rgb first = kPalette[start];
            const Rgb second = kPalette[(start + 3) % kPaletteCount];
            return k < p.a ? first : second.scaled(level(anim::swell(breath)));
        }
        case Kind::kMinus: {
            const Rgb left = kPalette[start];
            if (k < p.answer) return left;
            // The ones taken away: a dim glow of the same colour, rising and
            // falling, there and not quite there.
            return left.scaled(0.18f + 0.22f * anim::swell(breath));
        }
        default: {
            const int groups = p.kind == Kind::kTimes ? p.a : p.b;
            const int g = p.group(k);
            const Rgb c = kPalette[(start + g) % kPaletteCount];
            return c.scaled(level(anim::swell(breath - static_cast<float>(g) / static_cast<float>(groups))));
        }
    }
}

void MathMode::draw_dots(uint32_t now_ms, int counted, bool answered) {
    Ring                 &ring = app_.ring;
    const maths::Problem &p = problem_;
    const int             n = p.dots();

    const uint32_t t = now_ms - asked_ms_;
    const float    gone =
        t < kGoneStartMs ? 0.0f : anim::clamp01(static_cast<float>(t - kGoneStartMs) / kGoneFadeMs);

    const int last = n > counted ? n : counted;
    for (int k = 0; k < last; k++) {
        const int pos = maths::ring_position(p, k);
        if (pos >= Ring::kCount) break;

        Rgb c;
        if (k >= n) {
            c = kBeyond;  // counted past the last dot
        } else {
            const Rgb  base = k < p.a || p.kind != Kind::kPlus ? kFirst : kSecond;
            const bool taken = p.kind == Kind::kMinus && k >= p.answer;
            if (answered) {
                c = answer_colour(now_ms, k);
            } else if (k < counted) {
                if (taken) {
                    c = kBeyond;  // counting the ones that were taken away
                } else {
                    c = whiten(base);
                }
            } else if (taken) {
                c = mix(base.scaled(kDotLevel), kGone, gone);
            } else {
                c = base.scaled(kDotLevel);
            }
        }
        ring.set(pos, c);
    }
}

void MathMode::draw(uint32_t now_ms) {
    Screen         &lcd = app_.screen;
    Digits         &digits = app_.digits;
    Ring           &ring = app_.ring;
    const Settings &cfg = app_.settings.get();
    char            line[48];
    char            d[8];

    ring.clear();
    digits.colour(kYellow);

    switch (state_) {
        case State::kIdle: {
            lcd.center(0, maths::level_name(level()));
            const int pages = cfg.math_stars > 0 ? 3 : 2;
            switch ((now_ms / 2500) % pages) {
                case 0:  lcd.center(1, "Knopf = Start"); break;
                case 1:  lcd.center(1, "Drehknopf: Stufe"); break;
                default:
                    stars_line(line, sizeof line, cfg.math_stars);
                    lcd.center(1, line);
                    break;
            }
            // Counting up to ten and starting again, slowly, with the number
            // on the digits to go with the dots.
            const int step = static_cast<int>((now_ms / 700) % 13);
            const int n = step < 10 ? step + 1 : 10;
            for (int k = 0; k < n; k++) ring.set(k, anim::hue_rgb(static_cast<float>(k) * 0.085f, kDotLevel));
            digits.number(n);
            break;
        }

        case State::kChoose: {
            lcd.center(0, "Welche Stufe?");
            lcd.center(1, maths::level_name(choice_));
            if (choice_ > 0) lcd.put(0, 1, "<");
            if (choice_ < maths::kLevels - 1) lcd.put(Screen::kCols - 1, 1, ">");
            digits.number(choice_ + 1);
            for (int k = 0; k <= choice_; k++) ring.set(k, whiten(kFirst));
            break;
        }

        case State::kAsk: {
            const bool blink_off = answer_ == 0 && (now_ms / 400) % 2 == 1;
            problem_text(line, sizeof line, answer_, blink_off);
            lcd.center(0, line);
            if (before(now_ms, message_until_ms_)) {
                lcd.center(1, message_);
            } else if (index_ == 0 && answer_ == 0 && tries_ == 0) {
                lcd.center(1, "Drehen, drücken");
            } else {
                marks_text(line, sizeof line);
                lcd.center(1, line);
            }

            // The answer so far, big: "=  7", red for a moment when it was wrong.
            digits.colour(before(now_ms, wrong_until_ms_) ? kRed : kYellow);
            if (answer_ == 0) {
                digits.text(blink_off ? "=   " : "=  ?");
            } else {
                snprintf(d, sizeof d, "=%3d", answer_);
                digits.text(d);
            }

            // The sum's own dots stay hidden while it is being worked out —
            // counting them would be the answer. What the ring shows is the
            // number turned up so far, one light for each, so it can be
            // counted: in front, in a colour that changes with every step of
            // the knob, and behind it the light still going round.
            const float pos = anim::phase(now_ms, 2400) * Ring::kCount;
            ring.dot(pos, {0.55f, 0.40f, 0.0f});
            ring.dot(pos - 1.0f, {0.18f, 0.12f, 0.0f});
            if (answer_ > 0) {
                const Rgb turned = kPalette[(answer_ - 1) % kPaletteCount].scaled(0.7f);
                for (int k = 0; k < answer_ && k < Ring::kCount; k++) ring.set(k, turned);
            }
            break;
        }

        case State::kRight: {
            problem_text(line, sizeof line, problem_.answer, false);
            lcd.center(0, line);
            snprintf(line, sizeof line, "%s %s", kPraise[index_ % kPraiseCount],
                     tries_ == 0 ? SYM_STAR : SYM_TICK);
            lcd.center(1, press_hint(now_ms) ? "Weiter: drücken" : line);
            digits.colour(kGreen);
            snprintf(d, sizeof d, "=%3d", problem_.answer);
            digits.text(d);
            draw_dots(now_ms, problem_.answer, true);
            break;
        }

        case State::kReveal: {
            const int  n = counted_out(now_ms);
            const bool all = n >= problem_.answer;
            problem_text(line, sizeof line, all ? problem_.answer : 0, false);
            lcd.center(0, line);
            if (all) {
                snprintf(line, sizeof line, "Es sind %d!", problem_.answer);
                lcd.center(1, press_hint(now_ms) ? "Weiter: drücken" : line);
            } else {
                lcd.center(1, "Wir zählen ...");
            }
            if (n == 0) {
                digits.text("=  ?");
            } else {
                snprintf(d, sizeof d, "=%3d", n);
                digits.text(d);
            }
            draw_dots(now_ms, n, all);  // counted out: then steady, as for a right answer
            break;
        }

        case State::kDone: {
            marks_text(line, sizeof line);
            lcd.center(0, line);
            const uint32_t t = now_ms - state_since_ms_;
            if (t < 3000 || (t / 2500) % 2 == 0) {
                lcd.center(1, stars_ == maths::kRound ? "Perfekt! Alle!"
                              : stars_ >= 7           ? "Super gemacht!"
                                                      : "Gut gemacht!");
            } else {
                stars_line(line, sizeof line, cfg.math_stars);
                lcd.center(1, line);
            }
            digits.colour(kGold);
            if (t > 2400 || (now_ms / 300) % 2 == 0) {
                digits.number(stars_);
            } else {
                digits.clear();
            }
            // A rainbow going round, faster for all ten.
            const float spin = anim::phase(now_ms, stars_ == maths::kRound ? 900 : 1800);
            for (int i = 0; i < Ring::kCount; i++) {
                ring.set(i, anim::hue_rgb(static_cast<float>(i) / Ring::kCount + spin, 0.8f));
            }
            break;
        }
    }
}

}  // namespace app
