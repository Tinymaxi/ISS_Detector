// What is actually happening on SDA and SCL — measured by the chip itself.
//
// A scan that finds nothing cannot say why. This can: it drives each line
// high, reads it back, lets go, and watches what happens. Three outcomes,
// three different faults:
//
//   driven high reads LOW      a hard short to ground. The pad can source
//                              about 12 mA and still cannot lift the line, so
//                              there is copper between it and 0 V.
//   driven high reads high,
//   then falls when released   nothing is holding the line up. The pull-up is
//                              missing, open, or too weak — and on RP2350 a
//                              released input with no strong pull-up can latch
//                              low by itself (erratum RP2350-E9, which wants
//                              8.2 k or stiffer to overcome).
//   stays high when released   the line is healthy and the fault is elsewhere.
//
// It also times the rise, which says roughly how stiff the pull-up is: a few
// microseconds is a normal 4.7 k, hundreds is an internal pull-up alone.

#include <cstdio>

#include "board_config.hpp"
#include "hardware/gpio.h"
#include "pico/stdlib.h"

namespace {

struct LineReport {
    bool     idle_level;
    bool     driven_high_level;
    bool     still_high_after_release;
    uint32_t fall_us;   // how long after release it took to go low, 0 = never
    uint32_t rise_us;   // how long to come back up after being driven low
};

LineReport test_line(uint pin) {
    LineReport r{};

    // 1. How does it sit when we only ask politely — input, internal pull-up?
    gpio_init(pin);
    gpio_set_dir(pin, GPIO_IN);
    gpio_pull_up(pin);
    sleep_ms(2);
    r.idle_level = gpio_get(pin);

    // 2. Drive it high in earnest. A pad sourcing milliamps against a dead
    //    short still reads low; against an open line it reads high at once.
    gpio_set_dir(pin, GPIO_OUT);
    gpio_put(pin, 1);
    sleep_us(200);
    r.driven_high_level = gpio_get(pin);

    // 3. Let go and watch. Anything holding the line up keeps it up.
    gpio_set_dir(pin, GPIO_IN);
    r.fall_us = 0;
    for (uint32_t t = 0; t < 10000; t += 10) {
        if (!gpio_get(pin)) {
            r.fall_us = t;
            break;
        }
        sleep_us(10);
    }
    r.still_high_after_release = (r.fall_us == 0);

    // 4. Drive it low, release, and time the rise. This is the pull-up's own
    //    strength, measured against the line's capacitance.
    gpio_set_dir(pin, GPIO_OUT);
    gpio_put(pin, 0);
    sleep_us(200);
    gpio_set_dir(pin, GPIO_IN);
    r.rise_us = 0;
    for (uint32_t t = 0; t < 10000; t += 10) {
        if (gpio_get(pin)) {
            r.rise_us = t;
            break;
        }
        sleep_us(10);
    }
    return r;
}

void print_line(const char *name, uint pin, const LineReport &r) {
    printf("  %s (GP%u, physical %u)\n", name, pin, pin == 4 ? 6 : 7);
    printf("      idle with pull-up   %s\n", r.idle_level ? "HIGH" : "low");
    printf("      driven high reads   %s%s\n", r.driven_high_level ? "HIGH" : "low",
           r.driven_high_level ? "" : "   <-- SHORT TO GROUND, the pad cannot lift it");
    if (r.driven_high_level) {
        if (r.still_high_after_release) {
            printf("      after release       stayed high for 10 ms — healthy\n");
        } else {
            printf("      after release       fell in %lu us   <-- nothing is holding it up\n",
                   (unsigned long)r.fall_us);
        }
    }
    if (r.rise_us > 0) {
        printf("      rise after pulling low  %lu us%s\n", (unsigned long)r.rise_us,
               r.rise_us > 500 ? "   (very soft — internal pull-up only?)" : "");
    } else {
        printf("      rise after pulling low  never came back up\n");
    }
}

}  // namespace

int main() {
    stdio_init_all();
    absolute_time_t deadline = make_timeout_time_ms(3000);
    while (!stdio_usb_connected() && !time_reached(deadline)) sleep_ms(50);

    printf("\n\n=== I2C line check ===\n");
    printf("Nothing else is driving these pins: no bus traffic, no drivers.\n");

    while (true) {
        printf("\n--- sample ---\n");
        print_line("SDA", board::PIN_I2C_SDA, test_line(board::PIN_I2C_SDA));
        print_line("SCL", board::PIN_I2C_SCL, test_line(board::PIN_I2C_SCL));
        sleep_ms(3000);
    }
}
