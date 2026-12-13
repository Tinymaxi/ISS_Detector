// A start-up that cannot quietly stop.
//
// Bringing the box up means talking to half a dozen parts, and any of them
// can hang the first time it is asked — a sensor caught mid-sentence by a
// pulled plug, a bus held low. Without a watchdog that is a box sitting dark
// until somebody thinks to unplug it again, and this box is for somebody who
// is five.
//
// So the watchdog goes on before anything that can fail, not after, and a
// start-up that stops is simply tried again eight seconds later. Each stage
// also leaves a mark in a register that survives that reset, so the next
// boot can say on the console which stage the last one died in — which turns
// "it keeps restarting" into something that can be fixed.
//
// It also counts the starts since the power came on, in a second register
// with the same lifetime. That tells the two other kinds of restart apart: a
// box that says "first start" although it has been running was reset by its
// supply dipping, and one that says "start 2" was restarted with the power
// still on.

#pragma once

#include <cstdint>

namespace app {

// The stages of start-up, in the order main.cpp goes through them.
enum class BootStep : uint8_t {
    kNone = 0,
    kBus,
    kPixels,
    kControls,
    kGas,
    kDisplay,
    kRadio,
    kEncoder,
    kCo2,
    kApp,
    kRunning,  // start-up finished; the main loop is going round
};

// The parts of one pass of the main loop, for the same purpose. If the
// watchdog ends a run inside the loop, the next start says which part it was
// in: "the main loop" alone is not much to go on.
enum class LoopStep : uint8_t {
    kNone = 0,
    kInput,
    kSounds,
    kGas,
    kWifi,
    kNetwork,
    kTime,
    kAir,
    kAlarms,
    kIss,
    kSky,
    kControls,
    kNight,
    kDraw,
    kLcd,
    kLamp,
    kConsole,
};

class BootGuard {
public:
    // Reads what the previous boot left behind. Call once, straight after
    // stdio_init_all().
    static void begin();

    // Switches the watchdog on, and with it an early warning that notes where
    // the box is stuck a second before the watchdog restarts it. From here
    // every pass of the main loop, and every step(), must come round within
    // the timeout.
    static void arm();

    // Says the box is still going round: once each pass of the main loop.
    static void feed();

    // Marks that start-up has reached this stage.
    static void step(BootStep s);

    // Marks which part of the main loop is running. One register write.
    static void loop_step(LoopStep s);

    // Says on the console how this run began: the first since the power came
    // on, a restart that was asked for, or the watchdog — and then at which
    // stage the previous run stopped.
    static void report();

    static const char *name(BootStep s);
    static const char *name(LoopStep s);

    // True when the watchdog ended the last run. Such a start is meant to go
    // unnoticed: no tune, and back to lights out if the lights were out — a
    // box that hangs at three in the night must not wake the house when it
    // comes back.
    static bool watchdog_restart();
    static LoopStep died_in();  // where in the main loop, after such a start

    // Whether the lights are out, kept where a watchdog restart can read it.
    static void remember_dark(bool dark);
    static bool was_dark();
};

}  // namespace app
