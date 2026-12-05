// Host-side check of the clock's colour themes — runs on the Mac, not on the
// Pico.
//
// Nobody can look at an LED from here, so this works out what each theme puts
// on the pixels — through the same master brightness and gamma curve as
// drivers/neopixels.cpp — and holds it to the promises made at the top of
// src/app/clock_themes.hpp, for every theme, at every instant it samples and
// with the minute hand at every second of the hour:
//
//   the hours and the minutes are different colours, segment for segment;
//   every lit segment is bright enough to see;
//   twelve o'clock on the ring is the dark one;
//   the two hands differ from each other and stand out from what is behind;
//   no frame draws more than the driver's current budget.
//
//   ./run.sh        build and run; exits non-zero if anything fails

#include <cmath>
#include <cstdio>
#include <cstring>

#include "app/clock_themes.hpp"

using app::ClockLook;
using app::Colour;
using app::Rgb;

namespace {

// From drivers/neopixels.cpp and main.cpp. If those change, change these.
constexpr float kGamma = 2.6f;
constexpr int   kDigitMaster = 120;
constexpr int   kRingMaster = 255;
constexpr float kBudgetMa = 400.0f;
constexpr float kMaPerStep = 20.0f / 255.0f;
constexpr float kQuiescentMa = 1.0f;

// What counts as seen. Steps are the 0-255 duty that reaches the LED.
constexpr int   kMinLitSteps = 6;        // a digit segment's strongest channel
constexpr float kMinColourGap = 0.15f;   // between hours and minutes, see gap()
constexpr int   kMinBackdropSteps = 3;   // a full ring's dimmest pixel, so the dark one shows
constexpr int   kMinHandSteps = 200;
constexpr float kHandContrast = 8.0f;    // a hand against the brightest thing behind it

uint8_t g_gamma[256];

struct Led {
    int r, g, b;
    int peak() const { return r > g ? (r > b ? r : b) : (g > b ? g : b); }
    int sum() const { return r + g + b; }
    // Roughly how bright it looks: a WS2812's green die is far the strongest
    // to the eye and its blue the weakest.
    float light() const { return 0.25f * r + 0.62f * g + 0.13f * b; }
};

Led lit(Colour c, int master) {
    return {g_gamma[c.r * master / 255], g_gamma[c.g * master / 255], g_gamma[c.b * master / 255]};
}

Led lit(const Rgb &c, int master) { return lit(app::to_colour(c), master); }

// How different two colours are, leaving brightness out of it: the largest
// difference in the share any one channel has of the light. 0 is the same
// colour, 1 is red against blue.
float gap(const Led &a, const Led &b) {
    if (a.sum() == 0 || b.sum() == 0) return 0.0f;
    const float as = static_cast<float>(a.sum()), bs = static_cast<float>(b.sum());
    const float dr = fabsf(a.r / as - b.r / bs);
    const float dg = fabsf(a.g / as - b.g / bs);
    const float db = fabsf(a.b / as - b.b / bs);
    return dr > dg ? (dr > db ? dr : db) : (dg > db ? dg : db);
}

int g_failures = 0;

void fail(int theme, uint32_t now_ms, const char *what) {
    // One line per kind of failure per theme is enough to act on.
    static char seen[256][96];
    static int  seen_count = 0;
    char        key[96];
    snprintf(key, sizeof(key), "%d:%s", theme, what);
    for (int i = 0; i < seen_count; i++) {
        if (!strcmp(seen[i], key)) return;
    }
    if (seen_count < 256) strcpy(seen[seen_count++], key);
    g_failures++;
    printf("  FAIL  %-11s at %10lu ms: %s\n", app::clock_theme_name(theme),
           static_cast<unsigned long>(now_ms), what);
}

void check(int theme, uint32_t now_ms, float minute_hand) {
    static ClockLook look, again;
    app::clock_theme_look(theme, now_ms, minute_hand, look);
    app::clock_theme_look(theme, now_ms, minute_hand, again);
    if (memcmp(&look, &again, sizeof(look)) != 0) fail(theme, now_ms, "not the same twice");

    // --- the digits -------------------------------------------------------------
    Led   seg[ClockLook::kDigits][ClockLook::kSegments];
    float digits_ma = 0.0f;
    for (int d = 0; d < ClockLook::kDigits; d++) {
        for (int s = 0; s < ClockLook::kSegments; s++) {
            seg[d][s] = lit(look.digit[d][s], kDigitMaster);
            digits_ma += kQuiescentMa + seg[d][s].sum() * kMaPerStep;
            if (seg[d][s].peak() < kMinLitSteps) fail(theme, now_ms, "a segment too dim to see");
        }
    }
    // Every segment lit at once is 88:88 with all the dots: the worst there is.
    if (digits_ma > kBudgetMa) fail(theme, now_ms, "digits over the current budget");

    for (int h = 0; h < 2 * ClockLook::kSegments; h++) {
        for (int m = 0; m < 2 * ClockLook::kSegments; m++) {
            const Led &hour = seg[h / ClockLook::kSegments][h % ClockLook::kSegments];
            const Led &minute = seg[2 + m / ClockLook::kSegments][m % ClockLook::kSegments];
            if (gap(hour, minute) < kMinColourGap) {
                fail(theme, now_ms, "hours and minutes too alike");
            }
        }
    }

    // --- the ring ---------------------------------------------------------------
    Rgb ring[ClockLook::kRing];
    for (int i = 0; i < ClockLook::kRing; i++) ring[i] = look.backdrop[i];
    if (look.quarter_marks) {
        for (int q = 1; q < 4; q++) ring[q * 6] = look.tick;
    }
    ring[0] = look.top;

    const Led top = lit(look.top, kRingMaster);
    int       behind = 0;   // the brightest thing a hand could be standing on
    for (int i = 0; i < ClockLook::kRing; i++) {
        const Led px = lit(ring[i], kRingMaster);
        if (px.peak() > behind) behind = px.peak();
    }

    if (look.quarter_marks) {
        const Led tick = lit(look.tick, kRingMaster);
        if (top.peak() < 2) fail(theme, now_ms, "twelve o'clock mark too dim to see");
        if (tick.peak() < 2) fail(theme, now_ms, "quarter marks too dim to see");
        if (top.light() > 0.7f * tick.light()) {
            fail(theme, now_ms, "twelve o'clock not darker than the other marks");
        }
    } else {
        if (top.sum() != 0) fail(theme, now_ms, "twelve o'clock not dark on a full ring");
        for (int i = 1; i < ClockLook::kRing; i++) {
            if (lit(ring[i], kRingMaster).peak() < kMinBackdropSteps) {
                fail(theme, now_ms, "a second dark pixel on a full ring");
            }
        }
    }

    const Led hour = lit(look.hour_hand, kRingMaster);
    const Led minute = lit(look.minute_hand, kRingMaster);
    if (hour.peak() < kMinHandSteps || minute.peak() < kMinHandSteps) {
        fail(theme, now_ms, "a hand too dim");
    }
    if (gap(hour, minute) < kMinColourGap) fail(theme, now_ms, "the two hands too alike");
    if (static_cast<float>(hour.peak()) < kHandContrast * behind ||
        static_cast<float>(minute.peak()) < kHandContrast * behind) {
        fail(theme, now_ms, "a hand lost against the ring behind it");
    }

    // The most the ring can draw: all three hands on top of the three
    // brightest pixels, each hand whole on one pixel.
    Rgb worst[ClockLook::kRing];
    for (int i = 0; i < ClockLook::kRing; i++) worst[i] = ring[i];
    const Rgb *hands[3] = {&look.hour_hand, &look.minute_hand, &look.second_hand};
    for (int k = 0; k < 3; k++) {
        worst[3 + 5 * k].r += hands[k]->r;
        worst[3 + 5 * k].g += hands[k]->g;
        worst[3 + 5 * k].b += hands[k]->b;
    }
    float ring_ma = 0.0f;
    for (int i = 0; i < ClockLook::kRing; i++) {
        ring_ma += kQuiescentMa + lit(worst[i], kRingMaster).sum() * kMaPerStep;
    }
    if (ring_ma > kBudgetMa) fail(theme, now_ms, "ring over the current budget");
}

// The LCD can show plain characters and the three small umlauts; see
// app/screen.cpp. Sixteen columns.
bool name_fits(const char *name) {
    int columns = 0;
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(name); *p; p++) {
        if (*p >= 0x20 && *p < 0x7F) {
            columns++;
        } else if (*p == 0xC3 && (p[1] == 0xA4 || p[1] == 0xB6 || p[1] == 0xBC)) {
            columns++;
            p++;
        } else {
            return false;
        }
    }
    return columns >= 1 && columns <= 16;
}

void describe(int theme) {
    static ClockLook look;
    app::clock_theme_look(theme, 0, 0.0f, look);
    const Led h = lit(look.digit[0][0], kDigitMaster), m = lit(look.digit[2][0], kDigitMaster);
    const Led tick = lit(look.tick, kRingMaster), top = lit(look.top, kRingMaster);
    printf("  %2d  %-11s %s  hours %3d %3d %3d   minutes %3d %3d %3d   ", theme,
           app::clock_theme_name(theme), app::clock_theme_animated(theme) ? "moves" : "still",
           h.r, h.g, h.b, m.r, m.g, m.b);
    if (look.quarter_marks) {
        printf("marks %2d %2d %2d   twelve %2d %2d %2d\n", tick.r, tick.g, tick.b, top.r, top.g,
               top.b);
    } else {
        printf("full ring, twelve dark\n");
    }
}

// Where the minute hand stands for a sample. The wall clock has nothing to do
// with the millisecond counter, so this is any second of the hour: 37 and
// 3600 have no factor in common, so ten minutes of samples reach them all.
float minute_at(uint32_t now_ms) { return static_cast<float>(now_ms % 3600u) / 60.0f; }

}  // namespace

int main() {
    for (int i = 0; i < 256; i++) {
        g_gamma[i] = static_cast<uint8_t>(powf(i / 255.0f, kGamma) * 255.0f + 0.5f);
    }

    const int count = app::clock_theme_count();
    printf("%d themes; LED duty out of 255 at the start of each:\n", count);
    for (int theme = 0; theme < count; theme++) describe(theme);
    printf("\n");

    for (int theme = 0; theme < count; theme++) {
        if (!name_fits(app::clock_theme_name(theme))) fail(theme, 0, "name does not fit the LCD");

        // Ten minutes at an awkward step, so the samples walk through every
        // phase of every effect rather than landing on the same ones.
        for (uint32_t now = 0; now < 10u * 60u * 1000u; now += 37) check(theme, now, minute_at(now));

        // And where the millisecond counter is large, and where it wraps.
        const uint32_t far[] = {0x7FFFF000u, 0xFFFFF000u};
        for (uint32_t start : far) {
            for (uint32_t k = 0; k < 8192; k += 13) check(theme, start + k, minute_at(start + k));
        }
    }

    // An index from flash could be anything; it must still give a theme.
    static ClockLook a, b;
    app::clock_theme_look(count + 2, 1234, 20.0f, a);
    app::clock_theme_look(2, 1234, 20.0f, b);
    if (memcmp(&a, &b, sizeof(a)) != 0) fail(2, 1234, "an index past the end does not wrap");
    app::clock_theme_look(255, 1234, 20.0f, a);
    app::clock_theme_look(255 % count, 1234, 20.0f, b);
    if (memcmp(&a, &b, sizeof(a)) != 0) fail(255 % count, 1234, "index 255 does not wrap");

    if (g_failures == 0) {
        printf("all %d themes hold, every sample\n", count);
        return 0;
    }
    printf("\n%d kind(s) of failure\n", g_failures);
    return 1;
}
