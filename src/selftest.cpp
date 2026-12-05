// Board self-test — everything on the fabricated board, in one flash.
//
// Written for the assembled rev A board with a Raspberry Pi Pico 2 W in its
// sockets. It runs in two parts:
//
//   1. A fixed sequence of checks that need nobody standing there. Each one
//      prints a line as it happens and goes into a summary table at the end,
//      marked PASS, FAIL, LOOK (it worked, but only your eyes can confirm it)
//      or KNOWN (a rev A fault we already understand — see
//      docs/rev-a-rework.md).
//
//   2. A loop that keeps everything moving so the box can be poked while it
//      runs: the time on the digits, an orbit on the ring, the live readings
//      on the LCD in pages that hold for four seconds, and a printed line
//      whenever the button, the encoder or the PIR does anything.
//
// Nothing here writes to the RTC or calibrates a sensor. A test that can
// change the thing it is testing is no test.

#include <cstdarg>
#include <cstdio>
#include <cstring>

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
#include "drivers/seven_segment.hpp"
#include "effects/ring_orbit.hpp"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"
#include "pico/unique_id.h"

namespace {

// --- the summary table -----------------------------------------------------

enum class Result { kPass, kFail, kLook, kKnown };

const char *label(Result r) {
    switch (r) {
        case Result::kPass:  return "PASS ";
        case Result::kFail:  return "FAIL ";
        case Result::kLook:  return "LOOK ";
        case Result::kKnown: return "KNOWN";
    }
    return "?????";
}

struct Check {
    const char *name;
    Result      result;
    char        detail[72];
};

constexpr uint kMaxChecks = 16;
Check          g_checks[kMaxChecks];
uint           g_check_count = 0;

void record(const char *name, Result result, const char *fmt, ...) {
    char detail[72];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(detail, sizeof(detail), fmt, ap);
    va_end(ap);

    printf("  %-14s %s  %s\n", name, label(result), detail);

    if (g_check_count >= kMaxChecks) return;
    Check &c = g_checks[g_check_count++];
    c.name = name;
    c.result = result;
    memcpy(c.detail, detail, sizeof(detail));
}

void print_summary() {
    uint fails = 0, looks = 0;
    printf("\n=== summary ===\n");
    for (uint i = 0; i < g_check_count; i++) {
        printf("  %-14s %s  %s\n", g_checks[i].name, label(g_checks[i].result),
               g_checks[i].detail);
        if (g_checks[i].result == Result::kFail) fails++;
        if (g_checks[i].result == Result::kLook) looks++;
    }
    printf("\n  %u checks, %u failed, %u for your eyes.\n", g_check_count, fails, looks);
    if (fails == 0 && g_check_count > 0) {
        printf("  Nothing unexpected. The KNOWN lines are the rev A rework,\n"
               "  written up in docs/rev-a-rework.md.\n");
    }
}

// --- helpers ---------------------------------------------------------------

void wait_for_console(uint32_t timeout_ms = 3000) {
    absolute_time_t deadline = make_timeout_time_ms(timeout_ms);
    while (!stdio_usb_connected() && !time_reached(deadline)) {
        sleep_ms(50);
    }
}

// Addresses on this bus. The LCD, the clock and the CO2 sensor each get a
// check of their own below, so this list only has to cover the part that has
// nothing else to report it: the light sensor, which rev A does not carry.
constexpr uint8_t kLightSensorAddr = 0x10;

// --- the running part ------------------------------------------------------

struct Colour {
    const char *name;
    uint8_t     r, g, b;
};

// One per digit module, left to right down the chain, for the start-up check.
// Four clearly different hues, so a dead red or blue die cannot hide behind
// amber. The full four-pattern digit test lives on in digit_test.cpp.
constexpr Colour kPerModule[board::DIGIT_COUNT] = {
    {"red", 255, 0, 0},
    {"green", 0, 255, 0},
    {"blue", 0, 80, 255},
    {"amber", 255, 120, 0},
};

// The warm amber settled on for the digits — keep it.
constexpr uint8_t kDigitR = 255, kDigitG = 120, kDigitB = 0;

// Every pixel of every module, each module its own colour: a dead LED shows
// as a gap. Held long enough to look along the row, then the clock takes over.
void light_every_digit_pixel(drivers::NeoPixels &pixels) {
    for (uint d = 0; d < board::DIGIT_COUNT; ++d) {
        const Colour &c = kPerModule[d];
        for (uint p = 0; p < board::PIXELS_PER_DIGIT; ++p) {
            pixels.set(d * board::PIXELS_PER_DIGIT + p, c.r, c.g, c.b);
        }
    }
    pixels.show();
}

void draw_clock(drivers::SevenSegment &digits, bool have_time, const drivers::DateTime &now) {
    digits.clear();
    digits.set_colour(kDigitR, kDigitG, kDigitB);
    if (have_time) {
        digits.show_time(now.hour, now.minute, now.second % 2 == 0);  // colon blinks
    } else {
        for (uint d = 0; d < board::DIGIT_COUNT; ++d) digits.set_segments(d, 0x40);  // ----
    }
    digits.show();
}

// The LCD shows one page at a time and holds it, rather than flicking between
// two every half second. The figures on a page still update in place; only the
// page itself changes, every kLcdPageMs.
constexpr uint32_t kLcdPageMs = 4000;
enum class LcdPage { kCo2, kGas, kDate, kCount };

void draw_lcd_page(drivers::Lcd1602Rgb &lcd, LcdPage page, drivers::Scd4x &scd, bool scd_ok,
                   drivers::GasSensor &gas, bool have_time, const drivers::DateTime &now) {
    char top[17];
    char bottom[17];
    switch (page) {
        case LcdPage::kCo2:
            if (scd_ok && scd.has_reading()) {
                snprintf(top, sizeof(top), "CO2  %5u ppm", scd.co2_ppm());
                snprintf(bottom, sizeof(bottom), "%4.1f C   %3.0f %%rF",
                         (double)scd.temperature_c(), (double)scd.humidity_pct());
            } else {
                snprintf(top, sizeof(top), "CO2");
                snprintf(bottom, sizeof(bottom), scd_ok ? "misst..." : "kein Sensor");
            }
            break;
        case LcdPage::kGas:
            snprintf(top, sizeof(top), "Gas    %.3f V", (double)gas.latest_volts());
            snprintf(bottom, sizeof(bottom), "Basis  %.3f V", (double)gas.baseline_volts());
            break;
        case LcdPage::kDate:
        default:
            if (have_time) {
                snprintf(top, sizeof(top), "Datum %02d.%02d.%04d", now.day, now.month, now.year);
                snprintf(bottom, sizeof(bottom), "Zeit    %02d:%02d:%02d", now.hour, now.minute,
                         now.second);
            } else {
                snprintf(top, sizeof(top), "Uhr");
                snprintf(bottom, sizeof(bottom), "keine Antwort");
            }
            break;
    }
    lcd.print_line(0, top);
    lcd.print_line(1, bottom);
}

}  // namespace

int main() {
    stdio_init_all();
    wait_for_console();

    // --- what are we running on ---------------------------------------------
    char board_id[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
    pico_get_unique_board_id_string(board_id, sizeof(board_id));

#if PICO_RP2350
    const char *chip = "RP2350 (Pico 2 W)";
#else
    const char *chip = "RP2040 (Pico W / WH)";
#endif

    printf("\n\n=== ISS-Box self-test ===\n");
    printf("chip   %s, %u MHz, board id %s\n", chip,
           (unsigned)(clock_get_hz(clk_sys) / 1000000), board_id);
    printf("build  %s %s, SDK " PICO_SDK_VERSION_STRING "\n\n", __DATE__, __TIME__);

    // --- the wireless chip ---------------------------------------------------
    // Not for networking yet — but the onboard LED hangs off it, so a blink is
    // proof that the CYW43 is alive and that WiFi will have something to talk
    // to later.
    const int cyw43_rc = cyw43_arch_init();
    if (cyw43_rc == 0) {
        for (int i = 0; i < 3; i++) {
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);
            sleep_ms(80);
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
            sleep_ms(80);
        }
        record("wireless", Result::kPass, "CYW43 up, onboard LED blinked 3x");
    } else {
        record("wireless", Result::kFail, "cyw43_arch_init() returned %d", cyw43_rc);
    }

    // --- the I2C bus ---------------------------------------------------------
    drivers::SoftI2C &bus = drivers::i2c_bus();
    bus.init();
    const int recovered = bus.recover();

    uint8_t found[16];
    uint    found_count = 0;
    for (uint8_t a = 0x08; a <= 0x77; a++) {
        if (bus.probe(a) && found_count < 16) found[found_count++] = a;
    }

    printf("  i2c scan:");
    for (uint i = 0; i < found_count; i++) printf(" 0x%02X", found[i]);
    if (found_count == 0) printf(" nothing");
    printf("\n");

    if (found_count == 0) {
        // Nothing at all answered, so say what the two wires are actually
        // doing. A line held low is a short or a device stuck mid-byte; both
        // lines idle high with nobody answering means the devices are being
        // held off the bus — which is what a reversed plug does, clamping
        // through a module's protection diodes.
        const bool sda = gpio_get(board::PIN_I2C_SDA);
        const bool scl = gpio_get(board::PIN_I2C_SCL);
        record("i2c bus", Result::kFail, "nothing answered. SDA %s, SCL %s, recover %d",
               sda ? "high" : "LOW", scl ? "high" : "LOW", recovered);
    } else if (recovered > 0) {
        record("i2c bus", Result::kPass, "%u devices, but SDA was stuck (%d clocks to free)",
               found_count, recovered);
    } else {
        record("i2c bus", Result::kPass, "%u devices answered", found_count);
    }

    auto seen = [&](uint8_t addr) {
        for (uint i = 0; i < found_count; i++) {
            if (found[i] == addr) return true;
        }
        return false;
    };

    if (seen(kLightSensorAddr)) {
        record("light", Result::kPass, "0x%02X answered — the VEML7700 rework is in",
               kLightSensorAddr);
    } else {
        record("light", Result::kKnown, "0x%02X absent — U7 removed, see rev-a-rework",
               kLightSensorAddr);
    }

    // --- the clock -----------------------------------------------------------
    drivers::Ds3231     rtc(bus);
    drivers::DateTime   now;
    bool                rtc_ok = rtc.read(now);
    bool                rtc_lost = false;
    float               rtc_temp = 0.0f;
    rtc.lost_power(rtc_lost);
    rtc.temperature_c(rtc_temp);

    if (!rtc_ok) {
        record("clock", Result::kFail, "no answer at 0x%02X", board::RTC_ADDR);
    } else if (rtc_lost) {
        record("clock", Result::kFail, "%04d-%02d-%02d %02d:%02d:%02d — OSF set, lost power",
               now.year, now.month, now.day, now.hour, now.minute, now.second);
    } else {
        record("clock", Result::kPass, "%04d-%02d-%02d %02d:%02d:%02d, %.1f C, never stopped",
               now.year, now.month, now.day, now.hour, now.minute, now.second,
               (double)rtc_temp);
    }

    // --- the LCD -------------------------------------------------------------
    // Two devices in one module: a character controller and a backlight driver.
    // Neither answering almost always means the plug, not the module.
    const bool          lcd_ctrl_seen = seen(drivers::Lcd1602Rgb::kDefaultLcdAddr);
    const bool          lcd_light_seen = seen(drivers::Lcd1602Rgb::kDefaultRgbAddr) || seen(0x2D);
    drivers::Lcd1602Rgb lcd(bus);
    bool                lcd_ok = lcd_ctrl_seen && lcd.init();
    if (lcd_ok) {
        lcd.set_backlight(120, 200, 255);
        lcd.print_line(0, "ISS-Box Test");
        lcd.print_line(1, "laeuft...");
        const char *driver = lcd.backlight() == drivers::Lcd1602Rgb::Backlight::kPca9633
                                 ? "PCA9633"
                                 : (lcd.backlight() == drivers::Lcd1602Rgb::Backlight::kNone
                                        ? "none found"
                                        : "3-channel");
        record("lcd", Result::kLook, "text written, backlight %s at 0x%02X", driver,
               lcd.backlight_addr());
    } else if (!lcd_ctrl_seen && !lcd_light_seen) {
        record("lcd", Result::kFail, "silent at 0x%02X and 0x%02X — unplugged, or J2 miscrimped",
               drivers::Lcd1602Rgb::kDefaultLcdAddr, drivers::Lcd1602Rgb::kDefaultRgbAddr);
    } else {
        record("lcd", Result::kFail, "answered the scan but would not initialise");
    }

    // --- CO2 -----------------------------------------------------------------
    drivers::Scd4x scd(bus);
    const bool     scd_ok = scd.begin();
    if (scd_ok) {
        record("co2", Result::kPass, "SCD41 serial 0x%012llX, measuring",
               (unsigned long long)scd.serial());
    } else {
        record("co2", Result::kFail, "no answer at 0x%02X", drivers::Scd4x::kDefaultAddr);
    }

    // --- the gas sensor ------------------------------------------------------
    // 10k from A0 to the ADC pin, 15.64k to ground: the divider that keeps a
    // 5 V output inside the 3.3 V ADC.
    drivers::GasSensor gas(board::PIN_GAS_AO, board::GAS_ADC_CHANNEL, board::PIN_GAS_EN,
                           10000.0f, 15640.0f);
    gas.init();
    gas.set_heater(true);
    sleep_ms(1500);  // the heater means nothing until it is warm
    gas.update();
    gas.reset_baseline();
    const float gas_v = gas.latest_volts();
    if (gas_v > 0.02f && gas_v < 4.9f) {
        record("gas", Result::kPass, "heater on, A0 %.3f V — breathe on it to move it",
               (double)gas_v);
    } else {
        record("gas", Result::kFail, "A0 %.3f V, outside anything sensible", (double)gas_v);
    }

    // --- the PIR -------------------------------------------------------------
    // U6's footprint is mirrored, so on rev A the part is reverse-powered and
    // inert. Reported KNOWN rather than FAIL until the rework is done.
    gpio_init(board::PIN_PIR_OEN);
    gpio_set_dir(board::PIN_PIR_OEN, GPIO_OUT);
    gpio_put(board::PIN_PIR_OEN, 1);
    gpio_init(board::PIN_PIR_REL);
    gpio_set_dir(board::PIN_PIR_REL, GPIO_IN);
    sleep_ms(50);
    bool pir_high = false;
    for (int i = 0; i < 20; i++) {  // a second of sampling, in case it is mid-pulse
        pir_high = pir_high || gpio_get(board::PIN_PIR_REL);
        sleep_ms(50);
    }
    record("pir", pir_high ? Result::kPass : Result::kKnown,
           pir_high ? "REL went high — the rework works" : "REL stayed low — U6 not reworked");

    // --- the buzzer ----------------------------------------------------------
    drivers::Buzzer buzzer(board::PIN_BUZZER);
    buzzer.init();
    size_t      melody_len = 0;
    const auto *melody = drivers::Buzzer::startup(melody_len);
    buzzer.play(melody, melody_len);
    absolute_time_t until = make_timeout_time_ms(2000);
    while (!time_reached(until)) {
        buzzer.update();
        sleep_ms(2);
    }
    record("buzzer", Result::kLook, "played the start-up melody — did you hear it?");

    // --- the button and its lamp ---------------------------------------------
    drivers::Button button(board::PIN_BUTTON, board::PIN_BUTTON_LAMP);
    button.init();
    for (int level = 0; level <= 255; level += 5) {  // a visible ramp, not a flash
        button.set_lamp_brightness(static_cast<uint8_t>(level));
        sleep_ms(4);
    }
    button.set_lamp_brightness(0);
    button.poll();
    if (button.is_pressed()) {
        // Active-low with an internal pull-up: stuck low means a shorted switch
        // or a miswired plug, not a press, because nobody is holding it yet.
        record("button", Result::kFail, "reads pressed with nobody touching it");
    } else {
        record("button", Result::kLook, "lamp ramped up and down; press it in the loop");
    }

    // --- the encoder ---------------------------------------------------------
    drivers::RotaryEncoder encoder(board::PIN_ENCODER_CLK, board::PIN_ENCODER_SW,
                                   board::ENCODER_REVERSED);
    encoder.init(pio1);
    encoder.poll();
    record("encoder", Result::kLook, "turn it in the loop; every detent prints");

    // --- the pixels ----------------------------------------------------------
    // The orbit is pitched for full master brightness, because the driver's
    // gamma curve swallows anything dim; the 400 mA budget still caps it.
    drivers::NeoPixels ring(board::PIN_RING, board::RING_PIXELS, 400);
    ring.init(pio0);
    ring.set_master_brightness(255);
    effects::RingOrbit orbit(ring);

    drivers::NeoPixels digit_pixels(board::PIN_DIGITS, board::DIGIT_PIXELS, 400);
    digit_pixels.init(pio0);
    digit_pixels.set_master_brightness(120);  // the endorsed digit brightness
    drivers::SevenSegment digits(digit_pixels, board::DIGIT_COUNT);

    light_every_digit_pixel(digit_pixels);
    sleep_ms(2000);
    record("digits", Result::kLook, "all 32 pixels lit for 2 s, red/green/blue/amber; now the time");
    record("ring", Result::kLook, "%u pixels on GP%u, orbit animation", board::RING_PIXELS,
           board::PIN_RING);

    print_summary();

    printf("\n=== running — press the button, turn the encoder, wave at the PIR ===\n");

    // --- the loop ------------------------------------------------------------
    constexpr uint kFrameMs = 40;  // 25 fps for the ring
    uint32_t       total_frames = 0;
    bool           pir_was = false;

    draw_clock(digits, rtc_ok, now);

    while (true) {
        const uint32_t t_ms = to_ms_since_boot(get_absolute_time());

        button.poll();
        encoder.poll();
        buzzer.update();
        gas.update();

        orbit.draw(t_ms);

        if (button.take_click()) {
            printf("button: click\n");
            buzzer.beep(2300, 80);
            button.set_lamp_brightness(255);
        } else if (!buzzer.is_playing()) {
            button.breathe_lamp();
        }

        if (encoder.take_click()) printf("encoder: pressed\n");
        const int delta = encoder.take_delta();
        if (delta != 0) {
            printf("encoder: %+d  (position %d)\n", delta, encoder.detents());
        }

        const bool pir_now = gpio_get(board::PIN_PIR_REL);
        if (pir_now != pir_was) {
            pir_was = pir_now;
            printf("pir: %s\n", pir_now ? "motion" : "clear");
        }

        if (scd_ok && scd.poll()) {
            printf("co2: %u ppm   %.2f C   %.1f %%RH\n", scd.co2_ppm(),
                   (double)scd.temperature_c(), (double)scd.humidity_pct());
        }

        // Twice a second: read the clock, redraw the digits, and refresh the
        // figures on whichever LCD page is up. The page itself changes only
        // every four seconds.
        if (total_frames % 12 == 0) {
            if (rtc.read(now)) rtc_ok = true;
            draw_clock(digits, rtc_ok, now);

            if (lcd_ok) {
                const auto page = static_cast<LcdPage>((t_ms / kLcdPageMs) %
                                                       static_cast<uint32_t>(LcdPage::kCount));
                draw_lcd_page(lcd, page, scd, scd_ok, gas, rtc_ok, now);
            }
        }

        if (total_frames % 125 == 0) {  // once every five seconds
            // Bus health over time. Whether the LCD is dead from the first
            // second or dies a minute in is what tells a bad power-up apart
            // from a slave that hangs on traffic meant for someone else.
            const bool lcd_ctrl = bus.probe(0x3E);

            // Pick the LCD up whenever it appears, and forget it when it goes.
            // The module shows nothing at all until it has been initialised,
            // so without this a plug swapped while the board runs looks
            // exactly like a dead display until the next reset.
            if (lcd_ctrl && !lcd_ok) {
                lcd_ok = lcd.init();
                if (lcd_ok) {
                    lcd.set_backlight(120, 200, 255);
                    printf("lcd: appeared — initialised, backlight at 0x%02X\n",
                           lcd.backlight_addr());
                }
            } else if (!lcd_ctrl && lcd_ok) {
                lcd_ok = false;
                printf("lcd: gone\n");
            }
            const bool lcd_light = bus.probe(0x2D) || bus.probe(0x60);
            const bool co2_up = bus.probe(0x62);
            const bool clock_up = bus.probe(0x68);
            printf("bus    t=%4lus   lcd %s/%s   co2 %s   clock %s   SDA %d SCL %d\n",
                   (unsigned long)(to_ms_since_boot(get_absolute_time()) / 1000),
                   lcd_ctrl ? "ok" : "--", lcd_light ? "ok" : "--", co2_up ? "ok" : "--",
                   clock_up ? "ok" : "--", gpio_get(board::PIN_I2C_SDA) ? 1 : 0,
                   gpio_get(board::PIN_I2C_SCL) ? 1 : 0);

            printf("alive  %02d:%02d:%02d   gas %.3f V (base %.3f)   co2 %u ppm   ring %lu mA\n",
                   now.hour, now.minute, now.second, (double)gas.latest_volts(),
                   (double)gas.baseline_volts(), scd.co2_ppm(),
                   (unsigned long)ring.last_frame_ma());
        }

        ++total_frames;
        sleep_ms(kFrameMs);
    }
}
