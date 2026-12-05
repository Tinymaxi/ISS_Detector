#include "app/math_problems.hpp"

namespace app {
namespace maths {
namespace {

constexpr const char *kNames[kLevels] = {
    "Zählen bis 10", "Plus bis 10", "Minus bis 10", "Plus bis 20", "Minus bis 20", "Profi bis 20",
};

int clamp_level(int level) { return level < 0 ? 0 : level >= kLevels ? kLevels - 1 : level; }

// A whole number from `lo` to `hi`, both included.
int pick(uint32_t &state, int lo, int hi) {
    return lo + static_cast<int>(next_random(state) % static_cast<uint32_t>(hi - lo + 1));
}

Problem count(int n) { return {Kind::kCount, n, 0, n}; }
Problem plus(int a, int b) { return {Kind::kPlus, a, b, a + b}; }
Problem minus(int a, int b) { return {Kind::kMinus, a, b, a - b}; }

// Every pair of numbers that fits is as likely as any other. Picking the
// total first and then splitting it would make 1 + 1 come up five times as
// often as 4 + 5, and put a 1 in more than half of all sums to ten.
constexpr int kTries = 256;  // far more than ever needed; the dice are not loaded

// Two numbers, neither nought, adding up to between `lo` and `hi`.
Problem plus_to(uint32_t &s, int lo, int hi) {
    for (int i = 0; i < kTries; i++) {
        const int a = pick(s, 1, hi - 1), b = pick(s, 1, hi - 1);
        if (a + b >= lo && a + b <= hi) return plus(a, b);
    }
    return plus(lo / 2, lo - lo / 2);
}

// A take-away from a number between `lo` and `hi` that leaves at least one.
Problem minus_from(uint32_t &s, int lo, int hi) {
    for (int i = 0; i < kTries; i++) {
        const int a = pick(s, lo, hi), b = pick(s, 1, hi - 1);
        if (b < a) return minus(a, b);
    }
    return minus(lo, 1);
}

Problem any_problem(int level, uint32_t &s) {
    switch (level) {
        case 0:  return count(pick(s, 1, 10));
        case 1:  return plus_to(s, 2, 10);
        case 2:  return minus_from(s, 2, 10);
        case 3:  return plus_to(s, 11, 20);
        case 4:  return minus_from(s, 11, 20);
        default: return pick(s, 0, 1) == 0 ? plus_to(s, 2, 20) : minus_from(s, 2, 20);
    }
}

bool same(const Problem &x, const Problem &y) { return x.kind == y.kind && x.a == y.a && x.b == y.b; }

}  // namespace

const char *level_name(int level) { return kNames[clamp_level(level)]; }

bool counts_along(int level) { return clamp_level(level) <= 2; }

bool shows_dots(int level) { return clamp_level(level) <= 4; }

uint32_t next_random(uint32_t &state) {
    if (state == 0) state = 0x9E3779B9u;  // xorshift stays at nought for ever
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

Problem make_problem(int level, uint32_t &state, const Problem *recent, int recent_count) {
    level = clamp_level(level);
    // The same sum twice in a round looks like a mistake. Counting to ten
    // has only ten, so the last of a round may take a few dozen tries; if
    // even that is not enough, a repeat is better than no sum at all.
    Problem p = any_problem(level, state);
    for (int i = 0; i < kTries; i++) {
        bool seen = false;
        for (int k = 0; k < recent_count && !seen; k++) seen = same(p, recent[k]);
        if (!seen) break;
        p = any_problem(level, state);
    }
    return p;
}

int ring_position(const Problem &p, int k) { return p.kind == Kind::kPlus && k >= p.a ? k + 1 : k; }

}  // namespace maths
}  // namespace app
