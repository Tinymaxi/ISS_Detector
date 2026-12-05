#include "app/clock_themes.hpp"

#include <cmath>

#include "app/anim.hpp"

namespace app {
namespace {

enum class Effect : uint8_t {
    // Still.
    kPlain,      // the hours in one colour, the minutes in another
    kTopDown,    // each pair fading from its first colour at the top to its second at the foot
    kTwoTone,    // the lying segments in a pair's first colour, the standing ones in its second
    kPerDigit,   // every digit a colour of its own: the first of its pair, then the second
    // Moving.
    kRainbow,
    kFire,
    kAurora,
    kSpace,
    kDisco,
    kWaves,
    kLava,
    kScanner,
    kColourClock,
};

bool moves(Effect effect) {
    switch (effect) {
        case Effect::kPlain:
        case Effect::kTopDown:
        case Effect::kTwoTone:
        case Effect::kPerDigit: return false;
        default:                return true;
    }
}

struct Theme {
    const char *name;     // for the LCD: plain letters and ä ö ü only
    Effect      effect;
    Colour      hours, hours2;      // a pair's second colour is for the looks that have two
    Colour      minutes, minutes2;
    Rgb         hour_hand, minute_hand;
    Rgb         tick, top;
};

// The same small white second hand in every look.
constexpr Rgb kSecondHand{0.34f, 0.34f, 0.34f};

// The deep blue that marks twelve o'clock wherever nothing else suits better.
constexpr Rgb kDeepBlue{0.0f, 0.0f, 0.20f};

// The digit colours are written for a master brightness of 120, where a
// channel needs to be about 64 to light at all: every one below is either
// well above that or meant to be off. The ring's levels are the floats the
// rest of the firmware uses, where 0.2 to 0.3 is a dim mark.
//
// New looks go on the end: the box remembers the one it shows by its place
// in this list.
constexpr Theme kThemes[] = {
    // Bernstein keeps the box as it was first liked: amber digits, an amber
    // hour hand and a blue minute hand. The minutes are a shade towards gold.
    {"Bernstein", Effect::kPlain, {255, 120, 0}, {}, {255, 205, 0}, {},
     {1.0f, 0.42f, 0.0f}, {0.0f, 0.55f, 1.0f}, {0.0f, 0.17f, 0.27f}, kDeepBlue},

    {"Ozean", Effect::kPlain, {0, 215, 255}, {}, {40, 90, 255}, {},
     {0.0f, 0.85f, 1.0f}, {0.10f, 0.30f, 1.0f}, {0.0f, 0.24f, 0.24f}, kDeepBlue},

    {"Wald", Effect::kPlain, {0, 255, 70}, {}, {200, 255, 0}, {},
     {0.0f, 1.0f, 0.25f}, {0.80f, 1.0f, 0.0f}, {0.18f, 0.27f, 0.0f}, {0.0f, 0.20f, 0.0f}},

    {"Einhorn", Effect::kPlain, {255, 60, 170}, {}, {150, 70, 255}, {},
     {1.0f, 0.22f, 0.65f}, {0.58f, 0.25f, 1.0f}, {0.28f, 0.12f, 0.22f}, {0.14f, 0.0f, 0.24f}},

    {"Erdbeere", Effect::kPlain, {255, 30, 40}, {}, {255, 150, 170}, {},
     {1.0f, 0.08f, 0.10f}, {1.0f, 0.58f, 0.66f}, {0.30f, 0.14f, 0.16f}, {0.22f, 0.0f, 0.0f}},

    {"Eis", Effect::kPlain, {255, 255, 255}, {}, {70, 190, 255}, {},
     {1.0f, 1.0f, 1.0f}, {0.25f, 0.75f, 1.0f}, {0.20f, 0.24f, 0.28f}, {0.0f, 0.05f, 0.22f}},

    // The moving ones work their colours out as they go; what is written here
    // is only what they start from.
    {"Regenbogen", Effect::kRainbow, {}, {}, {}, {}, {}, {}, {}, {}},
    {"Feuer", Effect::kFire, {}, {}, {}, {}, {1.0f, 0.10f, 0.0f}, {1.0f, 0.80f, 0.0f}, {}, {}},
    {"Polarlicht", Effect::kAurora, {}, {}, {}, {},
     {0.10f, 1.0f, 0.45f}, {0.75f, 0.15f, 1.0f}, {}, {}},
    {"Weltraum", Effect::kSpace, {60, 120, 255}, {}, {200, 70, 255}, {},
     {0.25f, 0.50f, 1.0f}, {0.80f, 0.28f, 1.0f}, {0.16f, 0.16f, 0.30f}, kDeepBlue},
    {"Disco", Effect::kDisco, {}, {}, {}, {}, {}, {}, {}, {}},

    // The rest are the patterns of the seven-segment clock that came before
    // this box (timepiv15.py), in the order it had them. Its fire, northern
    // lights, stars and flowing rainbow are above already.
    //
    // That clock asked the same of every pattern — the hours never look like
    // the minutes — but there it was enough for the two to differ as a whole.
    // Here every segment of the hours differs from every segment of the
    // minutes, so where it swapped two colours between the pairs, each pair
    // here has its own shade of both, and where its pairs shared a colour,
    // they now part before it.

    // An evening sky: high up, violet fading to pink, in the hours; lower
    // down by the sun, orange fading to yellow, in the minutes.
    {"Abendhimmel", Effect::kTopDown, {100, 0, 255}, {255, 0, 170}, {255, 80, 0}, {255, 220, 0},
     {0.85f, 0.0f, 1.0f}, {1.0f, 0.45f, 0.0f}, {0.27f, 0.10f, 0.0f}, {0.14f, 0.0f, 0.26f}},

    // Waves rolling across the time: deep blue to sky blue in the hours, sea
    // green to green in the minutes.
    {"Wellen", Effect::kWaves, {0, 0, 255}, {0, 210, 255}, {0, 255, 215}, {0, 255, 0},
     {0.0f, 0.45f, 1.0f}, {0.10f, 1.0f, 0.30f}, {}, {}},

    // Pink lying and cyan standing in the hours, the other way round in the
    // minutes: a blue lying and a rose standing.
    {"Neon", Effect::kTwoTone, {255, 0, 220}, {0, 255, 230}, {0, 150, 255}, {255, 0, 130},
     {1.0f, 0.0f, 0.80f}, {0.0f, 1.0f, 1.0f}, {0.0f, 0.22f, 0.22f}, {0.20f, 0.0f, 0.12f}},

    // Sweets: pink, orange, yellow and green, a digit each.
    {"Bonbon", Effect::kPerDigit, {255, 0, 150}, {255, 95, 0}, {255, 225, 0}, {0, 255, 110},
     {1.0f, 0.0f, 0.55f}, {0.0f, 1.0f, 0.35f}, {0.24f, 0.20f, 0.0f}, {0.20f, 0.0f, 0.10f}},

    // Ice: the hours white at the top and ice blue at the foot, the minutes
    // their reflection in deep water, upside down and darker.
    {"Gletscher", Effect::kTopDown, {255, 255, 255}, {0, 210, 255}, {0, 25, 255}, {170, 130, 255},
     {1.0f, 1.0f, 1.0f}, {0.45f, 0.30f, 1.0f}, {0.20f, 0.24f, 0.28f}, {0.0f, 0.05f, 0.22f}},

    {"Lava", Effect::kLava, {}, {}, {}, {}, {1.0f, 0.35f, 0.0f}, {1.0f, 0.0f, 0.75f}, {}, {}},

    // A spot sweeping to and fro, red over the hours and amber over the
    // minutes, on digits left dimly lit in the same colours.
    {"Lauflicht", Effect::kScanner, {140, 0, 0}, {255, 20, 0}, {140, 93, 0}, {255, 170, 0},
     {1.0f, 0.08f, 0.0f}, {1.0f, 0.70f, 0.0f}, {}, {}},

    // Gold lying and violet standing in the hours, the other way round in the
    // minutes: a purple lying and a yellower gold standing.
    {"Krone", Effect::kTwoTone, {255, 150, 0}, {130, 0, 255}, {230, 0, 255}, {255, 235, 0},
     {1.0f, 0.55f, 0.0f}, {0.60f, 0.0f, 1.0f}, {0.27f, 0.16f, 0.0f}, {0.12f, 0.0f, 0.24f}},

    // The flag: red hours, white minutes.
    {"Schweiz", Effect::kPlain, {255, 0, 0}, {}, {255, 255, 255}, {},
     {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, {0.24f, 0.24f, 0.24f}, {0.22f, 0.0f, 0.0f}},

    {"Farbuhr", Effect::kColourClock, {}, {}, {}, {}, {}, {}, {}, {}},
};

constexpr int kThemeCount = sizeof(kThemes) / sizeof(kThemes[0]);

// Where each segment sits within its digit, for effects that run across the
// display: x from the left edge to the right, y from the bottom to the top.
// In the order the pixels are wired: a, b, c, d, e, f, g, dot.
constexpr float kSegX[ClockLook::kSegments] = {0.5f, 1.0f, 1.0f, 0.5f, 0.0f, 0.0f, 0.5f, 1.3f};
constexpr float kSegY[ClockLook::kSegments] = {1.0f, 0.75f, 0.25f, 0.0f, 0.25f, 0.75f, 0.5f, 0.0f};

// How far apart the two digits of a pair stand, in digit widths.
constexpr float kDigitPitch = 1.6f;

// The sums live in app/anim.hpp, shared with the disco.
using anim::clamp01;
using anim::dice;
using anim::hue_rgb;
using anim::phase;
using anim::swell;
using anim::wander;

void fill_digits(ClockLook &look, Colour hours, Colour minutes) {
    for (int d = 0; d < ClockLook::kDigits; d++) {
        for (Colour &segment : look.digit[d]) segment = d < 2 ? hours : minutes;
    }
}

// A pair's two colours mixed: 0 is all the first, 1 all the second.
Colour between(const Theme &theme, bool minutes, float t) {
    const Colour first = minutes ? theme.minutes : theme.hours;
    const Colour second = minutes ? theme.minutes2 : theme.hours2;
    return to_colour(mix(to_rgb(first), to_rgb(second), t));
}

// `c` brought to `level` by its strongest channel, so that a blend of two
// colours is as bright between them as at either end.
Rgb at_level(const Rgb &c, float level) {
    const float peak = fmaxf(c.r, fmaxf(c.g, c.b));
    return peak > 0.0f ? c.scaled(level / peak) : Rgb{};
}

// --- the still patterns ---------------------------------------------------------

// Which segments lie flat: a, d and g. The rest stand, and the dot goes with
// them.
constexpr bool kLying[ClockLook::kSegments] = {true, false, false, true, false, false, true, false};

void still_pattern(const Theme &theme, ClockLook &look) {
    for (int d = 0; d < ClockLook::kDigits; d++) {
        for (int s = 0; s < ClockLook::kSegments; s++) {
            float t = 0.0f;
            switch (theme.effect) {
                case Effect::kTopDown:  t = 1.0f - kSegY[s]; break;
                case Effect::kTwoTone:  t = kLying[s] ? 0.0f : 1.0f; break;
                case Effect::kPerDigit: t = static_cast<float>(d % 2); break;
                default:                break;
            }
            look.digit[d][s] = between(theme, d >= 2, t);
        }
    }
}

// --- the moving looks --------------------------------------------------------------
// In each, `minutes` is true for the right-hand pair of digits, and x runs
// across one pair at a time, so that the hours and the minutes are the same
// picture in two different colours rather than one picture cut in half.

// Every colour there is, drifting across the time once in twenty seconds. The
// minutes are always half the wheel away from the hours — their opposite —
// and the tilt across a pair is an eighth of the wheel at most, so the two
// can never meet.
void rainbow(uint32_t now_ms, ClockLook &look) {
    const float base = phase(now_ms, 20000);
    for (int d = 0; d < ClockLook::kDigits; d++) {
        const bool minutes = d >= 2;
        for (int s = 0; s < ClockLook::kSegments; s++) {
            const float x = static_cast<float>(d % 2) * kDigitPitch + kSegX[s];
            const float turns = base + (minutes ? 0.5f : 0.0f) + 0.036f * x - 0.030f * kSegY[s];
            look.digit[d][s] = to_colour(hue_rgb(turns, 1.0f));
        }
    }

    // The whole wheel laid round the ring, turning the other way.
    for (int i = 0; i < ClockLook::kRing; i++) {
        look.backdrop[i] = hue_rgb(static_cast<float>(i) / ClockLook::kRing - 2.0f * base, 0.28f);
    }
    look.hour_hand = hue_rgb(base + 0.05f, 1.0f);
    look.minute_hand = hue_rgb(base + 0.55f, 1.0f);
}

// Every segment a flame of its own, flickering nine times a second, hotter at
// the foot than at the tip. The hours burn red and the minutes yellow.
void fire(uint32_t now_ms, ClockLook &look) {
    for (int d = 0; d < ClockLook::kDigits; d++) {
        const bool minutes = d >= 2;
        for (int s = 0; s < ClockLook::kSegments; s++) {
            const float flicker = wander(static_cast<uint32_t>(d * 8 + s), now_ms, 110);
            const float heat = clamp01(0.25f + 0.75f * flicker - 0.22f * kSegY[s]);
            // Red through red-orange for the hours; orange through yellow for
            // the minutes.
            const float turns = minutes ? 0.111f + 0.047f * heat : 0.006f + 0.044f * heat;
            look.digit[d][s] = to_colour(hue_rgb(turns, 0.62f + 0.38f * heat));
        }
    }

    // Embers all the way round.
    for (int i = 0; i < ClockLook::kRing; i++) {
        const float glow = wander(100u + static_cast<uint32_t>(i), now_ms, 140);
        look.backdrop[i] = hue_rgb(0.005f + 0.07f * glow, 0.20f + 0.14f * glow);
    }
}

// Slow curtains of light: the hours between green and turquoise, the minutes
// between violet and magenta, with a shimmer running the other way.
void aurora(uint32_t now_ms, ClockLook &look) {
    const float drift = phase(now_ms, 9000);
    const float shimmer = phase(now_ms, 3700);
    for (int d = 0; d < ClockLook::kDigits; d++) {
        const bool minutes = d >= 2;
        for (int s = 0; s < ClockLook::kSegments; s++) {
            const float x = static_cast<float>(d % 2) * kDigitPitch + kSegX[s];
            const float w = swell(drift + 0.11f * x + 0.17f * kSegY[s]);
            const float glow = swell(shimmer - 0.19f * x);
            const float turns = minutes ? 0.74f + 0.12f * w : 0.32f + 0.15f * w;
            look.digit[d][s] = to_colour(hue_rgb(turns, 0.70f + 0.30f * glow));
        }
    }

    constexpr Rgb kGreen{0.0f, 1.0f, 0.35f};
    constexpr Rgb kViolet{0.55f, 0.10f, 1.0f};
    for (int i = 0; i < ClockLook::kRing; i++) {
        const float pos = static_cast<float>(i) / ClockLook::kRing;
        const float w = swell(drift + 2.0f * pos);
        const float level = 0.24f + 0.10f * swell(shimmer - 3.0f * pos);
        // Half-way between green and violet is a greyish blue with no strong
        // channel, which at these levels would all but go out. Scaling by the
        // strongest channel keeps the curtain as bright in the folds as at
        // the edges.
        const Rgb   blend = mix(kGreen, kViolet, w);
        const float peak = blend.r > blend.g ? (blend.r > blend.b ? blend.r : blend.b)
                                             : (blend.g > blend.b ? blend.g : blend.b);
        look.backdrop[i] = blend.scaled(level / peak);
    }
}

// A night sky. The time glows blue and violet, and now and then a segment
// catches the light and flashes white; round the ring, stars come out and
// fade again.
void space(const Theme &theme, uint32_t now_ms, ClockLook &look) {
    constexpr uint32_t kTwinkleMs = 600;
    constexpr Rgb      kWhite{1.0f, 1.0f, 1.0f};
    const uint32_t     slot = now_ms / kTwinkleMs;
    const float        f = static_cast<float>(now_ms % kTwinkleMs) / kTwinkleMs;

    for (int d = 0; d < ClockLook::kDigits; d++) {
        const Rgb base = to_rgb(d < 2 ? theme.hours : theme.minutes);
        for (int s = 0; s < ClockLook::kSegments; s++) {
            const bool  catches = dice(static_cast<uint32_t>(d * 8 + s), slot) > 0.90f;
            const float flash = catches ? (1.0f - f) * (1.0f - f) : 0.0f;
            // Half-way to white at most, so that even in mid-flash a segment
            // is still plainly the colour of its pair.
            look.digit[d][s] = to_colour(mix(base, kWhite, 0.5f * flash));
        }
    }

    constexpr uint32_t kStarMs = 1800;
    for (int i = 0; i < ClockLook::kRing; i++) {
        // Each pixel keeps its own time, so the stars do not all turn over
        // together.
        const uint32_t t = now_ms + static_cast<uint32_t>(i) * 977u;
        const float    g = static_cast<float>(t % kStarMs) / kStarMs;
        const bool     out = dice(200u + static_cast<uint32_t>(i), t / kStarMs) > 0.70f;
        const float    level = out ? 0.36f * swell(g) : 0.0f;
        look.backdrop[i] = {level, level, level};
    }
}

// A new pair of colours on every second, bright on the beat and easing off
// until the next. The second colour is taken from the far side of the wheel
// from the first, so the pair always clashes — which is the point.
void disco(uint32_t now_ms, ClockLook &look) {
    const uint32_t beat = now_ms / 1000;
    const float    f = static_cast<float>(now_ms % 1000) / 1000.0f;

    const float first = floorf(dice(1, beat) * 12.0f) / 12.0f;       // one of twelve hues
    const float second = first + 0.375f + 0.25f * dice(2, beat);     // 135 to 225 degrees on
    const float punch = 1.0f - 0.30f * f;

    fill_digits(look, to_colour(hue_rgb(first, punch)), to_colour(hue_rgb(second, punch)));

    // The two colours on alternate pixels, swapping places with every beat.
    for (int i = 0; i < ClockLook::kRing; i++) {
        const bool swap = ((static_cast<uint32_t>(i) + beat) & 1u) != 0;
        look.backdrop[i] = hue_rgb(swap ? second : first, 0.30f);
    }
    look.hour_hand = hue_rgb(first, 1.0f);
    look.minute_hand = hue_rgb(second, 1.0f);
}

// --- the moving patterns of the first clock ------------------------------------
// These run across all four digits at once, as they did on the clock they
// come from, rather than across one pair at a time.

// Where a segment sits across the whole clock: 0 at the far left, 1 at the
// last dot on the right.
float across(int d, int s) {
    return (static_cast<float>(d) * kDigitPitch + kSegX[s]) / (3.0f * kDigitPitch + kSegX[7]);
}

// Waves rolling across the time from left to right, one every five seconds,
// from each pair's first colour in the troughs to its second on the crests.
// Round the ring, two waves of their own roll clockwise.
void waves(const Theme &theme, uint32_t now_ms, ClockLook &look) {
    const float roll = phase(now_ms, 5200);
    for (int d = 0; d < ClockLook::kDigits; d++) {
        for (int s = 0; s < ClockLook::kSegments; s++) {
            const float w = swell(0.95f * across(d, s) + 0.24f * (1.0f - kSegY[s]) - roll);
            look.digit[d][s] = between(theme, d >= 2, w);
        }
    }

    constexpr Rgb kTrough{0.0f, 0.15f, 1.0f};
    constexpr Rgb kCrest{0.0f, 1.0f, 0.45f};
    for (int i = 0; i < ClockLook::kRing; i++) {
        const float w = swell(2.0f * static_cast<float>(i) / ClockLook::kRing - roll);
        look.backdrop[i] = at_level(mix(kTrough, kCrest, w), 0.20f + 0.12f * w);
    }
}

// Lava: colours flowing slowly into one another round a place on the colour
// wheel — red to orange in the hours, violet to pink in the minutes. The
// minutes stop short of the first clock's deepest pink, which came too near
// the red of the hours. Round the ring, a glow creeps the other way.
void lava(uint32_t now_ms, ClockLook &look) {
    const float flow = phase(now_ms, 18000);
    for (int d = 0; d < ClockLook::kDigits; d++) {
        const bool minutes = d >= 2;
        for (int s = 0; s < ClockLook::kSegments; s++) {
            const float w = 2.0f * swell(flow + 0.64f * across(d, s) + 0.40f * (1.0f - kSegY[s])) - 1.0f;
            const float turns = minutes ? 0.83f + 0.06f * w : 0.07f + 0.07f * w;
            look.digit[d][s] = to_colour(hue_rgb(turns, 1.0f));
        }
    }

    const float creep = phase(now_ms, 30000);
    for (int i = 0; i < ClockLook::kRing; i++) {
        const float w = swell(2.0f * static_cast<float>(i) / ClockLook::kRing + creep);
        look.backdrop[i] = hue_rgb(0.01f + 0.06f * w, 0.20f + 0.14f * w);
    }
}

// How far across the box each pixel of the ring is: 0 at nine o'clock, 1 at
// three. A half plus half the sine of its angle.
constexpr float kRingAcross[ClockLook::kRing] = {
    0.500f, 0.629f, 0.750f, 0.854f, 0.933f, 0.983f, 1.000f, 0.983f, 0.933f, 0.854f, 0.750f, 0.629f,
    0.500f, 0.371f, 0.250f, 0.146f, 0.067f, 0.017f, 0.000f, 0.017f, 0.067f, 0.146f, 0.250f, 0.371f,
};

// A bright spot sweeping from one side of the clock to the other and back in
// three seconds: each pair's second colour where it is, its first, dimmer,
// everywhere else. The ring lights up on whichever side the spot has reached,
// in the hours' colour on the left and the minutes' on the right, the way the
// digits sit.
void scanner(const Theme &theme, uint32_t now_ms, ClockLook &look) {
    const float spot = fabsf(2.0f * phase(now_ms, 3000) - 1.0f);
    for (int d = 0; d < ClockLook::kDigits; d++) {
        for (int s = 0; s < ClockLook::kSegments; s++) {
            const float glow = clamp01(1.0f - 3.5f * fabsf(across(d, s) - spot));
            look.digit[d][s] = between(theme, d >= 2, glow);
        }
    }

    for (int i = 0; i < ClockLook::kRing; i++) {
        const float glow = clamp01(1.0f - 3.5f * fabsf(kRingAcross[i] - spot));
        const Rgb   colour = to_rgb(i < ClockLook::kRing / 2 ? theme.minutes2 : theme.hours2);
        look.backdrop[i] = colour.scaled(0.20f + 0.22f * glow);
    }
}

// How far round the colour wheel the minutes run ahead of the hours on the
// colour clock. The first clock had 0.15, but through the gamma curve the
// weaker channel all but goes out, and for some seconds of the hour — green
// against a yellowish green, blue against a bluish violet — that left the two
// alike. A fifth of the wheel keeps them apart.
constexpr float kClockLead = 0.20f;

// The colour tells the time. The hours go once round the colour wheel every
// hour with the minute hand — red on the hour, green at twenty past, blue at
// twenty to — and the minutes keep a fifth of the wheel ahead. The ring is
// the wheel itself, so the minute hand always points at the colour of the
// hours, and the hour hand is white to stand apart from it.
void colour_clock(float minute, ClockLook &look) {
    const float turns = minute / 60.0f;
    fill_digits(look, to_colour(hue_rgb(turns, 1.0f)), to_colour(hue_rgb(turns + kClockLead, 1.0f)));
    for (int i = 0; i < ClockLook::kRing; i++) {
        look.backdrop[i] = hue_rgb(static_cast<float>(i) / ClockLook::kRing, 0.28f);
    }
    look.minute_hand = hue_rgb(turns, 1.0f);
    look.hour_hand = {1.0f, 1.0f, 1.0f};
}

const Theme &theme_at(int index) {
    return kThemes[((index % kThemeCount) + kThemeCount) % kThemeCount];
}

}  // namespace

int clock_theme_count() { return kThemeCount; }

const char *clock_theme_name(int index) { return theme_at(index).name; }

bool clock_theme_animated(int index) { return moves(theme_at(index).effect); }

void clock_theme_look(int index, uint32_t now_ms, float minute, ClockLook &look) {
    const Theme &theme = theme_at(index);

    // What a still look is, and what a moving one starts from.
    fill_digits(look, theme.hours, theme.minutes);
    for (Rgb &pixel : look.backdrop) pixel = Rgb{};
    look.quarter_marks = true;
    look.tick = theme.tick;
    look.top = theme.top;
    look.hour_hand = theme.hour_hand;
    look.minute_hand = theme.minute_hand;
    look.second_hand = kSecondHand;

    switch (theme.effect) {
        case Effect::kPlain:
            return;
        case Effect::kTopDown:
        case Effect::kTwoTone:
        case Effect::kPerDigit:
            still_pattern(theme, look);
            return;
        case Effect::kSpace:
            // A dark sky keeps its marks, like the still looks.
            space(theme, now_ms, look);
            return;
        case Effect::kRainbow:     rainbow(now_ms, look); break;
        case Effect::kFire:        fire(now_ms, look); break;
        case Effect::kAurora:      aurora(now_ms, look); break;
        case Effect::kDisco:       disco(now_ms, look); break;
        case Effect::kWaves:       waves(theme, now_ms, look); break;
        case Effect::kLava:        lava(now_ms, look); break;
        case Effect::kScanner:     scanner(theme, now_ms, look); break;
        case Effect::kColourClock: colour_clock(minute, look); break;
    }

    // The rest light the whole ring, where a mark would be lost among the
    // colours. Twelve o'clock is the one pixel left dark instead.
    look.quarter_marks = false;
    look.tick = Rgb{};
    look.top = Rgb{};
}

}  // namespace app
