#include "app/digits.hpp"

namespace app {
namespace {

constexpr int kPixelsPerDigit = static_cast<int>(board::PIXELS_PER_DIGIT);
constexpr int kDotOffset = 7;

static_assert(Digits::kSegments == kPixelsPerDigit, "one colour per pixel of a digit");

constexpr uint8_t kNumerals[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
constexpr uint8_t kDash = 0x40;

}  // namespace

// Bit 0 is segment a, bit 6 segment g. Seven segments cannot draw every
// letter, so this is the set that reads unambiguously; upper and lower case
// are distinct only where both exist (C/c, H/h, O/o, U/u).
uint8_t Digits::glyph(char c) {
    if (c >= '0' && c <= '9') return kNumerals[c - '0'];
    switch (c) {
        case 'A': case 'a': return 0x77;
        case 'B': case 'b': return 0x7C;
        case 'C': return 0x39;
        case 'c': return 0x58;
        case 'D': case 'd': return 0x5E;
        case 'E': case 'e': return 0x79;
        case 'F': case 'f': return 0x71;
        case 'G': case 'g': return 0x3D;
        case 'H': return 0x76;
        case 'h': return 0x74;
        case 'I': case 'i': return 0x06;
        case 'J': case 'j': return 0x1E;
        case 'L': case 'l': return 0x38;
        case 'N': case 'n': return 0x54;
        case 'O': return 0x3F;
        case 'o': return 0x5C;
        case 'P': case 'p': return 0x73;
        case 'R': case 'r': return 0x50;
        case 'S': case 's': return 0x6D;
        case 'T': case 't': return 0x78;
        case 'U': return 0x3E;
        case 'u': return 0x1C;
        case 'Y': case 'y': return 0x6E;
        case '-': return kDash;
        case '_': return 0x08;
        case '*': return 0x63;  // a small raised circle: degrees
        case '=': return 0x48;  // the middle and bottom bars
        case '?': return 0x53;  // a 2 without its bottom bar
        default:  return 0x00;
    }
}

void Digits::tint(int index, Colour c) {
    for (Colour &segment : col_[index]) segment = c;
}

void Digits::segments(int index, uint8_t bits) {
    if (index < 0 || index >= kDigits) return;
    bits_[index] = bits;
    tint(index, colour_);
}

void Digits::paint(const Colour colours[kDigits][kSegments]) {
    for (int d = 0; d < kDigits; d++) {
        for (int s = 0; s < kSegments; s++) col_[d][s] = colours[d][s];
    }
}

void Digits::clear() {
    for (int i = 0; i < kDigits; i++) {
        bits_[i] = 0;
        dots_[i] = false;
        chars_[i] = ' ';
    }
}

void Digits::dot(int index, bool on) {
    if (index < 0 || index >= kDigits) return;
    dots_[index] = on;
    tint(index, colour_);
}

void Digits::raw(int index, uint8_t bits, bool dot) {
    if (index < 0 || index >= kDigits) return;
    bits_[index] = bits & 0x7F;
    dots_[index] = dot;
    chars_[index] = '#';
    tint(index, colour_);
}

void Digits::text(const char *s) {
    clear();
    int pos = 0;
    for (; *s && pos <= kDigits; s++) {
        if (*s == '.') {
            if (pos > 0) dots_[pos - 1] = true;
            continue;
        }
        if (pos == kDigits) break;
        segments(pos, glyph(*s));
        chars_[pos] = *s;
        pos++;
    }
}

void Digits::number(int value, bool leading_zeros) {
    clear();
    const bool negative = value < 0;
    if (negative) value = -value;

    int limit = 1;
    for (int i = 0; i < kDigits; i++) limit *= 10;
    if (value >= (negative ? limit / 10 : limit)) {
        text("----");
        return;
    }

    int pos = kDigits - 1;
    do {
        segments(pos, kNumerals[value % 10]);
        chars_[pos] = static_cast<char>('0' + value % 10);
        value /= 10;
        pos--;
    } while (pos >= 0 && (value > 0 || leading_zeros));

    if (negative && pos >= 0) {
        segments(pos, kDash);
        chars_[pos] = '-';
    }
}

void Digits::pair(int left, int right, bool colon) {
    clear();
    if (left < 0) left = 0;
    if (right < 0) right = 0;
    const int v[4] = {(left / 10) % 10, left % 10, (right / 10) % 10, right % 10};
    for (int i = 0; i < kDigits && i < 4; i++) {
        if (i == 0 && v[0] == 0) continue;  // no leading zero
        segments(i, kNumerals[v[i]]);
        chars_[i] = static_cast<char>('0' + v[i]);
    }
    dot(1, colon);
}

void Digits::clock(int hours, int minutes, bool colon) {
    pair(hours, minutes, colon);
    if (minutes >= 0 && minutes < 10) {
        bits_[2] = 0;
        chars_[2] = ' ';
    }
}

void Digits::frame(uint8_t out[board::DIGIT_PIXELS][3]) const {
    for (uint i = 0; i < board::DIGIT_PIXELS; i++) out[i][0] = out[i][1] = out[i][2] = 0;
    for (int d = 0; d < kDigits; d++) {
        for (int s = 0; s < kSegments; s++) {
            const bool lit = s == kDotOffset ? dots_[d] : ((bits_[d] >> s) & 1) != 0;
            if (!lit) continue;
            const Colour &c = col_[d][s];
            uint8_t      *px = out[d * kPixelsPerDigit + s];
            px[0] = c.r;
            px[1] = c.g;
            px[2] = c.b;
        }
    }
}

bool Digits::show(bool force) {
    uint8_t frame[board::DIGIT_PIXELS][3];
    this->frame(frame);

    bool changed = force || !have_last_;
    for (uint i = 0; i < board::DIGIT_PIXELS && !changed; i++) {
        changed = frame[i][0] != last_[i][0] || frame[i][1] != last_[i][1] ||
                  frame[i][2] != last_[i][2];
    }
    if (!changed) return false;

    for (uint i = 0; i < board::DIGIT_PIXELS; i++) {
        last_[i][0] = frame[i][0];
        last_[i][1] = frame[i][1];
        last_[i][2] = frame[i][2];
        pixels_.set(i, frame[i][0], frame[i][1], frame[i][2]);
    }
    pixels_.show();
    have_last_ = true;
    return true;
}

void Digits::describe(char *out, size_t len) const {
    size_t n = 0;
    for (int d = 0; d < kDigits && n + 3 < len; d++) {
        out[n++] = bits_[d] ? chars_[d] : ' ';
        if (dots_[d]) out[n++] = '.';
    }
    if (len > 0) out[n < len ? n : len - 1] = '\0';
}

}  // namespace app
