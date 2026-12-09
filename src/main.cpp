// Die ISS-Box — the firmware.
//
// This file only builds the parts and starts them in order; what the box
// *does* is in src/app, beginning with app/app.hpp.
//
// The order is chosen so that somebody plugging the box in sees it come alive
// at once: the LCD and the digits come up first and show the time — which the
// DS3231 has kept on its coin cell — and only then do the slow things start,
// the wireless chip (a second or two) and the CO2 sensor (half a second to
// stop whatever measurement a previous run left going).
//
// The watchdog is armed before any of it, and every stage is marked as it is
// reached, so a start-up that stops is restarted and the next boot can say
// where it stopped. See app/boot_guard.hpp.

#include <cstdio>

#include "app/app.hpp"
#include "app/boot_guard.hpp"
#include "app/console.hpp"
#include "board_config.hpp"
#include "drivers/button.hpp"
#include "drivers/buzzer.hpp"
#include "drivers/ds3231.hpp"
#include "drivers/gas_sensor.hpp"
#include "drivers/i2c_bus.hpp"
#include "drivers/lcd1602_rgb.hpp"
#include "drivers/neopixels.hpp"
#include "drivers/rotary_encoder.hpp"
#include "drivers/scd4x.hpp"
#include "hardware/gpio.h"
#include "net/wifi.hpp"
#include "pico/stdlib.h"

namespace {

// 400 mA per chain suits a laptop's USB port. Raise it once the box only
// ever runs from the 5 V Raspberry Pi supply.
constexpr uint32_t kPixelBudgetMa = 400;

using app::BootGuard;
using app::BootStep;

}  // namespace

int main() {
    stdio_init_all();

    BootGuard::begin();
    BootGuard::arm();

    // Everything below is static rather than on the stack: these objects live
    // as long as the program does, and several are a kilobyte or more.

    // --- the I2C bus and what hangs off it --------------------------------------
    BootGuard::step(BootStep::kBus);
    drivers::i2c_bus().init();
    static drivers::Lcd1602Rgb lcd(drivers::i2c_bus());
    static drivers::Ds3231     rtc(drivers::i2c_bus());
    static drivers::Scd4x      scd(drivers::i2c_bus());

    // --- pixels -------------------------------------------------------------------
    // The ring's animations are pitched for full master brightness, because
    // the driver's gamma curve swallows anything dim; the current budget still
    // caps it. The digits stay at 120, the level chosen on the real hardware.
    BootGuard::step(BootStep::kPixels);
    static drivers::NeoPixels ring_pixels(board::PIN_RING, board::RING_PIXELS, kPixelBudgetMa);
    ring_pixels.init(pio0);
    ring_pixels.set_master_brightness(255);

    static drivers::NeoPixels digit_pixels(board::PIN_DIGITS, board::DIGIT_PIXELS, kPixelBudgetMa);
    digit_pixels.init(pio0);
    digit_pixels.set_master_brightness(120);

    // --- the button and the buzzer ------------------------------------------------
    BootGuard::step(BootStep::kControls);
    static drivers::Button button(board::PIN_BUTTON, board::PIN_BUTTON_LAMP);
    button.init();

    static drivers::Buzzer buzzer(board::PIN_BUZZER);
    buzzer.init();

    // --- the gas sensor -----------------------------------------------------------
    // 10k from the sensor's A0 to the ADC pin, 15.64k from there to ground:
    // the divider that keeps a 5 V output inside the 3.3 V ADC. The heater
    // goes on here and stays on, so the baseline is already settled by the
    // time anybody finds the Pups-o-Meter.
    BootGuard::step(BootStep::kGas);
    static drivers::GasSensor gas(board::PIN_GAS_AO, board::GAS_ADC_CHANNEL, board::PIN_GAS_EN,
                                  10000.0f, 15640.0f);
    gas.init();

    // --- the display --------------------------------------------------------------
    // Greeting on the LCD, time on the digits: about a tenth of a second after
    // power-on, and before anything slow has been asked for.
    BootGuard::step(BootStep::kDisplay);
    static drivers::RotaryEncoder encoder(board::PIN_ENCODER_CLK, board::PIN_ENCODER_SW,
                                          board::ENCODER_REVERSED);
    static net::Wifi              wifi;
    static app::App app(app::Hardware{lcd, ring_pixels, digit_pixels, encoder, button, buzzer, gas,
                                      scd, rtc, wifi});
    app.begin_display();

    // --- the wireless chip, then the knob -----------------------------------------
    // Both put a program into PIO1 — the radio's SPI link at the top of its
    // memory, the encoder's decoder at address 0, where it has to be — and
    // this is the order every bring-up sketch used.
    BootGuard::step(BootStep::kRadio);
    const bool radio_ok = wifi.begin();

    BootGuard::step(BootStep::kEncoder);
    encoder.init(pio1);

    // PIR. Nothing to configure at this end: hold OEN high and watch REL.
    // Nothing acts on it yet; it is logged so the rework can be checked.
    gpio_init(board::PIN_PIR_OEN);
    gpio_set_dir(board::PIN_PIR_OEN, GPIO_OUT);
    gpio_put(board::PIN_PIR_OEN, 1);
    gpio_init(board::PIN_PIR_REL);
    gpio_set_dir(board::PIN_PIR_REL, GPIO_IN);
    bool pir_was = false;

    // --- the CO2 sensor -----------------------------------------------------------
    // Absent is fine: begin() reports false and the box carries on without
    // the CO2 readings.
    BootGuard::step(BootStep::kCo2);
    const bool scd_ok = scd.begin();

    printf("\n=== Die ISS-Box ===  built %s %s\n", __DATE__, __TIME__);
    BootGuard::report();
    if (BootGuard::watchdog_restart() && net::Wifi::hung_in() != nullptr) {
        printf("boot: the WiFi chip's driver was busy with \"%s\" then\n", net::Wifi::hung_in());
    }
    printf("radio %s, CO2 sensor %s, LCD %s, clock %s\n", radio_ok ? "ok" : "FAILED",
           scd_ok ? "ok" : "absent", app.screen.present() ? "ok" : "absent",
           app.time.valid() ? "running" : "not set");
    printf("type 'help' for the test commands\n\n");

    // --- the box itself -----------------------------------------------------------
    BootGuard::step(BootStep::kApp);
    app.begin(scd_ok);
    static app::Console console(app);

    BootGuard::step(BootStep::kRunning);

    while (true) {
        app.run_once();  // feeds the watchdog
        console.poll();

        const bool pir_now = gpio_get(board::PIN_PIR_REL);
        if (pir_now != pir_was) {
            pir_was = pir_now;
            printf("pir: %s\n", pir_now ? "motion" : "clear");
        }
    }
}
