// The sums for RECHNEN, and where their dots go on the ring.
//
// Seven levels, easiest first; Settings::math_level is the one chosen. A round
// is ten sums from one level, and every answer is a whole number from 1 to 20:
// enough to count on fingers and toes, and never more dots than the ring can
// show.
//
// The ring keeps the answer to itself while the knob is turning: the sum has
// to be worked out, not counted off the dots, so the knob is turned to the
// answer and pressed. Right, and the dots show why — the two numbers of a sum,
// what is left of a take-away, the groups of a times or a share. Wrong once,
// the box says which way it is off; wrong twice, it counts the answer out on
// the dots itself and goes on, so that nobody is left stuck.
//
// Nothing here touches the hardware, so it also compiles on the Mac, where
// tests/kids_host checks every level.

#pragma once

#include <cstdint>

namespace app {
namespace maths {

constexpr int kLevels = 7;
constexpr int kMaxAnswer = 20;
constexpr int kRound = 10;  // sums in a round

enum class Kind : uint8_t { kPlus, kMinus, kTimes, kDivide };

struct Problem {
    Kind kind = Kind::kPlus;
    int  a = 0;  // the first number: "a + b", "a - b", "a mal b", "a : b"
    int  b = 0;
    int  answer = 0;

    // How many dots the ring shows: for a take-away, all of the first number,
    // the ones taken away included; for a times, every one of the groups; for
    // a share, all that is shared out.
    int dots() const { return kind == Kind::kPlus ? a + b : kind == Kind::kTimes ? a * b : a; }

    // Which group the k-th dot is in, for its colour: the first or second
    // number of a sum, which of the `a` groups of a times, which of the `b`
    // shares of a share-out. A take-away is all one group.
    int group(int k) const {
        switch (kind) {
            case Kind::kPlus:   return k < a ? 0 : 1;
            case Kind::kTimes:  return k / b;
            case Kind::kDivide: return k / answer;
            default:            return 0;
        }
    }
};

// "Plus bis 10" and so on: fourteen columns at most, so that the menu has
// room for an arrow either side.
const char *level_name(int level);


// A small random-number generator whose state the caller keeps, so that the
// same seed gives the same sums — on the Mac, for the tests.
uint32_t next_random(uint32_t &state);

// A new sum for `level`, with every sum the level has as likely as any
// other, but none of the `recent_count` in `recent` (the round so far).
Problem make_problem(int level, uint32_t &state, const Problem *recent = nullptr, int recent_count = 0);

// Where the k-th thing counted (from 0) sits on the ring, counting from
// twelve o'clock clockwise: the dots in the order they are counted, and after
// the last of them the empty pixels beyond, for a count that has gone too
// far. The two numbers of a sum follow on without a gap — their colours tell
// them apart, and a dark pixel among lit ones looked like a broken LED; a
// take-away has the dots that are taken away last.
int ring_position(const Problem &p, int k);

}  // namespace maths
}  // namespace app
