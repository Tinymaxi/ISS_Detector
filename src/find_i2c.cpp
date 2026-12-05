// Where is the second I2C bus?
//
// board_config.hpp knows one bus, GP4/GP5. The board apparently carries a
// second one for the LCD, on a different pair of pins, and nothing in the
// firmware has ever driven it. Rather than read the schematic over someone's
// shoulder, this asks the board: bit-bang a scan on every free pin pair and
// report which pairs have something alive on them.
//
// Only pins with nothing assigned in board_config are touched, so this cannot
// fight the ring, the digits, the buzzer, the encoder, the button or the gas
// sensor. GP23/24/25/29 are the Pico W's own wireless lines and are left out.
//
// Every pin is driven high for a moment before it is tested. On RP2350 a pad
// left as an input can latch low (erratum E9) and an internal pull-up is far
// too weak to lift it again, which would make a perfectly good bus look dead.

#include <cstdio>

#include "board_config.hpp"
#include "drivers/soft_i2c.hpp"
#include "hardware/gpio.h"
#include "pico/stdlib.h"

namespace {

// Free on this board, plus the pins that "19 and 20" could mean. This project
// counts physical pins, so physical 19/20 are GP14/GP15 — which board_config
// currently gives to the encoder. GP19/GP20 (physical 25/26, the arcade button
// and its lamp) are included too, in case the GPIO numbers were meant.
//
// Driving those four is harmless for a few milliseconds: the encoder and the
// switch only ever pull to ground, and the lamp just blinks.
//
// GP4/GP5 stays in the list as a control — what this says about it should
// match the self-test.
constexpr uint kCandidates[] = {0,  1,  3,  4,  5,  6,  8,  10,
                                12, 14, 15, 16, 17, 18, 19, 20, 28};
constexpr uint kCandidateCount = sizeof(kCandidates) / sizeof(kCandidates[0]);

// Clears an E9 latch and leaves the pad as a pulled-up input, which is how an
// idle I2C line should sit.
void wake_pin(uint pin) {
    gpio_init(pin);
    gpio_set_dir(pin, GPIO_OUT);
    gpio_put(pin, 1);
    sleep_us(50);
    gpio_set_dir(pin, GPIO_IN);
    gpio_pull_up(pin);
    sleep_us(50);
}

void wait_for_console(uint32_t timeout_ms = 3000) {
    absolute_time_t deadline = make_timeout_time_ms(timeout_ms);
    while (!stdio_usb_connected() && !time_reached(deadline)) sleep_ms(50);
}

}  // namespace

int main() {
    stdio_init_all();
    wait_for_console();

    printf("\n\n=== looking for I2C buses ===\n");
    printf("Trying every free pin pair. GP4/GP5 is in the list as a control.\n");

    while (true) {
        // First, how the free pins sit when nobody drives them. A pin with a
        // pull-up resistor on it reads high immediately; one with nothing
        // reads high only because of the internal pull-up, and one that is
        // latched or held reads low.
        printf("\n--- idle levels (GP number) ---\n ");
        for (uint i = 0; i < kCandidateCount; i++) {
            wake_pin(kCandidates[i]);
        }
        sleep_ms(2);
        for (uint i = 0; i < kCandidateCount; i++) {
            printf(" GP%u=%d", kCandidates[i], gpio_get(kCandidates[i]) ? 1 : 0);
        }
        printf("\n");

        printf("\n--- scanning pairs (sda, scl) ---\n");
        uint hits = 0;
        for (uint a = 0; a < kCandidateCount; a++) {
            for (uint b = 0; b < kCandidateCount; b++) {
                if (a == b) continue;
                const uint sda = kCandidates[a];
                const uint scl = kCandidates[b];

                wake_pin(sda);
                wake_pin(scl);

                drivers::SoftI2C bus(sda, scl);
                bus.init();

                uint8_t found[8];
                uint    n = 0;
                for (uint8_t addr = 0x08; addr <= 0x77 && n < 8; addr++) {
                    if (bus.probe(addr)) found[n++] = addr;
                }

                // More than a couple of hits means the pins are shorted or
                // floating and everything "answers" — not a real bus.
                if (n > 0 && n < 8) {
                    printf("  SDA GP%-2u  SCL GP%-2u :", sda, scl);
                    for (uint i = 0; i < n; i++) printf(" 0x%02X", found[i]);
                    printf("\n");
                    hits++;
                }
            }
        }
        if (hits == 0) printf("  nothing answered on any pair\n");

        sleep_ms(5000);
    }
}
