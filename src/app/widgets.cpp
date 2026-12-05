#include "app/widgets.hpp"

#include <cstring>

namespace app {
namespace {

struct Group {
    const char *tag;    // three columns, shown at the left of the strip
    const char *chars;
};

// Every printable ASCII character is reachable, because a WiFi password may
// contain any of them. The LCD's own font draws two of these oddly — a
// backslash appears as a yen sign and a tilde as an arrow — but what is typed
// is the real character.
constexpr Group kGroups[] = {
    {"abc", "abcdefghijklmnopqrstuvwxyz"},
    {"ABC", "ABCDEFGHIJKLMNOPQRSTUVWXYZ"},
    {"123", "0123456789"},
    {"#?!", " !?.,-_@#$%&*+=/:;'\"()<>[]{}\\|^`~"},
};
constexpr int kGroupCount = sizeof(kGroups) / sizeof(kGroups[0]);

constexpr int kSpecials = 2;      // done, delete
constexpr int kStripCol = 4;      // first column of the strip
constexpr int kStripLen = Screen::kCols - kStripCol;
constexpr int kCursorCol = 9;     // where the selected entry sits

}  // namespace

int wrap_index(int index, int turn, int count) {
    if (count <= 0) return 0;
    return (((index + turn) % count) + count) % count;
}

int clamp_add(int value, int delta, int lo, int hi) {
    const int v = value + delta;
    return v < lo ? lo : (v > hi ? hi : v);
}

void TextEntry::begin(const char *initial, int max_length) {
    max_length_ = max_length > kMaxLength ? kMaxLength : max_length;
    strncpy(text_, initial ? initial : "", static_cast<size_t>(max_length_));
    text_[max_length_] = '\0';
    length_ = static_cast<int>(strlen(text_));
    group_ = 0;
    // With something already typed, the likeliest next move is to accept it.
    index_ = length_ > 0 ? 0 : kSpecials;
}

int TextEntry::item_count() const {
    return kSpecials + static_cast<int>(strlen(kGroups[group_].chars));
}

char TextEntry::item_char(int index) const {
    return index < kSpecials ? '\0' : kGroups[group_].chars[index - kSpecials];
}

TextEntry::Result TextEntry::handle(const Input &in, Sounds &sounds) {
    if (in.hold) {
        sounds.play(Sound::kBack);
        return Result::kCancelled;
    }

    if (in.turn != 0) {
        index_ = wrap_index(index_, in.turn, item_count());
        sounds.tick(in.turn);
    }

    if (in.button) {
        group_ = (group_ + 1) % kGroupCount;
        index_ = kSpecials;
        sounds.play(Sound::kMode);
    }

    if (in.click) {
        if (index_ == 0) {
            sounds.play(Sound::kSelect);
            return Result::kDone;
        }
        if (index_ == 1) {
            if (length_ > 0) {
                text_[--length_] = '\0';
                sounds.play(Sound::kBack);
            } else {
                sounds.play(Sound::kError);
            }
        } else if (length_ < max_length_) {
            text_[length_++] = item_char(index_);
            text_[length_] = '\0';
            sounds.play(Sound::kSelect);
        } else {
            sounds.play(Sound::kError);
        }
    }
    return Result::kEditing;
}

void TextEntry::draw(Screen &screen) const {
    // Top line: the end of what has been typed, and an underscore where the
    // next character will go.
    char top[Screen::kCols + 1];
    const int room = Screen::kCols - 1;
    const int from = length_ > room ? length_ - room : 0;
    int       n = 0;
    for (int i = from; i < length_; i++) top[n++] = text_[i];
    top[n++] = '_';
    top[n] = '\0';
    screen.line(0, top);

    // Bottom line: the group's name, then the strip.
    screen.line(1, kGroups[group_].tag);
    const int count = item_count();
    for (int col = 0; col < kStripLen; col++) {
        const int item = wrap_index(index_, col - (kCursorCol - kStripCol), count);
        if (item == 0) {
            screen.put(kStripCol + col, 1, SYM_TICK);
        } else if (item == 1) {
            screen.put(kStripCol + col, 1, "<");
        } else {
            const char one[2] = {item_char(item), '\0'};
            screen.put(kStripCol + col, 1, one);
        }
    }
    screen.cursor(kCursorCol, 1);
}

}  // namespace app
