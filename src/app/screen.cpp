#include "app/screen.hpp"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "drivers/i2c_bus.hpp"

namespace app {
namespace {

constexpr uint32_t kProbeIntervalMs = 5000;

// The backlight's glide: a step every frame, so a full swing takes about
// half a second.
constexpr uint32_t kGlideStepMs = 40;
constexpr int      kGlideStep = 24;

// The colours the modes ask for are soft — amber, sky blue, pale green —
// and on this backlight soft looks washed out. So each is made deeper on
// the way: most of what the three channels share (the white in it) is taken
// out, and what is left turned up until the strongest channel is full.
// Greys and white stay as they are; they are meant as white.
constexpr int   kGreyBelow = 40;     // no stronger tint than this: leave it
constexpr float kTakeWhite = 0.85f;  // how much of the shared white goes

void intensify(uint8_t &r, uint8_t &g, uint8_t &b) {
    const int lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
    const int hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
    if (hi - lo < kGreyBelow) return;
    const float white = kTakeWhite * static_cast<float>(lo);
    const float k = 255.0f / (static_cast<float>(hi) - white);
    auto deepen = [&](uint8_t v) {
        const float out = (static_cast<float>(v) - white) * k + 0.5f;
        return static_cast<uint8_t>(out < 0.0f ? 0.0f : out > 255.0f ? 255.0f : out);
    };
    r = deepen(r);
    g = deepen(g);
    b = deepen(b);
}

uint8_t toward(uint8_t from, uint8_t to) {
    if (from < to) return static_cast<uint8_t>(to - from > kGlideStep ? from + kGlideStep : to);
    return static_cast<uint8_t>(from - to > kGlideStep ? from - kGlideStep : to);
}

// Character codes of the eight user glyphs.
enum Glyph : uint8_t {
    kGlyphAe = 0,
    kGlyphOe = 1,
    kGlyphUe = 2,
    kGlyphStar = 3,
    kGlyphBell = 4,
    kGlyphDegree = 5,
    kGlyphIss = 6,
    kGlyphTick = 7,
};

// Five dots wide, eight rows, top first; bit 4 is the left-hand column. The
// bottom row is normally left empty because that is where the cursor draws.
constexpr uint8_t kGlyphs[8][8] = {
    {0x0A, 0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0F, 0x00},  // ä
    {0x0A, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E, 0x00},  // ö
    {0x0A, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D, 0x00},  // ü
    {0x04, 0x04, 0x1F, 0x0E, 0x0E, 0x1B, 0x11, 0x00},  // star
    {0x04, 0x0E, 0x0E, 0x0E, 0x1F, 0x00, 0x04, 0x00},  // bell
    {0x0C, 0x12, 0x12, 0x0C, 0x00, 0x00, 0x00, 0x00},  // degree
    {0x00, 0x1B, 0x1B, 0x1F, 0x1B, 0x1B, 0x00, 0x00},  // station: two solar wings on a truss
    {0x00, 0x01, 0x02, 0x14, 0x08, 0x00, 0x00, 0x00},  // tick
};

struct Mapping {
    uint32_t codepoint;
    uint8_t  code;
};

constexpr Mapping kMappings[] = {
    {0x00E4, kGlyphAe},   {0x00F6, kGlyphOe},  {0x00FC, kGlyphUe},
    // Capitals borrow the small glyph. Wrong, but legible, and better than a
    // blank — the strings avoid needing them.
    {0x00C4, kGlyphAe},   {0x00D6, kGlyphOe},  {0x00DC, kGlyphUe},
    {0x2605, kGlyphStar}, {0x266A, kGlyphBell}, {0x00B0, kGlyphDegree},
    {0x25C6, kGlyphIss},  {0x2713, kGlyphTick},
};

// And back again, for printing the screen on the serial console.
const char *glyph_utf8(uint8_t code) {
    static const char *const k[8] = {"\xC3\xA4", "\xC3\xB6", "\xC3\xBC", SYM_STAR,
                                     SYM_BELL,   SYM_DEG,    SYM_ISS,    SYM_TICK};
    return code < 8 ? k[code] : "?";
}

}  // namespace

// Takes one character off the front of a UTF-8 string and returns the code
// the display uses for it. Anything unknown becomes a question mark, so a
// stray character shows up as one wrong cell rather than a shifted line.
uint8_t Screen::decode(const char *&p) {
    const uint8_t c = static_cast<uint8_t>(*p);
    if (c < 0x80) {
        p++;
        return c < 0x20 ? ' ' : c;
    }

    uint32_t cp = 0;
    int      extra = 0;
    if ((c & 0xE0) == 0xC0) {
        cp = c & 0x1F;
        extra = 1;
    } else if ((c & 0xF0) == 0xE0) {
        cp = c & 0x0F;
        extra = 2;
    } else if ((c & 0xF8) == 0xF0) {
        cp = c & 0x07;
        extra = 3;
    } else {
        p++;
        return '?';
    }
    p++;
    for (int i = 0; i < extra; i++) {
        if ((static_cast<uint8_t>(*p) & 0xC0) != 0x80) return '?';  // cut short
        cp = (cp << 6) | (static_cast<uint8_t>(*p) & 0x3F);
        p++;
    }

    for (const Mapping &m : kMappings) {
        if (m.codepoint == cp) return m.code;
    }
    return '?';
}

int Screen::columns(const char *utf8) {
    int n = 0;
    while (*utf8) {
        decode(utf8);
        n++;
    }
    return n;
}

void Screen::load_glyphs() {
    for (uint8_t slot = 0; slot < 8; slot++) lcd_.define_glyph(slot, kGlyphs[slot]);
}

void Screen::invalidate() {
    // 0xFF is never wanted, so every cell reads as different and is resent.
    memset(shown_, 0xFF, sizeof(shown_));
    cursor_dirty_ = true;
    bl_dirty_ = true;
}

bool Screen::begin() {
    memset(want_, ' ', sizeof(want_));
    invalidate();
    present_ = lcd_.init();
    if (present_) load_glyphs();
    next_probe_ = make_timeout_time_ms(kProbeIntervalMs);
    return present_;
}

void Screen::line(int row, const char *utf8) {
    if (row < 0 || row >= kRows) return;
    int col = 0;
    while (*utf8 && col < kCols) want_[row][col++] = decode(utf8);
    while (col < kCols) want_[row][col++] = ' ';
}

void Screen::linef(int row, const char *fmt, ...) {
    char    buf[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    line(row, buf);
}

void Screen::center(int row, const char *utf8) {
    if (row < 0 || row >= kRows) return;
    const int n = columns(utf8);
    int       col = n >= kCols ? 0 : (kCols - n) / 2;
    for (int i = 0; i < col; i++) want_[row][i] = ' ';
    while (*utf8 && col < kCols) want_[row][col++] = decode(utf8);
    while (col < kCols) want_[row][col++] = ' ';
}

void Screen::put(int col, int row, const char *utf8) {
    if (row < 0 || row >= kRows || col < 0) return;
    while (*utf8 && col < kCols) want_[row][col++] = decode(utf8);
}

void Screen::clear() { memset(want_, ' ', sizeof(want_)); }

void Screen::cursor(int col, int row) {
    if (col >= kCols) col = kCols - 1;
    if (row < 0 || row >= kRows) row = 0;
    if (col != cursor_col_ || row != cursor_row_) {
        cursor_col_ = col;
        cursor_row_ = row;
        cursor_dirty_ = true;
    }
}

void Screen::backlight(uint8_t r, uint8_t g, uint8_t b, bool glide) {
    intensify(r, g, b);
    bl_r_ = r;
    bl_g_ = g;
    bl_b_ = b;
    if (!glide && (bl_shown_[0] != r || bl_shown_[1] != g || bl_shown_[2] != b)) {
        bl_shown_[0] = r;
        bl_shown_[1] = g;
        bl_shown_[2] = b;
        bl_dirty_ = true;
    }
}

void Screen::flush(int max_cells) {
    if (!present_) return;

    const bool     gliding = bl_shown_[0] != bl_r_ || bl_shown_[1] != bl_g_ || bl_shown_[2] != bl_b_;
    const uint32_t now = to_ms_since_boot(get_absolute_time());
    if (gliding && now - bl_step_ms_ >= kGlideStepMs) {
        bl_step_ms_ = now;
        bl_shown_[0] = toward(bl_shown_[0], bl_r_);
        bl_shown_[1] = toward(bl_shown_[1], bl_g_);
        bl_shown_[2] = toward(bl_shown_[2], bl_b_);
        bl_dirty_ = true;
    }
    if (bl_dirty_) {
        lcd_.set_backlight(bl_shown_[0], bl_shown_[1], bl_shown_[2]);
        bl_dirty_ = false;
    }

    // The controller's address moves on by itself after each character, so a
    // run of changed cells needs only one positioning command. `at` tracks
    // where the controller thinks it is.
    int  sent = 0;
    int  at_row = -1, at_col = -1;
    bool wrote = false;
    for (int row = 0; row < kRows && sent < max_cells; row++) {
        for (int col = 0; col < kCols && sent < max_cells; col++) {
            if (want_[row][col] == shown_[row][col]) continue;
            if (row != at_row || col != at_col) {
                lcd_.set_cursor(static_cast<uint8_t>(col), static_cast<uint8_t>(row));
            }
            lcd_.write(want_[row][col]);
            shown_[row][col] = want_[row][col];
            at_row = row;
            at_col = col + 1;
            sent++;
            wrote = true;
        }
    }

    // Writing moved the controller's cursor, so if one is on show it has to
    // be put back; and a change of position or visibility is sent on its own.
    if (cursor_dirty_ || (wrote && cursor_col_ >= 0)) {
        const bool visible = cursor_col_ >= 0;
        if (cursor_dirty_ && (visible != (cursor_shown_col_ >= 0))) {
            lcd_.show_cursor(false, visible);
        }
        if (visible) {
            lcd_.set_cursor(static_cast<uint8_t>(cursor_col_), static_cast<uint8_t>(cursor_row_));
        }
        cursor_shown_col_ = cursor_col_;
        cursor_shown_row_ = cursor_row_;
        cursor_dirty_ = false;
    }
}

void Screen::poll() {
    if (!time_reached(next_probe_)) return;
    next_probe_ = make_timeout_time_ms(kProbeIntervalMs);

    // The module shows nothing at all until it has been initialised, so a
    // plug reseated while the box runs would otherwise look like a dead
    // display until the next power cycle.
    const bool answering = drivers::i2c_bus().probe(drivers::Lcd1602Rgb::kDefaultLcdAddr);
    if (answering && !present_) {
        present_ = lcd_.init();
        if (present_) {
            load_glyphs();
            cursor_shown_col_ = -1;
            invalidate();
            printf("lcd: appeared, initialised\n");
        }
    } else if (!answering && present_) {
        present_ = false;
        printf("lcd: gone\n");
    }
}

void Screen::row_text(int row, char *out, size_t len) const {
    size_t n = 0;
    if (len == 0) return;
    for (int col = 0; col < kCols; col++) {
        const uint8_t c = want_[row][col];
        if (c < 8) {
            const char *g = glyph_utf8(c);
            const size_t gl = strlen(g);
            if (n + gl + 1 > len) break;
            memcpy(out + n, g, gl);
            n += gl;
        } else {
            if (n + 2 > len) break;
            out[n++] = static_cast<char>((c >= 0x20 && c < 0x7F) ? c : '?');
        }
    }
    out[n] = '\0';
}

}  // namespace app
