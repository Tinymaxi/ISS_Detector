// The LCD, as the rest of the firmware sees it: two lines of sixteen
// characters that can simply be written to, as often as anyone likes.
//
// Underneath, every character costs a separate bit-banged I2C transfer of
// about half a millisecond, so rewriting both lines blocks the main loop for
// twenty — long enough to make the ring stutter and to lose track of a
// reaction-game press. This keeps a copy of what the display is showing and
// what it should be showing, and flush() sends only the cells that differ, a
// bounded number per call. Modes can then redraw their whole screen every
// frame and the bus sees only the digit that changed.
//
// Text is given as UTF-8 and translated on the way in. The controller has no
// umlauts, so ä, ö and ü — and a star, a bell, a degree sign, a little space
// station and a tick — are drawn into its eight user-definable glyphs. Those
// eight slots are the whole budget, which is why there is no capital umlaut
// and no ß; the strings in this firmware are written to avoid them.

#pragma once

#include <cstddef>
#include <cstdint>

#include "drivers/lcd1602_rgb.hpp"
#include "pico/stdlib.h"

namespace app {

// Symbols beyond plain ASCII that line() and put() understand.
#define SYM_STAR  "\xE2\x98\x85"      // ★ rating star
#define SYM_BELL  "\xE2\x99\xAA"      // ♪ alarm set
#define SYM_ISS   "\xE2\x97\x86"      // ◆ the station
#define SYM_TICK  "\xE2\x9C\x93"      // ✓ chosen / done
#define SYM_DEG   "\xC2\xB0"          // °

class Screen {
public:
    static constexpr int kCols = 16;
    static constexpr int kRows = 2;

    explicit Screen(drivers::Lcd1602Rgb &lcd) : lcd_(lcd) {}

    // Initialises the display and loads the glyphs. False if nothing answered;
    // the screen then stays quietly usable and poll() keeps looking for it.
    bool begin();

    bool present() const { return present_; }

    // The LCD driver underneath, for the serial console's report.
    const drivers::Lcd1602Rgb &lcd() const { return lcd_; }

    // Sends a backlight value straight away, for testing from the console.
    // It does not change what the screen thinks it last sent, so the running
    // box does not resend its own value over it until that changes.
    void backlight_test(uint8_t level) { lcd_.set_backlight(level, level, level); }
    void backlight_channels_test(uint8_t r, uint8_t g, uint8_t b) { lcd_.set_backlight_channels(r, g, b); }

    // Replaces a whole row, padding with spaces.
    void line(int row, const char *utf8);
    void linef(int row, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

    // The same, centred.
    void center(int row, const char *utf8);

    // Writes into a row from a column, leaving the rest of it alone.
    void put(int col, int row, const char *utf8);

    void clear();

    // Shows the controller's blinking cursor on a cell, or hides it (col < 0).
    void cursor(int col, int row);

    // Backlight colour. Sent only when it changes.
    // The backlight's colour. It glides there over about half a second, so
    // that going from one mode to the next is a fade, not a jump; `glide`
    // false goes there at once, for anything that flashes.
    void backlight(uint8_t r, uint8_t g, uint8_t b, bool glide = true);

    // Sends up to `max_cells` changed characters. Call every loop.
    void flush(int max_cells = 6);

    // Notices a display that was unplugged or plugged in while running, and
    // brings it back without a reset. Call every loop; it rate-limits itself.
    void poll();

    // The wanted contents of a row as UTF-8, for the serial console.
    void row_text(int row, char *out, size_t len) const;

    // How many columns a UTF-8 string will occupy.
    static int columns(const char *utf8);

private:
    static uint8_t decode(const char *&p);
    void           load_glyphs();
    void           invalidate();

    drivers::Lcd1602Rgb &lcd_;
    bool                 present_ = false;

    uint8_t want_[kRows][kCols];
    uint8_t shown_[kRows][kCols];

    int  cursor_col_ = -1, cursor_row_ = 0;
    int  cursor_shown_col_ = -1, cursor_shown_row_ = 0;
    bool cursor_dirty_ = false;

    uint8_t  bl_r_ = 0, bl_g_ = 0, bl_b_ = 0;  // where the backlight is going
    uint8_t  bl_shown_[3] = {0, 0, 0};          // and where it is
    bool     bl_dirty_ = false;                 // to be sent again even if unchanged
    uint32_t bl_step_ms_ = 0;

    absolute_time_t next_probe_{};
};

}  // namespace app
