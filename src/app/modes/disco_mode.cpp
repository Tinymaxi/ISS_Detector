#include <cstdio>

#include "app/anim.hpp"
#include "app/modes/modes.hpp"
#include "pico/stdlib.h"

namespace app {
namespace {

using anim::clamp01;
using anim::dice;
using anim::hue_rgb;
using anim::phase;
using anim::swell;
using anim::wander;

// --- the beats ------------------------------------------------------------------

// Pitches, as in sounds.cpp.
constexpr uint16_t E6 = 1319, G6 = 1568, A6 = 1760, B6 = 1976;
constexpr uint16_t C7 = 2093, D7 = 2349, E7 = 2637, F7 = 2794, G7 = 3136, A7 = 3520, B7 = 3951;
constexpr uint16_t C8 = 4186;

// One step of a show's beat: a pitch (0 is a rest), how long it sounds, and
// where it slides to.
struct Step {
    uint16_t hz = 0;
    uint16_t ms = 0;
    uint16_t glide = 0;
};
constexpr Step kRest{};

constexpr Step kRainbowBeat[] = {
    {C7, 110}, {E7, 110}, {G7, 110}, {C8, 110}, {G7, 110}, {E7, 110}, {C7, 110}, kRest,
    {B6, 110}, {D7, 110}, {G7, 110}, {B7, 110}, {G7, 110}, {D7, 110}, {B6, 110}, kRest,
};
constexpr Step kCometBeat[] = {
    {3600, 90, 1500}, kRest, {4200, 12}, kRest, {3000, 90, 1300}, kRest, {4200, 12}, kRest,
    {3600, 90, 1500}, kRest, {4200, 12}, kRest, {2600, 120, 1200}, kRest, {4200, 12}, kRest,
};
constexpr Step kHeartBeat[] = {{1400, 70}, kRest, {1250, 70}, kRest, kRest, kRest, kRest, kRest};
constexpr Step kPoliceBeat[] = {{B6, 420}, {E7, 420}};
// Twenty-four steps of a tenth of a second: one rocket, as long as the picture's.
constexpr Step kFireworkBeat[] = {
    {1500, 900, 3600}, kRest, kRest, kRest, kRest, kRest, kRest, kRest, kRest,
    {3000, 30}, {2500, 25}, {3300, 25}, kRest, {2200, 25}, kRest, {2800, 20},
    kRest, kRest, kRest, kRest, kRest, kRest, kRest, kRest,
};
constexpr Step kEqualizerBeat[] = {
    {1600, 45, 900}, kRest, {4200, 12}, {E6, 80}, {1600, 45, 900}, kRest, {4200, 12}, {G6, 80},
    {1600, 45, 900}, kRest, {4200, 12}, {A6, 80}, {1600, 45, 900}, kRest, {4200, 12}, {G6, 80},
};
constexpr Step kChaseBeat[] = {
    {C7, 80}, {D7, 80}, {E7, 80}, {F7, 80}, {G7, 80}, {A7, 80}, {B7, 80}, {C8, 80},
    {B7, 80}, {A7, 80}, {G7, 80}, {F7, 80}, {E7, 80}, {D7, 80}, {C7, 80}, kRest,
};
// A party riff of its own: up, bounce, and round again.
constexpr Step kHelloBeat[] = {
    {C7, 120}, kRest, {G7, 120}, {E7, 120}, kRest, {G7, 120}, {A7, 220}, kRest,
    {F7, 120}, kRest, {A7, 120}, {G7, 120}, kRest, {E7, 120}, {D7, 220}, kRest,
};

// --- the shows ------------------------------------------------------------------

enum class Kind : uint8_t {
    kRainbow, kComets, kGlitter, kHeart, kPolice, kFireworks, kEqualizer, kChase, kHello, kRandom,
};

struct Show {
    const char *name;     // for the LCD
    Kind        kind;
    uint16_t    step_ms;  // the beat's pace
    const Step *steps;    // null for a beat made up as it goes
    uint8_t     count;
};

#define BEAT(b) b, static_cast<uint8_t>(sizeof(b) / sizeof(b[0]))

constexpr Show kShows[] = {
    {"Regenbogen", Kind::kRainbow, 150, BEAT(kRainbowBeat)},
    {"Kometen", Kind::kComets, 125, BEAT(kCometBeat)},
    {"Glitzer", Kind::kGlitter, 100, nullptr, 0},
    {"Herzschlag", Kind::kHeart, 107, BEAT(kHeartBeat)},
    {"Polizei", Kind::kPolice, 450, BEAT(kPoliceBeat)},
    {"Feuerwerk", Kind::kFireworks, 100, BEAT(kFireworkBeat)},
    {"Equalizer", Kind::kEqualizer, 125, BEAT(kEqualizerBeat)},
    {"Lauflicht", Kind::kChase, 110, BEAT(kChaseBeat)},
    {"Hallo", Kind::kHello, 180, BEAT(kHelloBeat)},
    // Makes up its own pictures and beat as it goes; see Generator below.
    {"Zufall", Kind::kRandom, 150, nullptr, 0},
};
constexpr int kShowCount = sizeof(kShows) / sizeof(kShows[0]);

// --- the digits as a picture -------------------------------------------------------

// Where each segment sits within its digit: x from the left edge to the
// right, y from the bottom to the top. a, b, c, d, e, f, g, then the dot.
constexpr float kSegX[8] = {0.5f, 1.0f, 1.0f, 0.5f, 0.0f, 0.0f, 0.5f, 1.3f};
constexpr float kDigitPitch = 1.6f;

// The outline of all four digits together, clockwise from the top left.
struct Seg {
    uint8_t digit, seg;
};
constexpr Seg kRim[] = {
    {0, 0}, {1, 0}, {2, 0}, {3, 0},  // a along the top
    {3, 1}, {3, 2},                  // b and c down the right
    {3, 3}, {2, 3}, {1, 3}, {0, 3},  // d along the bottom
    {0, 4}, {0, 5},                  // e and f up the left
};
constexpr int kRimCount = sizeof(kRim) / sizeof(kRim[0]);

struct DigitFrame {
    uint8_t bits[4] = {};
    bool    dots[4] = {};
    Colour  col[4][8] = {};

    void light(int d, int s, Colour c) {
        if (s == 7) {
            dots[d] = true;
        } else {
            bits[d] = static_cast<uint8_t>(bits[d] | (1u << s));
        }
        col[d][s] = c;
    }
    void all(Colour c) {
        for (int d = 0; d < 4; d++) {
            for (int s = 0; s < 8; s++) light(d, s, c);
        }
    }
};

// --- the shows, frame by frame ---------------------------------------------------
// `t` is the time since the show began, so every show starts from its top.

void rainbow(uint32_t t, Ring &ring, DigitFrame &f) {
    const float spin = phase(t, 3000);
    for (int i = 0; i < Ring::kCount; i++) {
        ring.set(i, hue_rgb(static_cast<float>(i) / Ring::kCount + spin, 0.55f));
    }
    const float drift = phase(t, 2000);
    for (int d = 0; d < 4; d++) {
        for (int s = 0; s < 8; s++) {
            const float x = static_cast<float>(d) * kDigitPitch + kSegX[s];
            f.light(d, s, to_colour(hue_rgb(x / 6.5f - drift, 1.0f)));
        }
    }
}

// Two comets chasing round the ring in opposite directions, and a snake
// running round the outline of the digits.
void comets(uint32_t t, Ring &ring, DigitFrame &f) {
    const float a = phase(t, 1600) * Ring::kCount;
    const float b = (1.0f - phase(t, 2300)) * Ring::kCount;
    const Rgb   ca = hue_rgb(phase(t, 9000), 1.0f);
    const Rgb   cb = hue_rgb(phase(t, 9000) + 0.5f, 1.0f);
    for (int k = 0; k < 7; k++) {
        const float level = (1.0f - static_cast<float>(k) / 7.0f);
        ring.dot(a - static_cast<float>(k), ca.scaled(level * level));
        ring.dot(b + static_cast<float>(k), cb.scaled(level * level));
    }
    const int head = static_cast<int>(phase(t, 1200) * kRimCount);
    for (int k = 0; k < 4; k++) {
        const Seg &s = kRim[((head - k) % kRimCount + kRimCount) % kRimCount];
        f.light(s.digit, s.seg, to_colour(ca.scaled(1.0f - 0.22f * static_cast<float>(k))));
    }
}

// Sparks coming and going all over.
void glitter(uint32_t t, Ring &ring, DigitFrame &f) {
    for (int i = 0; i < Ring::kCount; i++) {
        const uint32_t tt = t + static_cast<uint32_t>(i) * 137u;
        const uint32_t slot = tt / 180u;
        if (dice(static_cast<uint32_t>(i), slot) < 0.72f) continue;
        const float fade = 1.0f - static_cast<float>(tt % 180u) / 180.0f;
        const float w = dice(static_cast<uint32_t>(i) + 50u, slot);
        const Rgb   c = w > 0.6f ? Rgb{1.0f, 1.0f, 1.0f} : hue_rgb(w / 0.6f, 1.0f);
        ring.set(i, c.scaled(fade));
    }
    for (int d = 0; d < 4; d++) {
        for (int s = 0; s < 8; s++) {
            const uint32_t id = static_cast<uint32_t>(d * 8 + s);
            const uint32_t slot = (t + id * 91u) / 200u;
            if (dice(id + 200u, slot) > 0.55f) {
                f.light(d, s, to_colour(hue_rgb(dice(id + 300u, slot), 1.0f)));
            }
        }
    }
}

// Lub-dub, seventy times a minute.
void heart(uint32_t t, Ring &ring, DigitFrame &f) {
    const uint32_t b = t % 856u;
    const float    lub = b < 150u ? 1.0f - static_cast<float>(b) / 150.0f : 0.0f;
    const float    dub = (b >= 214u && b < 450u) ? 0.8f * (1.0f - static_cast<float>(b - 214u) / 236.0f)
                                                 : 0.0f;
    const float level = lub > dub ? lub : dub;
    ring.fill({0.22f + 0.78f * level, 0.0f, 0.04f + 0.12f * level});
    const uint8_t r = static_cast<uint8_t>(110.0f + 145.0f * level);
    f.all({r, 0, static_cast<uint8_t>(r / 5)});
}

// Blue lights: the left half flashes red twice, then the right half blue.
void police(uint32_t t, Ring &ring, DigitFrame &f) {
    const uint32_t c = t % 900u;
    const bool     red = c < 450u;
    const uint32_t k = c % 450u;
    const bool     flash = k < 100u || (k >= 150u && k < 250u);
    if (!flash) return;
    constexpr Rgb kRed{1.0f, 0.0f, 0.0f};
    constexpr Rgb kBlue{0.0f, 0.10f, 1.0f};
    for (int i = 0; i < Ring::kCount; i++) {
        const bool left = i >= Ring::kCount / 2;  // twelve o'clock is 0, counting clockwise
        if (left == red) ring.set(i, red ? kRed : kBlue);
    }
    for (int d = red ? 0 : 2; d < (red ? 2 : 4); d++) {
        for (int s = 0; s < 8; s++) f.light(d, s, red ? Colour{255, 0, 0} : Colour{0, 40, 255});
    }
}

// A rocket up each side from six o'clock, and a burst at the top.
void fireworks(uint32_t t, Ring &ring, DigitFrame &f) {
    const uint32_t cycle = t / 2400u;
    const uint32_t c = t % 2400u;
    const Rgb      colour = hue_rgb(dice(cycle, 7u), 1.0f);

    if (c < 900u) {
        const float h = 12.0f * static_cast<float>(c) / 900.0f;  // 0 at the bottom, 12 at the top
        constexpr Rgb kSpark{1.0f, 0.65f, 0.25f};
        ring.dot(12.0f - h, kSpark);
        ring.dot(12.0f + h, kSpark);
        ring.dot(13.0f - h, kSpark.scaled(0.35f));
        ring.dot(11.0f + h, kSpark.scaled(0.35f));
        return;  // the digits wait for the bang
    }

    const float u = static_cast<float>(c - 900u) / 1500.0f;
    const float spread = 1.0f - (1.0f - u) * (1.0f - u);  // fast, then slowing
    const float fade = (1.0f - u) * (1.0f - u);
    for (int k = 0; k < 4; k++) {
        const float r = spread * (3.0f + 2.5f * static_cast<float>(k));
        const Rgb   spark = mix(colour, hue_rgb(dice(cycle, static_cast<uint32_t>(k)), 1.0f), 0.4f);
        ring.dot(r, spark.scaled(fade));
        ring.dot(-r, spark.scaled(fade));
    }
    ring.add(0, colour.scaled(0.6f * fade));

    if (c < 1700u) {
        const float g = 1.0f - static_cast<float>(c - 900u) / 800.0f;
        f.all(to_colour(colour.scaled(0.4f + 0.6f * g)));
    } else {
        for (int d = 0; d < 4; d++) {
            for (int s = 0; s < 8; s++) {
                const uint32_t id = static_cast<uint32_t>(d * 8 + s);
                if (dice(id, t / 90u) > 0.8f) f.light(d, s, to_colour(colour.scaled(0.5f)));
            }
        }
    }
}

// Four bars dancing to the beat: a quarter of the ring each, and a digit each.
void equalizer(uint32_t t, Ring &ring, DigitFrame &f) {
    constexpr Rgb kGreen{0.0f, 1.0f, 0.10f};
    constexpr Rgb kYellow{1.0f, 0.80f, 0.0f};
    constexpr Rgb kRed{1.0f, 0.05f, 0.0f};
    const float   kick = 1.0f - static_cast<float>(t % 500u) / 500.0f;

    for (int k = 0; k < 4; k++) {
        const float level = clamp01(0.15f + 0.60f * wander(400u + static_cast<uint32_t>(k), t, 260) +
                                    0.35f * kick * (k == 0 ? 1.0f : 0.5f));
        const float length = level * 6.0f;
        for (int j = 0; j < 6; j++) {
            const float cover = length - static_cast<float>(j);
            if (cover <= 0.0f) break;
            const float pos = static_cast<float>(j) / 5.0f;
            const Rgb   c = pos < 0.5f ? mix(kGreen, kYellow, pos * 2.0f) : mix(kYellow, kRed, pos * 2.0f - 1.0f);
            ring.set(k * 6 + j, c.scaled(0.7f * (cover > 1.0f ? 1.0f : cover)));
        }

        const int    steps = level < 0.34f ? 1 : level < 0.67f ? 2 : 3;
        const Colour col = steps == 1 ? Colour{0, 255, 40} : steps == 2 ? Colour{255, 215, 0} : Colour{255, 0, 0};
        f.light(k, 3, col);  // d, at the bottom
        if (steps >= 2) {
            f.light(k, 2, col);
            f.light(k, 4, col);
            f.light(k, 6, col);
        }
        if (steps >= 3) {
            f.light(k, 0, col);
            f.light(k, 1, col);
            f.light(k, 5, col);
        }
    }
}

// Fairground lights: every third one lit, and all of them stepping along.
void chase(uint32_t t, Ring &ring, DigitFrame &f) {
    const uint32_t step = t / 110u;
    const float    hue = phase(t, 6000);
    for (int i = 0; i < Ring::kCount; i++) {
        if ((static_cast<uint32_t>(i) + step) % 3u == 0) {
            ring.set(i, hue_rgb(hue + static_cast<float>(i) / Ring::kCount, 0.65f));
        }
    }
    for (int k = 0; k < kRimCount; k++) {
        if ((static_cast<uint32_t>(k) + step) % 3u == 0) {
            f.light(kRim[k].digit, kRim[k].seg,
                    to_colour(hue_rgb(hue + static_cast<float>(k) / kRimCount, 1.0f)));
        }
    }
    if (step % 2u == 0) {
        for (int d = 0; d < 4; d++) f.light(d, 6, to_colour(hue_rgb(hue + 0.5f, 0.8f)));
    }
}

// Words scrolling past on the digits, a slow rainbow breathing on the ring.
constexpr char kHello[] = "HALLO   PArtY   dISCO   ";

void hello(uint32_t t, Ring &ring, Digits &digits) {
    constexpr int len = sizeof(kHello) - 1;
    const int     offset = static_cast<int>((t / 350u) % len);
    char          window[5];
    for (int d = 0; d < 4; d++) window[d] = kHello[(offset + d) % len];
    window[4] = '\0';
    digits.text(window);

    Colour col[4][8];
    for (int d = 0; d < 4; d++) {
        const Colour c =
            to_colour(hue_rgb(static_cast<float>((offset + d) % len) / 8.0f + phase(t, 5000), 1.0f));
        for (Colour &s : col[d]) s = c;
    }
    digits.paint(col);

    ring.fill(hue_rgb(phase(t, 8000), 0.25f + 0.35f * swell(phase(t, 2000))));
}

// --- Zufall: a show that makes itself up -----------------------------------------
//
// Every few seconds it rolls new dice — what to draw on the ring, what on the
// digits, three colours, a speed and a direction, a beat — and fades from the
// old picture into the new one. The dice are seeded from the microsecond
// clock each time the show starts, so it is never the same twice.

constexpr uint16_t kPentatonic[] = {C7, D7, E7, G7, A7, C8};
constexpr int      kRingPictures = 7;
constexpr int      kDigitPictures = 5;
constexpr uint32_t kFadeMs = 1200;

struct Look {
    uint8_t  ring = 0;      // which picture on the ring
    uint8_t  digits = 0;    // and on the digits
    float    hue[3] = {};   // the palette, in turns of the colour wheel
    float    speed = 0.3f;  // turns a second, either way round
    uint8_t  count = 1;     // comets, waves, spacing: what the picture needs
    float    level = 0.6f;  // brightness
    uint16_t step_ms = 150; // the beat's pace
    Step     beat[16] = {};
};

class Generator {
public:
    void seed(uint32_t s, uint32_t now_ms) {
        state_ = s != 0 ? s : 0x6D2B79F5u;
        roll(to_);
        from_ = to_;
        from_started_ms_ = to_started_ms_ = now_ms;
        changed_ms_ = now_ms;
        next_ms_ = now_ms + interval();
    }

    void update(uint32_t now_ms) {
        if (static_cast<int32_t>(now_ms - next_ms_) < 0) return;
        from_ = to_;
        from_started_ms_ = to_started_ms_;
        roll(to_);
        to_started_ms_ = now_ms;
        changed_ms_ = now_ms;
        next_ms_ = now_ms + interval();
    }

    const Look &from() const { return from_; }
    const Look &to() const { return to_; }
    uint32_t    from_started() const { return from_started_ms_; }
    uint32_t    to_started() const { return to_started_ms_; }

    // How far from the old picture to the new: 0 to 1 over the fade.
    float blend(uint32_t now_ms) const {
        const uint32_t since = now_ms - changed_ms_;
        return since >= kFadeMs ? 1.0f : static_cast<float>(since) / kFadeMs;
    }

private:
    uint32_t next() {  // xorshift32
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return state_;
    }
    float    uniform() { return static_cast<float>(next() >> 8) * (1.0f / 16777216.0f); }
    uint32_t interval() { return 4000u + next() % 7000u; }

    void roll(Look &l) {
        l.ring = static_cast<uint8_t>(next() % kRingPictures);
        l.digits = static_cast<uint8_t>(next() % kDigitPictures);
        l.hue[0] = uniform();
        l.hue[1] = l.hue[0] + 0.15f + 0.35f * uniform();
        l.hue[2] = l.hue[0] + 0.55f + 0.25f * uniform();
        l.speed = (0.15f + 0.85f * uniform()) * ((next() & 1u) ? 1.0f : -1.0f);
        l.count = static_cast<uint8_t>(1 + next() % 4);
        l.level = 0.45f + 0.35f * uniform();
        l.step_ms = static_cast<uint16_t>(100 + next() % 100);
        const float density = 0.3f + 0.45f * uniform();
        for (Step &st : l.beat) {
            st = kRest;
            if (uniform() > density) continue;
            st.hz = kPentatonic[next() % (sizeof(kPentatonic) / sizeof(kPentatonic[0]))];
            st.ms = static_cast<uint16_t>(l.step_ms * (0.4f + 0.4f * uniform()));
            if (uniform() < 0.12f) st.glide = static_cast<uint16_t>(st.hz * (uniform() < 0.5f ? 1.5f : 0.66f));
        }
    }

    uint32_t state_ = 0x6D2B79F5u;
    Look     from_, to_;
    uint32_t changed_ms_ = 0, next_ms_ = 0;
    uint32_t from_started_ms_ = 0, to_started_ms_ = 0;
};

Generator g_generator;

// A colour from the palette, `x` of the way round it (0 to 1, wrapping).
Rgb palette(const Look &l, float x) {
    x -= floorf(x);
    const float seg = x * 3.0f;
    const int   i = static_cast<int>(seg) % 3;
    return mix(hue_rgb(l.hue[i], 1.0f), hue_rgb(l.hue[(i + 1) % 3], 1.0f), seg - floorf(seg));
}

// One picture for the ring. `t` is milliseconds since this look began.
void random_ring(const Look &l, uint32_t t, Rgb out[Ring::kCount]) {
    const float turns = static_cast<float>(t) / 1000.0f * l.speed;  // how far it has gone round
    const int   n = Ring::kCount;
    for (int i = 0; i < n; i++) out[i] = Rgb{};

    switch (l.ring) {
        case 0:  // the palette laid round the ring, turning
            for (int i = 0; i < n; i++) out[i] = palette(l, static_cast<float>(i) / n + turns);
            break;
        case 1:  // comets, evenly spaced, with tails
            for (int k = 0; k < l.count; k++) {
                const float head = (turns + static_cast<float>(k) / l.count) * n;
                const Rgb   c = palette(l, static_cast<float>(k) / l.count);
                for (int j = 0; j < 5; j++) {
                    const float back = l.speed >= 0.0f ? -static_cast<float>(j) : static_cast<float>(j);
                    const int   at = ((static_cast<int>(floorf(head + back)) % n) + n) % n;
                    const float f = 1.0f - static_cast<float>(j) / 5.0f;
                    out[at] = mix(out[at], c, f * f);
                }
            }
            break;
        case 2:  // sparks in the palette's colours
            for (int i = 0; i < n; i++) {
                const uint32_t tt = t + static_cast<uint32_t>(i) * 173u;
                const uint32_t slot = tt / 160u;
                if (dice(static_cast<uint32_t>(i) + 31u * l.count, slot) < 0.55f + 0.1f * l.count) continue;
                const float fade = 1.0f - static_cast<float>(tt % 160u) / 160.0f;
                out[i] = palette(l, dice(static_cast<uint32_t>(i) + 7u, slot)).scaled(fade);
            }
            break;
        case 3:  // waves running round
            for (int i = 0; i < n; i++) {
                const float w = swell(static_cast<float>(i) / n * l.count - turns);
                out[i] = palette(l, static_cast<float>(i) / n).scaled(0.15f + 0.85f * w);
            }
            break;
        case 4: {  // fairground chase
            const int gap = 2 + l.count;
            const int step = static_cast<int>(floorf(turns * n));
            for (int i = 0; i < n; i++) {
                if (((i + step) % gap + gap) % gap == 0) out[i] = palette(l, static_cast<float>(i) / n);
            }
            break;
        }
        case 5: {  // blocks of colour turning round, breathing
            const int   blocks = 2 * l.count;
            const float breath = 0.4f + 0.6f * swell(turns * 2.0f);
            for (int i = 0; i < n; i++) {
                const float pos = static_cast<float>(i) / n + turns;
                const int   b = static_cast<int>(floorf((pos - floorf(pos)) * blocks));
                out[i] = palette(l, static_cast<float>(b) / blocks).scaled(breath);
            }
            break;
        }
        default: {  // two dots bouncing up and down the sides
            const float u = turns - floorf(turns);
            const float height = (u < 0.5f ? u * 2.0f : 2.0f - u * 2.0f) * (n / 2.0f);
            const Rgb   c = palette(l, turns * 0.3f);
            const int   right = static_cast<int>(height) % n;
            const int   left = (n - right) % n;
            out[right] = c;
            out[left] = c;
            break;
        }
    }
    for (int i = 0; i < n; i++) out[i] = out[i].scaled(l.level);
}

// One picture for the digits.
void random_digits(const Look &l, uint32_t t, DigitFrame &f) {
    const float turns = static_cast<float>(t) / 1000.0f * l.speed;
    switch (l.digits) {
        case 0:  // the palette flowing across
            for (int d = 0; d < 4; d++) {
                for (int s = 0; s < 8; s++) {
                    const float x = static_cast<float>(d) * kDigitPitch + kSegX[s];
                    f.light(d, s, to_colour(palette(l, x / 6.5f - turns)));
                }
            }
            break;
        case 1:  // segments twinkling
            for (int d = 0; d < 4; d++) {
                for (int s = 0; s < 8; s++) {
                    const uint32_t id = static_cast<uint32_t>(d * 8 + s);
                    const uint32_t slot = (t + id * 97u) / 170u;
                    if (dice(id + 500u, slot) > 0.5f) f.light(d, s, to_colour(palette(l, dice(id, slot))));
                }
            }
            break;
        case 2: {  // a snake round the outline
            const int head = static_cast<int>(floorf(turns * kRimCount));
            const int length = 2 + l.count;
            for (int k = 0; k < length; k++) {
                const Seg &s = kRim[((head - k) % kRimCount + kRimCount) % kRimCount];
                f.light(s.digit, s.seg, to_colour(palette(l, static_cast<float>(k) / length)));
            }
            break;
        }
        case 3: {  // everything pulsing
            const float k = 0.35f + 0.65f * swell(turns * 2.0f);
            f.all(to_colour(palette(l, turns * 0.2f).scaled(k)));
            break;
        }
        default:  // bars going up and down
            for (int d = 0; d < 4; d++) {
                const float level = wander(900u + static_cast<uint32_t>(d) + 13u * l.count, t, 300);
                const Colour c = to_colour(palette(l, static_cast<float>(d) / 4.0f));
                f.light(d, 3, c);
                if (level > 0.35f) {
                    f.light(d, 2, c);
                    f.light(d, 4, c);
                    f.light(d, 6, c);
                }
                if (level > 0.7f) {
                    f.light(d, 0, c);
                    f.light(d, 1, c);
                    f.light(d, 5, c);
                }
            }
            break;
    }
}

void random_show(uint32_t now_ms, Ring &ring, DigitFrame &f) {
    g_generator.update(now_ms);
    const Look &a = g_generator.from();
    const Look &b = g_generator.to();
    const float k = g_generator.blend(now_ms);

    Rgb ra[Ring::kCount], rb[Ring::kCount];
    random_ring(a, now_ms - g_generator.from_started(), ra);
    random_ring(b, now_ms - g_generator.to_started(), rb);
    for (int i = 0; i < Ring::kCount; i++) ring.set(i, mix(ra[i], rb[i], k));

    DigitFrame fa, fb;
    random_digits(a, now_ms - g_generator.from_started(), fa);
    random_digits(b, now_ms - g_generator.to_started(), fb);
    for (int d = 0; d < 4; d++) {
        for (int s = 0; s < 8; s++) {
            const bool lit_a = s == 7 ? fa.dots[d] : ((fa.bits[d] >> s) & 1u) != 0;
            const bool lit_b = s == 7 ? fb.dots[d] : ((fb.bits[d] >> s) & 1u) != 0;
            if (!lit_a && !lit_b) continue;
            const Rgb ca = lit_a ? to_rgb(fa.col[d][s]) : Rgb{};
            const Rgb cb = lit_b ? to_rgb(fb.col[d][s]) : Rgb{};
            f.light(d, s, to_colour(mix(ca, cb, k)));
        }
    }
}

void seed_random_show(uint32_t now_ms) {
    g_generator.seed(static_cast<uint32_t>(time_us_64()) ^ 0x9E3779B9u, now_ms);
}

}  // namespace

bool DiscoMode::sound_on() const { return (app_.settings.get().flags & kFlagDiscoSound) != 0; }

Colour DiscoMode::backlight() const {
    // The LCD's own light turns through the colours too, in steps a tenth of
    // a second apart: each change is a few transfers on the I2C bus.
    const uint32_t step = app_.now_ms() / 100u;
    return to_colour(hue_rgb(static_cast<float>(step % 60u) / 60.0f, 1.0f));
}

void DiscoMode::enter() {
    show_started_ms_ = app_.now_ms();
    last_step_ = -1;
    if (kShows[show_].kind == Kind::kRandom) seed_random_show(show_started_ms_);
}

int DiscoMode::lamp() const {
    // The big button flashes on the beat.
    const Show    &s = kShows[show_];
    const uint32_t step_ms = s.kind == Kind::kRandom ? g_generator.to().step_ms : s.step_ms;
    const uint32_t t = app_.now_ms() - show_started_ms_;
    return (t % (step_ms * 4u)) < step_ms ? 255 : 30;
}

void DiscoMode::next_show(uint32_t now_ms) {
    show_ = (show_ + 1) % kShowCount;
    show_started_ms_ = now_ms;
    last_step_ = -1;
    if (kShows[show_].kind == Kind::kRandom) seed_random_show(now_ms);
}

void DiscoMode::handle(const Input &in) {
    if (in.button_tap) {
        next_show(app_.now_ms());
        if (sound_on()) app_.sounds.play(Sound::kDiscoNext);
    }
    if (in.click) {
        Settings &cfg = app_.settings.get();
        cfg.flags = static_cast<uint8_t>(cfg.flags ^ kFlagDiscoSound);
        app_.save_settings_soon();
        app_.sounds.play(sound_on() ? Sound::kSelect : Sound::kBack);
        app_.toast(sound_on() ? "Musik an" : "Musik aus", kShows[show_].name, 1500);
    }
}

void DiscoMode::tick(uint32_t now_ms) {
    // A show runs for as long as the mode is in front; only the button moves
    // it on.
    if (!sound_on()) return;

    const Show &s = kShows[show_];
    if (s.kind == Kind::kRandom) {
        // The beat of whichever look is coming in, counted from when it did.
        const Look   &l = g_generator.to();
        const int32_t step = static_cast<int32_t>((now_ms - g_generator.to_started()) / l.step_ms);
        if (step == last_step_) return;
        last_step_ = step;
        const Step &st = l.beat[static_cast<uint32_t>(step) % 16u];
        if (st.hz != 0) app_.sounds.beat(st.hz, st.ms, st.glide, 0.55f);
        return;
    }

    const int32_t step = static_cast<int32_t>((now_ms - show_started_ms_) / s.step_ms);
    if (step == last_step_) return;
    last_step_ = step;

    if (s.steps == nullptr) {
        // Glitzer: a ping now and then, somewhere high up.
        const uint32_t n = static_cast<uint32_t>(step);
        if (dice(999u, n) > 0.6f) {
            app_.sounds.beat(static_cast<uint16_t>(2800.0f + 1400.0f * dice(998u, n)), 25);
        }
        return;
    }
    const Step &st = s.steps[static_cast<uint32_t>(step) % s.count];
    if (st.hz != 0) app_.sounds.beat(st.hz, st.ms, st.glide, 0.55f);
}

void DiscoMode::draw(uint32_t now_ms) {
    Screen        &lcd = app_.screen;
    Digits        &digits = app_.digits;
    Ring          &ring = app_.ring;
    const Show    &s = kShows[show_];
    const uint32_t t = now_ms - show_started_ms_;

    char top[40];
    snprintf(top, sizeof(top), sound_on() ? SYM_BELL " %s " SYM_BELL : "%s", s.name);
    lcd.center(0, top);
    lcd.center(1, (now_ms / 3000) % 2 == 0 ? "Knopf = weiter"
                                           : (sound_on() ? "drücken = leise" : "drücken = Musik"));

    ring.clear();
    if (s.kind == Kind::kHello) {
        hello(t, ring, digits);
        return;
    }

    DigitFrame f;
    switch (s.kind) {
        case Kind::kRainbow:   rainbow(t, ring, f); break;
        case Kind::kComets:    comets(t, ring, f); break;
        case Kind::kGlitter:   glitter(t, ring, f); break;
        case Kind::kHeart:     heart(t, ring, f); break;
        case Kind::kPolice:    police(t, ring, f); break;
        case Kind::kFireworks: fireworks(t, ring, f); break;
        case Kind::kEqualizer: equalizer(t, ring, f); break;
        case Kind::kChase:     chase(t, ring, f); break;
        case Kind::kRandom:    random_show(now_ms, ring, f); break;
        case Kind::kHello:     break;
    }
    for (int d = 0; d < 4; d++) digits.raw(d, f.bits[d], f.dots[d]);
    digits.paint(f.col);
}

}  // namespace app
