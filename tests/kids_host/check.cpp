// Host-side check of RECHNEN's sums and WITZE's jokes — runs on the Mac, not
// on the Pico.
//
// The sums: for every level, a couple of hundred thousand of them, each held
// to what src/app/math_problems.hpp promises —
//
//   the answer is right, and between 1 and 20;
//   the numbers are the level's (plus to ten, minus from eleven to twenty,
//   times and shares to twenty...);
//   no sum comes twice running;
//   every answer the level can have does come up;
//   the dots, and a count that runs past them, fit on the ring, with the gap
//   between a sum's two numbers left dark, and the groups of a times or a
//   share each the size they should be.
//
// The jokes: every question and answer wraps into at most four lines of
// sixteen columns, loses nothing on the way, and uses only characters the LCD
// can show — no ß, no capital umlauts, no curly quotes.
//
//   ./run.sh          build and run; exits non-zero if anything fails
//   ./run.sh -v       ...and print every joke the way the LCD will

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "app/jokes.hpp"
#include "app/math_problems.hpp"

namespace maths = app::maths;
namespace jokes = app::jokes;

namespace {

constexpr int kRingPixels = 24;  // board::RING_PIXELS
constexpr int kLcdColumns = 16;
constexpr int kSamples = 200000;

int g_failures = 0;

void fail(const char *what, const std::string &detail) {
    if (g_failures < 40) printf("FAIL  %s: %s\n", what, detail.c_str());
    g_failures++;
}

// Whether the LCD can show every character of `s`, and how many columns it
// takes. The controller's own ROM has ASCII but for a yen sign where the
// backslash should be and arrows for the tilde and DEL; app/screen.cpp draws
// ä, ö and ü itself. Nothing else is on offer.
bool lcd_text(const char *s, int *columns, std::string *bad) {
    int  n = 0;
    bool ok = true;
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(s); *p;) {
        if (*p < 0x80) {
            if (*p < 0x20 || *p == 0x5C || *p >= 0x7E) {
                ok = false;
                if (bad) *bad += static_cast<char>(*p);
            }
            p++;
        } else if (p[0] == 0xC3 && (p[1] == 0xA4 || p[1] == 0xB6 || p[1] == 0xBC)) {
            p += 2;  // ä ö ü
        } else {
            ok = false;
            const unsigned char *start = p;
            p++;
            while ((*p & 0xC0) == 0x80) p++;
            if (bad) bad->append(reinterpret_cast<const char *>(start), static_cast<size_t>(p - start));
        }
        n++;
    }
    if (columns) *columns = n;
    return ok;
}

std::string describe(const maths::Problem &p) {
    char buf[64];
    const char *kind = p.kind == maths::Kind::kPlus    ? "plus"
                       : p.kind == maths::Kind::kMinus ? "minus"
                       : p.kind == maths::Kind::kTimes ? "times"
                                                       : "divide";
    snprintf(buf, sizeof buf, "%s a=%d b=%d answer=%d", kind, p.a, p.b, p.answer);
    return buf;
}

// Whether `p` is one of the sums `level` asks.
bool belongs(int level, const maths::Problem &p) {
    using maths::Kind;
    const bool times = p.kind == Kind::kTimes && p.a >= 2 && p.b >= 2 && p.a * p.b <= 20;
    const bool divide = p.kind == Kind::kDivide && p.b >= 2 && p.answer >= 2 && p.a == p.b * p.answer && p.a <= 20;
    switch (level) {
        case 0: return p.kind == Kind::kPlus && p.answer <= 10;
        case 1: return p.kind == Kind::kMinus && p.a <= 10;
        case 2: return p.kind == Kind::kPlus && p.answer >= 11 && p.answer <= 20;
        case 3: return p.kind == Kind::kMinus && p.a >= 11 && p.a <= 20;
        case 4: return times;
        case 5: return divide;
        default:
            return (p.kind == Kind::kPlus && p.answer <= 20) || (p.kind == Kind::kMinus && p.a <= 20) || times ||
                   divide;
    }
}

// Every answer `level` can have, worked out from every sum it could ask.
void level_answers(int level, bool can[maths::kMaxAnswer + 1]) {
    using maths::Kind;
    for (int a = 0; a <= 20; a++) {
        for (int b = 1; b <= 20; b++) {
            const maths::Problem cands[] = {{Kind::kPlus, a, b, a + b},
                                            {Kind::kMinus, a, b, a - b},
                                            {Kind::kTimes, a, b, a * b},
                                            {Kind::kDivide, a, b, a % b == 0 ? a / b : -1}};
            for (const maths::Problem &p : cands) {
                if (p.a >= 1 && p.answer >= 1 && p.answer <= maths::kMaxAnswer && belongs(level, p)) can[p.answer] = true;
            }
        }
    }
}

void check_sums() {
    using maths::Kind;

    for (int level = 0; level < maths::kLevels; level++) {
        const char *name = maths::level_name(level);
        int         cols = 0;
        std::string bad;
        if (!lcd_text(name, &cols, &bad)) fail("level name", std::string(name) + " has " + bad);
        if (cols > kLcdColumns - 2) fail("level name", std::string(name) + " leaves no room for the arrows");

        bool can[maths::kMaxAnswer + 1] = {};
        level_answers(level, can);
        bool     seen[maths::kMaxAnswer + 1] = {};
        bool     seen_kind[4] = {};
        uint32_t rng = 12345u + static_cast<uint32_t>(level);
        maths::Problem previous;
        for (int i = 0; i < kSamples; i++) {
            const maths::Problem p = maths::make_problem(level, rng, i > 0 ? &previous : nullptr, i > 0 ? 1 : 0);
            const std::string    what = std::string(name) + ": " + describe(p);

            if (!belongs(level, p)) fail("not this level's", what);
            if (p.answer < 1 || p.answer > maths::kMaxAnswer) fail("answer out of range", what);
            switch (p.kind) {
                case Kind::kPlus:
                    if (p.a < 1 || p.b < 1 || p.a + p.b != p.answer) fail("sum wrong", what);
                    break;
                case Kind::kMinus:
                    if (p.b < 1 || p.a - p.b != p.answer) fail("take-away wrong", what);
                    break;
                case Kind::kTimes:
                    if (p.a * p.b != p.answer) fail("times wrong", what);
                    break;
                case Kind::kDivide:
                    if (p.b < 1 || p.b * p.answer != p.a) fail("share wrong", what);
                    break;
            }
            seen_kind[static_cast<int>(p.kind)] = true;
            if (i > 0 && p.kind == previous.kind && p.a == previous.a && p.b == previous.b) {
                fail("the same sum twice running", what);
            }
            if (p.answer >= 1 && p.answer <= maths::kMaxAnswer) seen[p.answer] = true;

            // The ring: every dot, and a count that goes on to the largest
            // answer the knob allows, on a pixel of its own.
            bool used[kRingPixels] = {};
            const int last = p.dots() > maths::kMaxAnswer ? p.dots() : maths::kMaxAnswer;
            for (int k = 0; k < last; k++) {
                const int pos = maths::ring_position(p, k);
                if (pos < 0 || pos >= kRingPixels) {
                    fail("off the ring", what + " count " + std::to_string(k + 1));
                    break;
                }
                if (used[pos]) fail("two things on one pixel", what);
                used[pos] = true;
            }
            if (p.kind == Kind::kPlus) {
                // The gap: nothing counted lands on it before the dots are done.
                for (int k = 0; k < p.dots(); k++) {
                    if (maths::ring_position(p, k) == p.a) fail("the gap has a dot on it", what);
                }
            }
            if (p.kind == Kind::kTimes || p.kind == Kind::kDivide) {
                // The groups: as many as there should be, each as big. For a
                // share, the first group is the answer, which is what the
                // box counts out on a second wrong try.
                const int groups = p.kind == Kind::kTimes ? p.a : p.b;
                const int size = p.kind == Kind::kTimes ? p.b : p.answer;
                int       in[maths::kMaxAnswer + 1] = {};
                for (int k = 0; k < p.dots(); k++) {
                    const int g = p.group(k);
                    if (g < 0 || g >= groups) fail("a dot outside the groups", what);
                    else in[g]++;
                }
                for (int g = 0; g < groups; g++) {
                    if (in[g] != size) fail("a group the wrong size", what);
                }
            }

            // What the LCD writes: "19 + 1 = 20", "10 mal 2 = 20", "20 : 10 = 2".
            char text[48];
            const char *sign = p.kind == Kind::kPlus    ? "+"
                               : p.kind == Kind::kMinus ? "-"
                               : p.kind == Kind::kTimes ? "mal"
                                                        : ":";
            snprintf(text, sizeof text, "%d %s %d = %d", p.a, sign, p.b, p.answer);
            if (static_cast<int>(strlen(text)) > kLcdColumns) fail("too long for the LCD", text);

            previous = p;
        }

        int lo = 0, hi = 0;
        for (int a = 1; a <= maths::kMaxAnswer; a++) {
            if (can[a] && !seen[a]) fail("an answer never comes up", std::string(name) + ": " + std::to_string(a));
            if (seen[a] && !can[a]) fail("an answer the level should not have", std::string(name) + ": " + std::to_string(a));
            if (can[a] && lo == 0) lo = a;
            if (can[a]) hi = a;
        }

        // Every sum the level has, about as often as every other: no 1 + 1
        // five times as often as 4 + 5.
        {
            static int tally[4][maths::kMaxAnswer + 1][maths::kMaxAnswer + 1];
            memset(tally, 0, sizeof tally);
            uint32_t r = 777u + static_cast<uint32_t>(level);
            for (int i = 0; i < kSamples; i++) {
                const maths::Problem p = maths::make_problem(level, r);
                tally[static_cast<int>(p.kind)][p.a][p.b]++;
            }
            // Within each kind of sum: the mixed level gives each kind a
            // quarter of the time, however many sums of it there are.
            int kinds = 0;
            for (auto &kind : tally) {
                int most = 0, least = kSamples, sums = 0, total = 0;
                for (auto &row : kind) {
                    for (int n : row) {
                        if (n == 0) continue;
                        sums++;
                        total += n;
                        if (n > most) most = n;
                        if (n < least) least = n;
                    }
                }
                if (sums == 0) continue;
                kinds += sums;
                // Counted by chance, each wanders round its expected count by
                // about the square root of it; five times that is not chance.
                const double expected = static_cast<double>(total) / sums;
                const double allowed = 5.0 * sqrt(expected);
                if (most > expected + allowed || least < expected - allowed) {
                    fail("some sums far likelier than others",
                         std::string(name) + ": " + std::to_string(most) + " against " + std::to_string(least));
                }
            }
            printf("      %d different sums in %d\n", kinds, kSamples);
        }

        // A round never asks the same sum twice.
        {
            uint32_t r = 4242u + static_cast<uint32_t>(level);
            int      repeats = 0;
            const int rounds = 20000;
            for (int round = 0; round < rounds; round++) {
                maths::Problem asked[maths::kRound];
                for (int i = 0; i < maths::kRound; i++) {
                    asked[i] = maths::make_problem(level, r, asked, i);
                    for (int k = 0; k < i; k++) {
                        if (asked[k].kind == asked[i].kind && asked[k].a == asked[i].a && asked[k].b == asked[i].b) {
                            repeats++;
                        }
                    }
                }
            }
            if (repeats > 0) {
                fail("a sum twice in a round", std::string(name) + ": " + std::to_string(repeats) + " times in " +
                                                   std::to_string(rounds) + " rounds");
            }
        }
        if (level == maths::kLevels - 1 && !(seen_kind[0] && seen_kind[1] && seen_kind[2] && seen_kind[3])) {
            fail("the last level does not mix all four", name);
        }
        printf("ok    %-14s answers %2d to %2d\n", name, lo, hi);
    }
}

// A joke's text through wrap(), held to the LCD; returns the lines it took.
int check_text(const char *what, const char *text, bool verbose) {
    const std::string label = std::string(what) + " \"" + text + "\"";

    int         cols = 0;
    std::string bad;
    if (!lcd_text(text, &cols, &bad)) fail("not on the LCD", label + " has " + bad);
    const size_t len = strlen(text);
    if (len == 0 || text[0] == ' ' || text[len - 1] == ' ' || strstr(text, "  ") != nullptr) {
        fail("spaces", label);
    }

    char      lines[jokes::kMaxLines][jokes::kLineBytes];
    const int n = jokes::wrap(text, jokes::kWidth, lines, jokes::kMaxLines);
    if (n < 1) {
        fail("does not fit", label);
        return 0;
    }
    std::string joined;
    for (int i = 0; i < n; i++) {
        int line_cols = 0;
        lcd_text(lines[i], &line_cols, nullptr);
        if (line_cols > kLcdColumns || line_cols == 0) fail("a bad line", label + " -> \"" + lines[i] + "\"");
        if (i > 0) joined += ' ';
        joined += lines[i];
        if (verbose) printf("      |%-*s|\n", kLcdColumns + static_cast<int>(strlen(lines[i])) - line_cols, lines[i]);
    }
    if (joined != text) fail("lost something", label + " came back as \"" + joined + "\"");
    return n;
}

void check_jokes(bool verbose) {
    const int count = jokes::count();
    if (count < 1 || count > jokes::kMaxJokes) fail("joke count", std::to_string(count));

    int most = 0, long_ones = 0;
    for (int i = 0; i < count; i++) {
        const jokes::Joke &j = jokes::get(i);
        if (verbose) printf("  %2d\n", i);
        const int q = check_text("question", j.question, verbose);
        if (verbose) printf("      ...\n");
        const int a = check_text("answer", j.answer, verbose);
        if (q > most) most = q;
        if (a > most) most = a;
        if (q > 2 || a > 2) long_ones++;

        const size_t ql = strlen(j.question), al = strlen(j.answer);
        if (ql > 0 && j.question[ql - 1] != '?') fail("a question without a question mark", j.question);
        if (al > 0 && strchr("!.?", j.answer[al - 1]) == nullptr) fail("an answer that trails off", j.answer);
        for (int k = 0; k < i; k++) {
            if (strcmp(jokes::get(k).question, j.question) == 0) fail("told twice", j.question);
        }
    }
    printf("ok    %d jokes; the longest part takes %d lines, %d jokes need more than one screen\n", count, most,
           long_ones);

    // wrap() itself, on the edges.
    char lines[jokes::kMaxLines][jokes::kLineBytes];
    if (jokes::wrap("Sechzehn Zeichen", 16, lines, 1) != 1) fail("wrap", "exactly sixteen columns");
    if (jokes::wrap("Siebzehn Zeichen!", 16, lines, 1) != -1) fail("wrap", "seventeen in one line");
    if (jokes::wrap("Donaudampfschifffahrt", 16, lines, 4) != -1) fail("wrap", "a word longer than a line");
    if (jokes::wrap("Grösser über Tür", 16, lines, 1) != 1) fail("wrap", "umlauts count one column each");
    if (jokes::wrap("", 16, lines, 4) != 0) fail("wrap", "nothing is no lines");
}

}  // namespace

int main(int argc, char **argv) {
    const bool verbose = argc > 1 && strcmp(argv[1], "-v") == 0;
    check_sums();
    check_jokes(verbose);
    if (g_failures > 0) {
        printf("\n%d FAILED\n", g_failures);
        return 1;
    }
    printf("\nall good\n");
    return 0;
}
