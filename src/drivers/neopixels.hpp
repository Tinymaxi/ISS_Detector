// WS2812 chain driven by PIO.
//
// The ring and the seven-segment sit on one data line — ring DOUT into
// seg DIN — so they are a single chain to this driver. Ring pixels occupy
// indices [0, NEOPIXEL_RING), the seven-segment follows.
//
// Two things happen between set() and the wire:
//
//   Gamma correction, because WS2812 brightness is linear in PWM duty but the
//   eye is not. Without it a "half brightness" pixel looks nearly full.
//
//   A current budget. 56 pixels at full white would draw about 3.4 A, far past
//   what the supply or the USB-C breakout will give. Rather than capping
//   brightness globally — which would dim a single lit pixel for no reason —
//   the whole frame is measured and scaled only when it would exceed budget.
//   A lone ISS pixel stays bright; a full-ring white flash gets dimmed.

#pragma once

#include <cstdint>

#include "hardware/pio.h"
#include "pico/stdlib.h"
#include "pico/time.h"

namespace drivers {

class NeoPixels {
public:
    static constexpr uint kMaxPixels = 64;

    // 400 mA suits bring-up over a laptop's USB port. Raise it once the box
    // runs from the 5 V Raspberry Pi supply.
    NeoPixels(uint pin, uint count, uint32_t current_budget_ma = 400);

    void init(PIO pio = pio0);

    void set(uint index, uint8_t r, uint8_t g, uint8_t b);
    void set_hsv(uint index, float hue_deg, float sat = 1.0f, float val = 1.0f);
    void fill(uint8_t r, uint8_t g, uint8_t b);
    void clear();

    // Multiplies everything by v/255 before gamma. Use for fades; the current
    // budget is enforced separately and always.
    void set_master_brightness(uint8_t v) { master_ = v; }

    // Multiplies everything by v/255 *after* gamma, keeping anything lit at
    // least at the lowest step, so a dimmed picture keeps its faint parts
    // rather than losing them to the gamma curve.
    void set_after_gamma(uint8_t v) { after_ = v; }
    uint8_t after_gamma() const { return after_; }
    void set_current_budget_ma(uint32_t ma) { budget_ma_ = ma; }

    // Estimated draw of the last frame actually sent, after any scaling.
    uint32_t last_frame_ma() const { return last_ma_; }

    // Applies brightness, gamma and the current budget, then pushes the frame.
    // Does nothing while frames are running (below).
    void show();

    uint count() const { return count_; }

    // The word for one pixel as the PIO shifts it out, with the master
    // brightness and gamma applied (but no current budget).
    uint32_t encode(uint8_t r, uint8_t g, uint8_t b) const;

    // Hands the chain over to a hardware timer and a DMA channel, which send
    // `frame_count` ready-encoded frames of count() words each, one after
    // another, one every `frame_us`, round and round, however busy the main
    // loop is. For lighting the LEDs less often than their own lowest step.
    // The frames are read in place, so they may be changed while running.
    void start_frames(const uint32_t *frames, uint frame_count, uint frame_us);
    void stop_frames();
    bool frames_running() const { return frames_running_; }

private:
    struct Rgb {
        uint8_t r, g, b;
    };

    PIO      pio_ = nullptr;
    uint     sm_ = 0;
    uint     offset_ = 0;
    uint     pin_;
    uint     count_;
    uint32_t budget_ma_;
    uint8_t  master_ = 255;
    uint8_t  after_ = 255;
    uint32_t last_ma_ = 0;

    Rgb     buf_[kMaxPixels] = {};
    uint8_t gamma_[256] = {};

    static bool frame_tick(repeating_timer_t *timer);
    uint8_t     after(uint8_t v) const;

    int               dma_ = -1;
    repeating_timer_t timer_{};
    const uint32_t   *frames_ = nullptr;
    uint              frame_count_ = 0;
    volatile uint     frame_index_ = 0;
    volatile bool     frames_running_ = false;
};

}  // namespace drivers
