// The sums for RECHNEN, and where their dots go on the ring.
//
// Six levels, easiest first; Settings::math_level is the one chosen. A round
// is ten sums from one level, and every answer is a whole number from 1 to 20:
// enough to count on fingers and toes, and never more dots than the ring can
// show with a dark pixel between the two numbers of a sum.
//
// The first three levels light the dots up one by one as the knob turns, so a
// child who cannot add yet can count instead. The next two show the dots but
// leave the counting to the child, and the last asks for it in the head. A
// wrong answer brings the dots, and the counting along, back as help.
//
// Nothing here touches the hardware, so it also compiles on the Mac, where
// tests/kids_host checks every level.

#pragma once

#include <cstdint>

namespace app {
namespace maths {

constexpr int kLevels = 6;
constexpr int kMaxAnswer = 20;
constexpr int kRound = 10;  // sums in a round

enum class Kind : uint8_t { kCount, kPlus, kMinus };

struct Problem {
    Kind kind = Kind::kCount;
    int  a = 0;  // the dots to count, or the first number
    int  b = 0;  // the second number; 0 when counting
    int  answer = 0;

    // How many dots the ring shows: for a take-away, all of the first number,
    // the ones taken away included.
    int dots() const { return kind == Kind::kPlus ? a + b : a; }
};

// "Plus bis 10" and so on: fourteen columns at most, so that the menu has
// room for an arrow either side.
const char *level_name(int level);

// Whether the dots light up one by one as the knob counts, and whether they
// are shown at all, before a wrong answer brings both as help.
bool counts_along(int level);
bool shows_dots(int level);

// A small random-number generator whose state the caller keeps, so that the
// same seed gives the same sums — on the Mac, for the tests.
uint32_t next_random(uint32_t &state);

// A new sum for `level`, with every sum the level has as likely as any
// other, but none of the `recent_count` in `recent` (the round so far).
Problem make_problem(int level, uint32_t &state, const Problem *recent = nullptr, int recent_count = 0);

// Where the k-th thing counted (from 0) sits on the ring, counting from
// twelve o'clock clockwise: the dots in the order they are counted, and after
// the last of them the empty pixels beyond, for a count that has gone too
// far. A sum's second number starts one pixel after its first, so the two can
// be told apart; a take-away has the dots that are taken away last.
int ring_position(const Problem &p, int k);

}  // namespace maths
}  // namespace app
