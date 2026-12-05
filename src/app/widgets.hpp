// The two pieces of interface that several screens need.

#pragma once

#include <cstdint>

#include "app/input.hpp"
#include "app/screen.hpp"
#include "app/sounds.hpp"

namespace app {

// Typing with a knob.
//
// The bottom line is a strip of characters that slides under a fixed, blinking
// cursor; turning the knob moves the strip, pressing it types the character
// under the cursor. The big button switches the strip between small letters,
// capitals, digits and symbols — a WiFi password is mostly a mix of the first
// three, and one long strip of ninety-five characters would take all evening.
//
// Every strip starts with the same two entries: a tick, which finishes, and
// "<", which rubs out the last character. Holding the knob down gives up.
//
// What has been typed is shown in clear on the top line. Hiding a password
// from the person typing it, one character per knob-click, helps nobody.
class TextEntry {
public:
    enum class Result { kEditing, kDone, kCancelled };

    static constexpr int kMaxLength = 64;

    void begin(const char *initial, int max_length);

    Result handle(const Input &in, Sounds &sounds);
    void   draw(Screen &screen) const;

    const char *text() const { return text_; }

private:
    int  item_count() const;
    char item_char(int index) const;  // 0 for the two special entries

    char text_[kMaxLength + 1] = {};
    int  length_ = 0;
    int  max_length_ = kMaxLength;
    int  group_ = 0;
    int  index_ = 2;  // entry under the cursor: 0 done, 1 delete, 2+ characters
};

// Moves a list position by a number of knob clicks, wrapping round the ends.
int wrap_index(int index, int turn, int count);

// Adds to a value and holds it inside [lo, hi].
int clamp_add(int value, int delta, int lo, int hi);

}  // namespace app
