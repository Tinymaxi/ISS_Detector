#include "app/boot_guard.hpp"

#include <cstdio>

#include "hardware/structs/watchdog.h"
#include "hardware/watchdog.h"
#include "pico/stdlib.h"

namespace app {
namespace {

// One of the watchdog's scratch registers. It keeps its contents through a
// watchdog reset and loses them when the power goes, which is exactly the
// lifetime wanted. Registers 4 to 7 belong to the SDK.
constexpr int kStepReg = 0;

// The top three bytes mark the register as ours; the bottom byte is the stage.
constexpr uint32_t kMagic = 0x15B0B000;
constexpr uint32_t kMagicMask = 0xFFFFFF00;

// The next register along counts the starts, in the same form, and the one
// after that holds the part of the main loop that is running.
constexpr int      kCountReg = 1;
constexpr uint32_t kCountMagic = 0xC0B0B000;
constexpr int      kLoopReg = 2;
constexpr uint32_t kLoopMagic = 0x100B5000;

// And the one after that, whether the lights were out. (The SDK keeps 4 to 7
// for its own restarts.)
constexpr int      kDarkReg = 3;
constexpr uint32_t kDarkMagic = 0xDA4C0000;

// Longer than the slowest thing the main loop legitimately does, which is
// erasing a flash sector to save the settings.
constexpr uint32_t kWatchdogMs = 8000;

bool     g_watchdog_ended_last_run = false;
BootStep g_died_at = BootStep::kNone;
LoopStep g_died_in = LoopStep::kNone;
uint32_t g_start_number = 1;
bool     g_restart_asked_for = false;
bool     g_was_dark = false;

}  // namespace

const char *BootGuard::name(BootStep s) {
    switch (s) {
        case BootStep::kNone:     return "before anything";
        case BootStep::kBus:      return "the I2C bus";
        case BootStep::kPixels:   return "the ring and the digits";
        case BootStep::kControls: return "the button and the buzzer";
        case BootStep::kGas:      return "the gas sensor";
        case BootStep::kDisplay:  return "the LCD and the clock";
        case BootStep::kRadio:    return "the wireless chip";
        case BootStep::kEncoder:  return "the knob";
        case BootStep::kCo2:      return "the CO2 sensor";
        case BootStep::kApp:      return "starting the application";
        case BootStep::kRunning:  return "the main loop";
    }
    return "?";
}

const char *BootGuard::name(LoopStep s) {
    switch (s) {
        case LoopStep::kNone:     return "nothing yet";
        case LoopStep::kInput:    return "reading the knob and the button";
        case LoopStep::kSounds:   return "the buzzer";
        case LoopStep::kGas:      return "the gas sensor";
        case LoopStep::kWifi:     return "the WiFi chip";
        case LoopStep::kNetwork:  return "the network (time, ISS data)";
        case LoopStep::kTime:     return "the clock";
        case LoopStep::kAir:      return "the CO2 sensor";
        case LoopStep::kAlarms:   return "the alarm, timer, gas alarm and ISS calls";
        case LoopStep::kIss:      return "the ISS sums";
        case LoopStep::kSky:      return "the sunrise and Moon sums";
        case LoopStep::kControls: return "the controls and the mode in front";
        case LoopStep::kNight:    return "the night clock";
        case LoopStep::kDraw:     return "drawing";
        case LoopStep::kLcd:      return "the LCD";
        case LoopStep::kLamp:     return "the button's lamp";
        case LoopStep::kConsole:  return "the console";
    }
    return "?";
}

void BootGuard::begin() {
    const uint32_t v = watchdog_hw->scratch[kStepReg];

    // Only the watchdog timing out counts. A power-up, a press of the reset
    // pad, or picotool restarting the board after loading new firmware all
    // leave this false.
    g_watchdog_ended_last_run = watchdog_enable_caused_reboot() && (v & kMagicMask) == kMagic;
    g_died_at = g_watchdog_ended_last_run ? static_cast<BootStep>(v & 0xFF) : BootStep::kNone;

    const uint32_t l = watchdog_hw->scratch[kLoopReg];
    g_died_in = g_watchdog_ended_last_run && (l & kMagicMask) == kLoopMagic
                    ? static_cast<LoopStep>(l & 0xFF)
                    : LoopStep::kNone;

    const uint32_t d = watchdog_hw->scratch[kDarkReg];
    g_was_dark = g_watchdog_ended_last_run && d == (kDarkMagic | 1u);

    watchdog_hw->scratch[kStepReg] = kMagic;
    watchdog_hw->scratch[kLoopReg] = kLoopMagic;
    watchdog_hw->scratch[kDarkReg] = kDarkMagic;

    const uint32_t c = watchdog_hw->scratch[kCountReg];
    const uint32_t before = (c & kMagicMask) == kCountMagic ? (c & 0xFF) : 0;
    g_start_number = before < 0xFF ? before + 1 : 0xFF;
    watchdog_hw->scratch[kCountReg] = kCountMagic | g_start_number;

    // The console's "reboot" and picotool both restart the chip through the
    // watchdog without letting it time out.
    g_restart_asked_for = watchdog_caused_reboot() && !watchdog_enable_caused_reboot();
}

bool BootGuard::watchdog_restart() { return g_watchdog_ended_last_run; }

LoopStep BootGuard::died_in() { return g_died_in; }

void BootGuard::remember_dark(bool dark) {
    watchdog_hw->scratch[kDarkReg] = kDarkMagic | (dark ? 1u : 0u);
}

bool BootGuard::was_dark() { return g_was_dark; }

void BootGuard::report() {
    const unsigned long n = g_start_number;
    if (g_watchdog_ended_last_run && g_died_at == BootStep::kRunning) {
        printf("boot: the watchdog restarted the box; the previous run stopped in the main loop, "
               "in \"%s\"\n",
               name(g_died_in));
    } else if (g_watchdog_ended_last_run) {
        printf("boot: the watchdog restarted the box; the previous run stopped at \"%s\"\n",
               name(g_died_at));
    } else if (g_restart_asked_for) {
        // Checked before the count, and the count left out: loading new
        // firmware goes through the boot ROM, which uses the scratch
        // registers for itself and so starts the count again from one.
        printf("boot: restarted on request (new firmware, or the 'reboot' command)\n");
    } else if (n == 1) {
        printf("boot: first start since the power came on\n");
    } else {
        printf("boot: start %lu since the power came on, cause unknown\n", n);
    }
}

void BootGuard::arm() { watchdog_enable(kWatchdogMs, true); }

void BootGuard::loop_step(LoopStep s) {
    watchdog_hw->scratch[kLoopReg] = kLoopMagic | static_cast<uint32_t>(s);
}

void BootGuard::step(BootStep s) {
    watchdog_hw->scratch[kStepReg] = kMagic | static_cast<uint32_t>(s);
    watchdog_update();
}

}  // namespace app
