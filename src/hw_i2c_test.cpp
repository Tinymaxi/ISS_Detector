// Hardware I2C against the bit-banged bus — the stage 2 question, re-asked.
//
// Stage 2 bring-up found that the RP2040's hardware I2C block would not talk
// to the DFR0464 LCD at any speed from 400 kHz down to 10 kHz: it reported a
// timeout with no abort source, meaning it never started a transfer, while
// the same wires worked immediately when driven in software. The cause was
// never found, so the whole project has used SoftI2C since.
//
// The box now runs an RP2350, which is different silicon. This binary asks
// whether the fault followed us. It alternates the two drivers on the same
// pins, in the same minute, on the same board:
//
//   1. scan with the bit-banger, as a reference
//   2. scan with i2c0 at 10, 100 and 400 kHz
//   3. drive the LCD through the hardware block, if one is plugged in
//   4. hammer all the devices in turn, to see whether they coexist
//   5. hand the pins back and scan with the bit-banger again, to prove the
//      hardware block left the bus in a usable state
//
// GP4 and GP5 are i2c0's SDA and SCL by alternate function, so this needs no
// rewiring. Both drivers get the internal pull-ups, matching what SoftI2C
// does, so the comparison is like for like.

#include <cstdio>

#include "board_config.hpp"
#include "drivers/i2c_bus.hpp"
#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "pico/stdlib.h"

namespace {

constexpr uint32_t kTimeoutUs = 2000;  // generous: 1 byte at 10 kHz is ~900 us

// --- the bit-banged reference ----------------------------------------------

uint soft_scan(uint8_t *found, uint max_found) {
    drivers::SoftI2C &bus = drivers::i2c_bus();
    bus.init();
    uint n = 0;
    for (uint8_t a = 0x08; a <= 0x77; a++) {
        if (bus.probe(a) && n < max_found) found[n++] = a;
    }
    return n;
}

// --- the hardware block ----------------------------------------------------

void hw_take_pins(uint baud_hz) {
    i2c_init(i2c0, baud_hz);
    gpio_set_function(board::PIN_I2C_SDA, GPIO_FUNC_I2C);
    gpio_set_function(board::PIN_I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(board::PIN_I2C_SDA);
    gpio_pull_up(board::PIN_I2C_SCL);
}

void hw_release_pins() {
    i2c_deinit(i2c0);
    // gpio_init() puts the pad back under SIO, which is what SoftI2C expects.
    gpio_init(board::PIN_I2C_SDA);
    gpio_init(board::PIN_I2C_SCL);
}

// Returns bytes read, or the SDK's negative error: -1 generic (nobody
// acknowledged), -2 timeout (the transfer never completed).
int hw_probe(uint8_t addr) {
    uint8_t rx = 0;
    return i2c_read_timeout_us(i2c0, addr, &rx, 1, false, kTimeoutUs);
}

const char *error_name(int rc) {
    if (rc >= 0) return "ok";
    if (rc == PICO_ERROR_TIMEOUT) return "TIMEOUT — transfer never completed";
    if (rc == PICO_ERROR_GENERIC) return "no ack";
    return "unknown error";
}

uint hw_scan_at(uint baud_hz, uint8_t *found, uint max_found, int *worst_rc) {
    hw_take_pins(baud_hz);
    uint n = 0;
    *worst_rc = 0;
    for (uint8_t a = 0x08; a <= 0x77; a++) {
        const int rc = hw_probe(a);
        if (rc >= 0 && n < max_found) found[n++] = a;
        // A timeout is interesting wherever it happens; a plain no-ack is the
        // normal answer from an address with nothing on it.
        if (rc == PICO_ERROR_TIMEOUT) *worst_rc = rc;
    }
    hw_release_pins();
    return n;
}

void print_addrs(const uint8_t *found, uint n) {
    if (n == 0) {
        printf(" nothing");
        return;
    }
    for (uint i = 0; i < n; i++) printf(" 0x%02X", found[i]);
}

// --- the LCD, over the hardware block --------------------------------------

constexpr uint8_t kLcdAddr = 0x3E;
constexpr uint8_t kCtrlCommand = 0x80;
constexpr uint8_t kCtrlData = 0x40;

int lcd_command(uint8_t value) {
    const uint8_t frame[2] = {kCtrlCommand, value};
    return i2c_write_timeout_us(i2c0, kLcdAddr, frame, 2, false, kTimeoutUs);
}

int lcd_char(char c) {
    const uint8_t frame[2] = {kCtrlData, static_cast<uint8_t>(c)};
    return i2c_write_timeout_us(i2c0, kLcdAddr, frame, 2, false, kTimeoutUs);
}

// The AiP31068 sequence our own driver uses, byte for byte. If the hardware
// block can do this, it can run the display.
bool lcd_try(uint baud_hz) {
    hw_take_pins(baud_hz);

    if (hw_probe(kLcdAddr) < 0) {
        hw_release_pins();
        return false;
    }

    sleep_ms(50);
    int rc = lcd_command(0x28);  // function set: 2 line, 5x8
    printf("    function set   %s\n", error_name(rc));
    sleep_us(4500);
    lcd_command(0x28);
    sleep_us(150);
    lcd_command(0x28);
    lcd_command(0x28);

    rc = lcd_command(0x0C);  // display on, no cursor
    printf("    display on     %s\n", error_name(rc));
    rc = lcd_command(0x01);  // clear
    sleep_ms(2);
    printf("    clear          %s\n", error_name(rc));
    lcd_command(0x06);  // entry mode, left to right

    rc = lcd_command(0x80);  // DDRAM address 0, top left
    int bad = 0;
    for (const char *p = "HW I2C works"; *p; ++p) {
        if (lcd_char(*p) < 0) bad++;
    }
    printf("    wrote text     %s (%d bytes refused)\n", bad == 0 ? "ok" : "PARTIAL", bad);

    // Backlight, whichever driver this module carries: the three-channel part
    // at 0x2D needs no wake-up, the PCA9633 at 0x60 does.
    struct Backlight {
        uint8_t addr;
        uint8_t reg_r, reg_g, reg_b;
        bool    needs_wake;
    };
    constexpr Backlight kBacklights[] = {
        {0x2D, 0x01, 0x02, 0x03, false},
        {0x60, 0x04, 0x03, 0x02, true},
    };
    for (const Backlight &bl : kBacklights) {
        if (hw_probe(bl.addr) < 0) continue;
        if (bl.needs_wake) {
            const uint8_t wake[][2] = {{0x00, 0x00}, {0x08, 0xFF}, {0x01, 0x20}};
            for (const auto &w : wake) i2c_write_timeout_us(i2c0, bl.addr, w, 2, false, kTimeoutUs);
        }
        const uint8_t on[][2] = {{bl.reg_r, 0xFF}, {bl.reg_g, 0xFF}, {bl.reg_b, 0xFF}};
        int refused = 0;
        for (const auto &w : on) {
            if (i2c_write_timeout_us(i2c0, bl.addr, w, 2, false, kTimeoutUs) < 0) refused++;
        }
        printf("    backlight 0x%02X %s\n", bl.addr, refused == 0 ? "white" : "refused");
        break;
    }

    hw_release_pins();
    return true;
}

// --- coexistence -----------------------------------------------------------

// The thing Max remembers going wrong: more than one device on the bus at
// once. Walk every address that answered, over and over, and count failures
// per device rather than overall — a bus that only breaks when two devices
// are used in turn looks fine in a scan.
void hammer(uint baud_hz, const uint8_t *addrs, uint n, uint rounds) {
    if (n == 0) return;
    hw_take_pins(baud_hz);

    uint failures[8] = {};
    for (uint r = 0; r < rounds; r++) {
        for (uint i = 0; i < n && i < 8; i++) {
            uint8_t rx[7] = {};
            // A plain read of a few bytes is enough: every device on this bus
            // answers one, and we only care whether the transfer completes.
            if (i2c_read_timeout_us(i2c0, addrs[i], rx, 1, false, kTimeoutUs) < 0) {
                failures[i]++;
            }
        }
    }
    hw_release_pins();

    printf("  mixed traffic, %u rounds across %u devices:\n", rounds, n);
    for (uint i = 0; i < n && i < 8; i++) {
        printf("    0x%02X  %u/%u failed%s\n", addrs[i], failures[i], rounds,
               failures[i] == 0 ? "" : "   <-- they do not coexist");
    }
}

void wait_for_console(uint32_t timeout_ms = 3000) {
    absolute_time_t deadline = make_timeout_time_ms(timeout_ms);
    while (!stdio_usb_connected() && !time_reached(deadline)) sleep_ms(50);
}

}  // namespace

int main() {
    stdio_init_all();
    wait_for_console();

    printf("\n\n=== hardware I2C vs the bit-banger ===\n");
#if PICO_RP2350
    printf("chip   RP2350 (Pico 2 W)\n");
#else
    printf("chip   RP2040 (Pico W / WH)\n");
#endif
    printf("pins   SDA GP%u, SCL GP%u — i2c0 by alternate function\n", board::PIN_I2C_SDA,
           board::PIN_I2C_SCL);

    uint32_t pass = 0;
    while (true) {
        printf("\n--- pass %lu ---\n", (unsigned long)++pass);

        uint8_t soft_found[16];
        const uint soft_n = soft_scan(soft_found, 16);
        printf("  soft  bit-banged :");
        print_addrs(soft_found, soft_n);
        printf("\n");

        constexpr uint kSpeeds[] = {10000, 100000, 400000};
        uint8_t        hw_found[16];
        uint           hw_n = 0;
        for (uint speed : kSpeeds) {
            int        worst = 0;
            const uint n = hw_scan_at(speed, hw_found, 16, &worst);
            printf("  hw  %3u kHz     :", speed / 1000);
            print_addrs(hw_found, n);
            if (worst == PICO_ERROR_TIMEOUT) printf("   (timeouts seen)");
            printf("\n");
            if (speed == 100000) hw_n = n;
        }

        // The verdict, in one line, on the question stage 2 left open.
        if (hw_n == soft_n && soft_n > 0) {
            printf("  => hardware I2C matches the bit-banger on this chip.\n");
        } else if (hw_n == 0 && soft_n > 0) {
            printf("  => hardware I2C finds NOTHING the bit-banger finds. Same fault as RP2040.\n");
        } else {
            printf("  => they disagree: soft %u, hw %u.\n", soft_n, hw_n);
        }

        printf("  LCD at 0x3E over hardware I2C:\n");
        if (!lcd_try(100000)) printf("    not plugged in\n");

        hammer(100000, soft_found, soft_n, 200);

        uint8_t after[16];
        const uint after_n = soft_scan(after, 16);
        printf("  soft again       :");
        print_addrs(after, after_n);
        printf("%s\n", after_n == soft_n ? "   (bus handed back cleanly)"
                                         : "   <-- the bus did not survive");

        sleep_ms(8000);  // long enough to plug the LCD in between passes
    }
}
