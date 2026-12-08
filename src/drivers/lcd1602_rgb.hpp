// DFRobot Gravity LCD1602 RGB (DFR0464).
//
// Two I2C devices in one module:
//   0x3E  AiP31068 character controller — HD44780-style command set, but
//         reached over I2C with a leading control byte (0x80 = command,
//         0x40 = data) rather than parallel RS/E lines.
//   0x60  PCA9633 4-channel LED driver, running the RGB backlight — on v1.0
//         modules. Later ones carry a different three-channel driver at 0x2D,
//         with its own register order and no wake-up sequence.
//
// Both are sold as "DFR0464", with nothing on the box to tell them apart, so
// init() probes for the backlight rather than assuming. Getting this wrong
// costs you the backlight and nothing else: the text still goes to 0x3E, and
// an unlit LCD1602 looks exactly like a dead one.
//
// The initialisation sequence follows DFRobot's own library, including its
// oddities: the function-set command is sent four times with specific delays,
// which is what the controller wants after power-on.

#pragma once

#include <cstdint>

#include "drivers/soft_i2c.hpp"

namespace drivers {

class Lcd1602Rgb {
public:
    static constexpr uint8_t kDefaultLcdAddr = 0x3E;
    static constexpr uint8_t kDefaultRgbAddr = 0x60;
    static constexpr uint8_t kCols = 16;
    static constexpr uint8_t kRows = 2;

    Lcd1602Rgb(SoftI2C &bus, uint8_t lcd_addr = kDefaultLcdAddr,
               uint8_t rgb_addr = kDefaultRgbAddr);

    // Returns false if the character controller never acknowledged.
    bool init();

    void clear();
    void set_cursor(uint8_t col, uint8_t row);
    void print(const char *text);
    void print_at(uint8_t col, uint8_t row, const char *text);

    // Writes exactly kCols characters, padding with spaces, so a shorter line
    // erases whatever was there before without a full clear() flicker.
    void print_line(uint8_t row, const char *text);

    // One raw character code at the cursor, which then moves on a column.
    // Codes 0-7 are the user-defined glyphs.
    void write(uint8_t code);

    // Defines user glyph `slot` (0-7): eight rows of five bits, top row first,
    // bit 4 the leftmost dot. This leaves the controller pointing into glyph
    // memory, so position the cursor again before printing anything.
    void define_glyph(uint8_t slot, const uint8_t rows[8]);

    // The controller's own cursor, drawn at wherever set_cursor() last put it:
    // an underline, a blinking block, both or neither. Used to mark the
    // character being edited without redrawing the line.
    void show_cursor(bool underline, bool blink);

    void set_backlight(uint8_t r, uint8_t g, uint8_t b);

    // The three channels exactly as given, whichever chip is fitted — for
    // finding out from the console whether a 0x2D backlight has colours.
    void set_backlight_channels(uint8_t r, uint8_t g, uint8_t b);

    // Which backlight driver init() found, and where. kNone means the text
    // will appear but nothing will light it.
    enum class Backlight { kNone, kPca9633, kThreeChannel };
    Backlight backlight() const { return backlight_; }
    uint8_t   backlight_addr() const { return rgb_addr_; }

    // Whether the backlight chip acknowledged the last colour sent to it,
    // and what that colour was. For the serial console.
    bool    backlight_acked() const { return backlight_acked_; }
    uint8_t backlight_sent(int channel) const { return sent_[channel % 3]; }

    // Hue in degrees [0,360), full saturation and value. Convenient for the
    // mode-colour and gas-score displays later on.
    void set_backlight_hue(float hue_deg);

private:
    bool command(uint8_t value);
    bool write_char(uint8_t value);
    bool set_reg(uint8_t reg, uint8_t value);

    SoftI2C  &bus_;
    uint8_t   lcd_addr_;
    uint8_t   rgb_addr_;
    Backlight backlight_ = Backlight::kNone;
    bool      backlight_acked_ = false;
    uint8_t   sent_[3] = {};
};

}  // namespace drivers
