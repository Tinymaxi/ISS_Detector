#include "app/ring.hpp"

#include <cmath>

namespace app {

int Ring::physical(int pos) const {
    pos = ((pos % kCount) + kCount) % kCount;
    const int index = reversed_ ? offset_ - pos : offset_ + pos;
    return ((index % kCount) + kCount) % kCount;
}

void Ring::clear() {
    for (Rgb &c : buf_) c = Rgb{};
}

void Ring::set_dim(uint8_t level) {
    if (level == pixels_.after_gamma()) return;
    pixels_.set_after_gamma(level);
    have_last_ = false;  // send the frame again at the new level
}

void Ring::fill(const Rgb &c) {
    for (Rgb &p : buf_) p = c;
}

void Ring::set(int pos, const Rgb &c) { buf_[physical(pos)] = c; }

void Ring::add(int pos, const Rgb &c) {
    Rgb &p = buf_[physical(pos)];
    p.r += c.r;
    p.g += c.g;
    p.b += c.b;
}

void Ring::dot(float pos, const Rgb &c) {
    const float fl = floorf(pos);
    const float frac = pos - fl;
    const int   base = static_cast<int>(fl);
    add(base, c.scaled(1.0f - frac));
    if (frac > 0.0f) add(base + 1, c.scaled(frac));
}

void Ring::arc(float from, float length, const Rgb &c) {
    if (length <= 0.0f) return;
    if (length > kCount) length = kCount;
    const int   whole = static_cast<int>(length);
    const float part = length - static_cast<float>(whole);
    const int   start = static_cast<int>(floorf(from));
    for (int i = 0; i < whole; i++) add(start + i, c);
    if (part > 0.0f && whole < kCount) add(start + whole, c.scaled(part));
}

void Ring::set_physical(int index, const Rgb &c) {
    buf_[((index % kCount) + kCount) % kCount] = c;
}

bool Ring::show(bool force) {
    bool changed = force || !have_last_;
    for (int i = 0; i < kCount; i++) {
        const uint8_t r = to_byte(buf_[i].r * lift_), g = to_byte(buf_[i].g * lift_),
                      b = to_byte(buf_[i].b * lift_);
        if (r != last_[i][0] || g != last_[i][1] || b != last_[i][2]) changed = true;
        last_[i][0] = r;
        last_[i][1] = g;
        last_[i][2] = b;
    }
    if (!changed) return false;

    for (int i = 0; i < kCount; i++) {
        pixels_.set(static_cast<uint>(i), last_[i][0], last_[i][1], last_[i][2]);
    }
    pixels_.show();
    have_last_ = true;
    return true;
}

void Ring::describe(char out[kCount + 1]) const {
    // Read back in the order a person would: twelve o'clock first, clockwise.
    for (int pos = 0; pos < kCount; pos++) {
        const Rgb &c = buf_[physical(pos)];
        const float level = c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b);
        char        ch = '.';
        if (level > 0.6f) {
            ch = (c.r > 0.6f && c.g > 0.6f && c.b > 0.6f) ? 'W'
               : (c.r >= c.g && c.r >= c.b) ? 'R'
               : (c.g >= c.b) ? 'G' : 'B';
        } else if (level > 0.12f) {
            ch = (c.r >= c.g && c.r >= c.b) ? 'r' : (c.g >= c.b) ? 'g' : 'b';
        }
        out[pos] = ch;
    }
    out[kCount] = '\0';
}

}  // namespace app
