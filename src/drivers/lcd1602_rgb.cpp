#include "drivers/lcd1602_rgb.hpp"

#include <cmath>

#include <cstring>

#include "pico/stdlib.h"

namespace drivers {
namespace {

// HD44780 command set, as understood by the AiP31068.
constexpr uint8_t kClearDisplay = 0x01;
constexpr uint8_t kEntryModeSet = 0x04;
constexpr uint8_t kDisplayControl = 0x08;
constexpr uint8_t kFunctionSet = 0x20;

constexpr uint8_t kSetCgramAddr = 0x40;

constexpr uint8_t kEntryLeft = 0x02;
constexpr uint8_t kDisplayOn = 0x04;
constexpr uint8_t kCursorOn = 0x02;
constexpr uint8_t kBlinkOn = 0x01;
constexpr uint8_t kTwoLine = 0x08;

// Control bytes prefixing every I2C transfer to the character controller.
constexpr uint8_t kCtrlCommand = 0x80;
constexpr uint8_t kCtrlData = 0x40;

// The two backlight drivers DFR0464 modules are built with.
//
// PCA9633 (v1.0, 0x60): four channels, powers up asleep, needs MODE1 cleared
// and LEDOUT opened before any PWM value does anything.
constexpr uint8_t kRegMode1 = 0x00;
constexpr uint8_t kRegMode2 = 0x01;
constexpr uint8_t kRegBlue = 0x02;
constexpr uint8_t kRegGreen = 0x03;
constexpr uint8_t kRegRed = 0x04;
constexpr uint8_t kRegLedOut = 0x08;

// The later module (0x2D): three PWM registers, red first, and no wake-up —
// it comes out of reset already running. Register order verified against
// DFRobot's own DFRobot_RGBLCD1602 library. Its datasheet suggests a single
// white LED on register 1, but the module in this box lights red, green and
// blue on registers 1, 2 and 3 (tried by eye, December 2026).
constexpr uint8_t kAltRgbAddr = 0x2D;
constexpr uint8_t kAltRegRed = 0x01;
constexpr uint8_t kAltRegGreen = 0x02;
constexpr uint8_t kAltRegBlue = 0x03;

// That chip answers only some of the time: about one transfer in three goes
// through, the rest it ignores whole, at any bus speed. So each register is
// sent until it is acknowledged, up to this many times.
constexpr int kAltTries = 12;

// The 0x2D backlight's colour curves (see set_backlight): what is sent is
// 255 * (wanted / 255) ^ curve. Green's is fitted to what was seen on the
// box — half green with full red should be orange, and orange is about 15;
// red and blue have not been measured and get a gentler one.
constexpr float kRedCurve = 2.0f;
constexpr float kGreenCurve = 4.1f;
constexpr float kBlueCurve = 2.0f;

uint8_t curve(uint8_t v, float power) {
    if (v == 0) return 0;
    const float out = 255.0f * powf(static_cast<float>(v) / 255.0f, power) + 0.5f;
    return static_cast<uint8_t>(out < 1.0f ? 1.0f : out > 255.0f ? 255.0f : out);
}

// White and greys are meant as white, so they are not bent.
bool grey(uint8_t r, uint8_t g, uint8_t b) {
    const int lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
    const int hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
    return hi - lo < 40;
}

}  // namespace

Lcd1602Rgb::Lcd1602Rgb(SoftI2C &bus, uint8_t lcd_addr, uint8_t rgb_addr)
    : bus_(bus), lcd_addr_(lcd_addr), rgb_addr_(rgb_addr) {}

bool Lcd1602Rgb::command(uint8_t value) {
    const uint8_t frame[2] = {kCtrlCommand, value};
    return bus_.write(lcd_addr_, frame, 2);
}

bool Lcd1602Rgb::write_char(uint8_t value) {
    const uint8_t frame[2] = {kCtrlData, value};
    return bus_.write(lcd_addr_, frame, 2);
}

bool Lcd1602Rgb::set_reg(uint8_t reg, uint8_t value) {
    const uint8_t frame[2] = {reg, value};
    if (backlight_ != Backlight::kThreeChannel) return bus_.write(rgb_addr_, frame, 2);
    for (int i = 0; i < kAltTries; i++) {
        if (bus_.write(rgb_addr_, frame, 2)) return true;
        sleep_us(200);
    }
    return false;
}

bool Lcd1602Rgb::init() {
    const uint8_t function = kFunctionSet | kTwoLine;

    sleep_ms(50);  // the controller needs time after power-on

    // Sent four times with these delays, exactly as DFRobot's library does.
    // The controller does not reliably latch the first attempt.
    if (!command(function)) return false;
    sleep_us(4500);
    command(function);
    sleep_us(150);
    command(function);
    command(function);

    command(kDisplayControl | kDisplayOn);  // display on, no cursor, no blink
    clear();
    command(kEntryModeSet | kEntryLeft);

    // Which backlight is fitted? Ask the bus rather than trust the part
    // number: both revisions are sold as DFR0464.
    if (bus_.probe(rgb_addr_)) {
        backlight_ = rgb_addr_ == kAltRgbAddr ? Backlight::kThreeChannel : Backlight::kPca9633;
    } else if (bus_.probe(kDefaultRgbAddr)) {
        rgb_addr_ = kDefaultRgbAddr;
        backlight_ = Backlight::kPca9633;
    } else {
        // The 0x2D chip misses most of what is said to it, a plain "are you
        // there" included, so it is asked a few times before giving up.
        backlight_ = Backlight::kNone;
        for (int i = 0; i < kAltTries; i++) {
            if (bus_.probe(kAltRgbAddr)) {
                rgb_addr_ = kAltRgbAddr;
                backlight_ = Backlight::kThreeChannel;
                break;
            }
            sleep_us(200);
        }
    }

    // The PCA9633 powers up asleep: clear MODE1, put all four channels under
    // individual PWM control, then default to white. The 0x2D part needs none
    // of that.
    if (backlight_ == Backlight::kPca9633) {
        set_reg(kRegMode1, 0x00);
        set_reg(kRegLedOut, 0xFF);
        set_reg(kRegMode2, 0x20);
    }
    set_backlight(255, 255, 255);

    return true;
}

void Lcd1602Rgb::clear() {
    command(kClearDisplay);
    sleep_ms(2);  // clear is slow and does not report busy over I2C
}

void Lcd1602Rgb::set_cursor(uint8_t col, uint8_t row) {
    // Row 0 starts at DDRAM 0x00, row 1 at 0x40; bit 7 makes it a set-address
    // command.
    const uint8_t addr = static_cast<uint8_t>(row == 0 ? (col | 0x80) : (col | 0xC0));
    command(addr);
}

void Lcd1602Rgb::write(uint8_t code) { write_char(code); }

void Lcd1602Rgb::define_glyph(uint8_t slot, const uint8_t rows[8]) {
    command(static_cast<uint8_t>(kSetCgramAddr | ((slot & 0x07) << 3)));
    for (int i = 0; i < 8; i++) write_char(rows[i] & 0x1F);
}

void Lcd1602Rgb::show_cursor(bool underline, bool blink) {
    command(static_cast<uint8_t>(kDisplayControl | kDisplayOn | (underline ? kCursorOn : 0) |
                                 (blink ? kBlinkOn : 0)));
}

void Lcd1602Rgb::print(const char *text) {
    // One character per transfer, matching DFRobot's library. Batching them
    // behind a single 0x40 control byte would be faster, but a 16-character
    // line still costs only a few milliseconds and this is known to work.
    for (const char *p = text; *p; ++p) {
        write_char(static_cast<uint8_t>(*p));
    }
}

void Lcd1602Rgb::print_at(uint8_t col, uint8_t row, const char *text) {
    set_cursor(col, row);
    print(text);
}

void Lcd1602Rgb::print_line(uint8_t row, const char *text) {
    set_cursor(0, row);
    size_t len = strlen(text);
    for (uint8_t i = 0; i < kCols; i++) {
        write_char(i < len ? static_cast<uint8_t>(text[i]) : ' ');
    }
}

void Lcd1602Rgb::set_backlight(uint8_t r, uint8_t g, uint8_t b) {
    sent_[0] = r;
    sent_[1] = g;
    sent_[2] = b;
    switch (backlight_) {
        case Backlight::kPca9633:
            backlight_acked_ = set_reg(kRegRed, r) & set_reg(kRegGreen, g) & set_reg(kRegBlue, b);
            break;
        case Backlight::kThreeChannel: {
            // An RGB backlight too, red, green and blue in that order, as
            // tried on the box in December 2026 (it was taken for one white
            // LED before that, and every colour sent as a brightness). Its
            // green is far stronger than its red: red 255 with green 40 looks
            // yellow, with green 15 orange and with green 4 still red. So a
            // colour is bent on the way to match the eye; greys and white
            // are sent as they are.
            uint8_t cr = r, cg = g, cb = b;
            if (!grey(r, g, b)) {
                cr = curve(r, kRedCurve);
                cg = curve(g, kGreenCurve);
                cb = curve(b, kBlueCurve);
            }
            backlight_acked_ = set_reg(kAltRegRed, cr) & set_reg(kAltRegGreen, cg) & set_reg(kAltRegBlue, cb);
            break;
        }
        case Backlight::kNone:
            backlight_acked_ = false;
            break;  // nothing answered; writing into the dark helps nobody
    }
}

void Lcd1602Rgb::set_backlight_channels(uint8_t r, uint8_t g, uint8_t b) {
    sent_[0] = r;
    sent_[1] = g;
    sent_[2] = b;
    if (backlight_ == Backlight::kThreeChannel) {
        backlight_acked_ = set_reg(kAltRegRed, r) & set_reg(kAltRegGreen, g) & set_reg(kAltRegBlue, b);
    } else if (backlight_ == Backlight::kPca9633) {
        backlight_acked_ = set_reg(kRegRed, r) & set_reg(kRegGreen, g) & set_reg(kRegBlue, b);
    }
}

void Lcd1602Rgb::set_backlight_hue(float hue_deg) {
    while (hue_deg < 0.0f) hue_deg += 360.0f;
    while (hue_deg >= 360.0f) hue_deg -= 360.0f;

    const int   sector = static_cast<int>(hue_deg / 60.0f) % 6;
    const float frac = (hue_deg / 60.0f) - static_cast<float>(static_cast<int>(hue_deg / 60.0f));
    const uint8_t rising = static_cast<uint8_t>(frac * 255.0f);
    const uint8_t falling = static_cast<uint8_t>((1.0f - frac) * 255.0f);

    switch (sector) {
        case 0: set_backlight(255, rising, 0); break;
        case 1: set_backlight(falling, 255, 0); break;
        case 2: set_backlight(0, 255, rising); break;
        case 3: set_backlight(0, falling, 255); break;
        case 4: set_backlight(rising, 0, 255); break;
        default: set_backlight(255, 0, falling); break;
    }
}

}  // namespace drivers
