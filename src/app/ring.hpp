// The 24-pixel ring, addressed the way a person sees it.
//
// Position 0 is twelve o'clock and positions count clockwise, whichever way
// the ring happened to be soldered and glued into the lid. Which physical
// pixel that is, and which way the chain runs, are settings — found once with
// the "Ring ausrichten" screen and remembered. Everything that means a
// direction depends on it: the game is "press at twelve o'clock", and the
// compass is only a compass if north is where the arrow on the case says.
//
// Positions can be fractional. A light at 3.5 is half on pixel 3 and half on
// pixel 4, which is what lets a hand or the station glide round instead of
// hopping in fifteen-degree steps.
//
// Colours are floats from 0 to 1, summed and clipped when shown, so layers
// can simply be drawn on top of each other. They go through the pixel
// driver's gamma curve afterwards, which is steep: 0.15 comes out as almost
// nothing, so "dim" here means about 0.2 to 0.3.

#pragma once

#include <cstdint>

#include "app/colour.hpp"
#include "board_config.hpp"
#include "drivers/neopixels.hpp"

namespace app {

class Ring {
public:
    static constexpr int kCount = static_cast<int>(board::RING_PIXELS);

    explicit Ring(drivers::NeoPixels &pixels) : pixels_(pixels) {}

    void set_orientation(uint8_t offset, bool reversed) {
        offset_ = offset % kCount;
        reversed_ = reversed;
    }

    void clear();
    void fill(const Rgb &c);

    // Whole pixels. Position wraps, so -1 is the pixel before twelve.
    void set(int pos, const Rgb &c);
    void add(int pos, const Rgb &c);

    // A point of light at a fractional position, shared between the two
    // pixels it lies between.
    void dot(float pos, const Rgb &c);

    // A lit arc from `from` clockwise for `length` pixels, the last one
    // fading in proportion to the fraction.
    void arc(float from, float length, const Rgb &c);

    // Every colour is sent this many times brighter than drawn, before the
    // gamma curve, and clipped at full. The faces were pitched at 1.0 and
    // looked a little dim in the room, so it is more than that by default.
    // Through the gamma curve 1.4 is about two and a half times the light.
    static constexpr float kDefaultLift = 1.4f;
    void  set_lift(float k) {
        lift_ = k;
        have_last_ = false;
    }
    float lift() const { return lift_; }

    // How bright the whole ring is sent, 255 full; see
    // NeoPixels::set_after_gamma. The app puts it back to full every frame,
    // so only a mode that asks for it is dimmed.
    void set_dim(uint8_t level);

    // Sends the frame if it differs from the last one sent. Returns true if
    // it did. `force` resends regardless, to heal a glitched frame.
    bool show(bool force = false);

    // Lights one physical pixel directly, bypassing the orientation — only
    // for the screen that sets the orientation.
    void set_physical(int index, const Rgb &c);

    // For the serial console: which positions are lit, as a 24-character bar.
    void describe(char out[kCount + 1]) const;

    drivers::NeoPixels &pixels() { return pixels_; }

    // Something else (the orbit animation) drew straight to the pixels, so
    // the next show() must not assume it knows what is on them.
    void invalidate() { have_last_ = false; }

private:
    int physical(int pos) const;

    drivers::NeoPixels &pixels_;
    uint8_t             offset_ = 0;
    bool                reversed_ = false;

    Rgb     buf_[kCount];            // indexed by physical pixel
    uint8_t last_[kCount][3] = {};
    bool    have_last_ = false;
    float   lift_ = kDefaultLift;
};

}  // namespace app
