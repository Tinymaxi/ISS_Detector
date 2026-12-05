// Encoder bring-up — turn it, press it, and watch the box answer.
//
// Everything reacts, so the test needs no serial monitor:
//
//   digits   the position in detents, signed
//   ring     a dial: one bright pointer at the position, trailing green when
//            turned clockwise and magenta anticlockwise, so the direction
//            shows at a glance; the whole ring flashes amber on a press
//   LCD      the position, the raw count behind it, and the push switch
//   buzzer   a tick per detent, higher one way and lower the other
//
// The serial console carries the one thing the eye cannot judge: how many
// raw quadrature counts each click is worth. The driver assumes four. KY-040
// clones also come in twos, and with one of those every second click would
// vanish. So each time the knob comes to rest, this prints the raw count and
// the step since the last rest, and says whether the driver's assumption holds.
//
// On start it also reads the three lines once. CLK and DT should idle high on
// the module's own pull-ups; both low and never moving means the module has no
// power or is not on the plug at all.

#include <cstdio>
#include <cstdlib>

#include "board_config.hpp"
#include "drivers/buzzer.hpp"
#include "drivers/i2c_bus.hpp"
#include "drivers/lcd1602_rgb.hpp"
#include "drivers/neopixels.hpp"
#include "drivers/rotary_encoder.hpp"
#include "drivers/seven_segment.hpp"
#include "hardware/gpio.h"
#include "pico/stdlib.h"

namespace {

constexpr uint     kPollMs = 2;
constexpr uint32_t kRestMs = 150;        // no movement this long = the knob is at rest
constexpr uint32_t kTrailMs = 450;       // how long the direction colour lingers
constexpr uint32_t kPressFlashMs = 180;

void wait_for_console(uint32_t timeout_ms = 3000) {
    absolute_time_t deadline = make_timeout_time_ms(timeout_ms);
    while (!stdio_usb_connected() && !time_reached(deadline)) sleep_ms(50);
}

uint ring_index(int position) {
    const int n = static_cast<int>(board::RING_PIXELS);
    return static_cast<uint>(((position % n) + n) % n);
}

// The dial. A white pointer, a short tail in the direction it last moved, and
// a dim ring of ticks so the 24 positions read as a scale. Levels are pitched
// for the driver's 2.6 gamma: 0.3 lands as a faint glow, 1.0 as full.
void draw_dial(drivers::NeoPixels &ring, int position, int last_dir, uint32_t since_move_ms,
               uint32_t since_press_ms) {
    const float trail = since_move_ms < kTrailMs ? 1.0f - static_cast<float>(since_move_ms) / kTrailMs
                                                 : 0.0f;
    const float flash = since_press_ms < kPressFlashMs
                            ? 1.0f - static_cast<float>(since_press_ms) / kPressFlashMs
                            : 0.0f;

    const uint pointer = ring_index(position);
    for (uint i = 0; i < board::RING_PIXELS; i++) {
        // The scale: every sixth pixel a little brighter, like a clock face.
        float r = 0.0f, g = 0.0f, b = 0.22f;
        if (i % 6 == 0) b = 0.34f;

        // The tail, three pixels behind the pointer, fading with time.
        for (int k = 1; k <= 3; k++) {
            if (i == ring_index(position - last_dir * k)) {
                const float level = trail * (0.85f - 0.2f * static_cast<float>(k));
                if (last_dir > 0) {
                    g += level;  // clockwise: green
                } else {
                    r += level;  // anticlockwise: magenta
                    b += level;
                }
            }
        }

        if (i == pointer) r = g = b = 1.0f;

        // A press washes the whole ring amber for a moment.
        r += flash * 0.9f;
        g += flash * 0.45f;

        auto to_byte = [](float v) {
            return static_cast<uint8_t>(v <= 0.0f ? 0 : v >= 1.0f ? 255 : v * 255.0f + 0.5f);
        };
        ring.set(i, to_byte(r), to_byte(g), to_byte(b));
    }
    ring.show();
}

}  // namespace

int main() {
    stdio_init_all();
    wait_for_console();

    printf("\n\n=== encoder test ===\n");
    printf("CLK GP%u (physical 19), DT GP%u (physical 20), SW GP%u (physical 17)\n",
           board::PIN_ENCODER_CLK, board::PIN_ENCODER_DT, board::PIN_ENCODER_SW);

    // How the lines sit before anything touches them.
    // Only the module's own pull-ups, no internal ones, to see that they exist.
    gpio_init(board::PIN_ENCODER_CLK);
    gpio_set_dir(board::PIN_ENCODER_CLK, GPIO_IN);
    gpio_disable_pulls(board::PIN_ENCODER_CLK);
    gpio_init(board::PIN_ENCODER_DT);
    gpio_set_dir(board::PIN_ENCODER_DT, GPIO_IN);
    gpio_disable_pulls(board::PIN_ENCODER_DT);
    sleep_ms(5);
    const bool clk = gpio_get(board::PIN_ENCODER_CLK);
    const bool dt = gpio_get(board::PIN_ENCODER_DT);
    printf("idle   CLK %d  DT %d   %s\n", clk, dt,
           clk || dt ? "— the module's pull-ups are there"
                     : "<-- both low: no power on the module, or it is not on the plug");

    drivers::i2c_bus().init();
    drivers::Lcd1602Rgb lcd(drivers::i2c_bus());
    bool                lcd_ok = lcd.init();
    if (lcd_ok) {
        lcd.set_backlight(120, 200, 255);
        lcd.print_line(0, "Drehgeber-Test");
        lcd.print_line(1, "dreh mich!");
    }

    drivers::NeoPixels ring(board::PIN_RING, board::RING_PIXELS, 400);
    ring.init(pio0);
    drivers::NeoPixels digit_pixels(board::PIN_DIGITS, board::DIGIT_PIXELS, 400);
    digit_pixels.init(pio0);
    digit_pixels.set_master_brightness(120);
    drivers::SevenSegment digits(digit_pixels, board::DIGIT_COUNT);
    digits.set_colour(255, 120, 0);

    drivers::Buzzer buzzer(board::PIN_BUZZER);
    buzzer.init();

    drivers::RotaryEncoder encoder(board::PIN_ENCODER_CLK, board::PIN_ENCODER_SW,
                                   board::ENCODER_REVERSED);
    encoder.init(pio1);

    // A switch reading pressed before anyone touches it is a wiring fault.
    encoder.poll();
    sleep_ms(10);
    encoder.poll();
    printf("switch %s\n", encoder.is_pressed()
                              ? "<-- reads PRESSED with nobody touching it: SW shorted to GND?"
                              : "released, as it should be");
    printf("\nTurn it one click at a time. Each rest prints the raw count.\n\n");

    int      position = encoder.detents();
    int      last_dir = 1;
    int32_t  raw_at_rest = encoder.raw_count();
    int32_t  raw_last = raw_at_rest;
    uint32_t last_move_ms = 0;
    uint32_t last_press_ms = 0;
    bool     at_rest = true;
    bool     was_pressed = false;
    uint     presses = 0;
    uint32_t frame = 0;
    bool     lcd_dirty = true;

    digits.show_number(position);
    digits.show();

    while (true) {
        const uint32_t now = to_ms_since_boot(get_absolute_time());

        encoder.poll();
        buzzer.update();

        // --- turning ----------------------------------------------------------
        const int delta = encoder.take_delta();
        if (delta != 0) {
            position += delta;
            last_dir = delta > 0 ? 1 : -1;
            last_move_ms = now;
            buzzer.beep(delta > 0 ? 2600 : 1800, 12, 0.4f);
            digits.clear();
            digits.show_number(position);
            digits.show();
            printf("%s  position %+d\n", delta > 0 ? "cw " : "ccw", position);
            lcd_dirty = true;
        }

        const int32_t raw = encoder.raw_count();
        if (raw != raw_last) {
            raw_last = raw;
            last_move_ms = now;
            at_rest = false;
        } else if (!at_rest && now - last_move_ms > kRestMs) {
            // Settled. The step since the last rest is what one click is worth,
            // if it was turned a single click.
            at_rest = true;
            const int32_t step = raw - raw_at_rest;
            raw_at_rest = raw;
            const int32_t mag = std::abs(step);
            const char *verdict =
                mag == drivers::RotaryEncoder::kCountsPerDetent ? "one click = 4 counts, driver OK"
                : mag == 2 ? "<-- 2 counts per click: this KY-040 needs kCountsPerDetent = 2"
                : mag % drivers::RotaryEncoder::kCountsPerDetent == 0
                    ? "(several clicks at once)"
                    : "<-- not a whole click: bounce, or it stopped between detents";
            printf("rest   raw %+ld   step %+ld   %s\n", (long)raw, (long)step, verdict);
            lcd_dirty = true;
        }

        // --- pressing ---------------------------------------------------------
        if (encoder.take_click()) {
            presses++;
            last_press_ms = now;
            buzzer.beep(1200, 60, 0.6f);
            printf("press  #%u\n", presses);
            lcd_dirty = true;
        }
        if (encoder.is_pressed() != was_pressed) {
            was_pressed = encoder.is_pressed();
            if (!was_pressed) printf("release\n");
            lcd_dirty = true;
        }

        // --- the displays -----------------------------------------------------
        if (frame % 20 == 0) {  // 25 fps for the dial
            draw_dial(ring, position, last_dir, now - last_move_ms,
                      last_press_ms == 0 ? kPressFlashMs : now - last_press_ms);
        }

        if (lcd_ok && lcd_dirty && frame % 50 == 0) {  // at most ten times a second
            char line[17];
            snprintf(line, sizeof(line), "Position %+5d", position);
            lcd.print_line(0, line);
            snprintf(line, sizeof(line), "roh %+5ld %s", (long)raw, was_pressed ? "TASTE" : "     ");
            lcd.print_line(1, line);
            lcd_dirty = false;
        }

        frame++;
        sleep_ms(kPollMs);
    }
}
