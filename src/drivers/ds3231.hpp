// DS3231 precision RTC — the clock the box actually keeps time by.
//
// The chip holds UTC, never local time. That keeps it free of time zones and
// of the hour that appears and vanishes twice a year, and it is what the ISS
// maths wants anyway; the firmware turns it into wall-clock time on the way to
// the display.
//
// Writing is possible but deliberately narrow: write() exists for the firmware
// to pass on a time it got from NTP, or one somebody dialled in by hand when
// there is no network. The bring-up sketches never call it, so a test still
// cannot change the thing it is testing.
//
// The registers are BCD, and the hours register carries a 12/24-hour bit. We
// only ever run it in 24-hour mode, but the read honours the bit anyway, so a
// chip someone else configured is not reported as the wrong time entirely.

#pragma once

#include <cstdint>

#include "drivers/soft_i2c.hpp"

namespace drivers {

struct DateTime {
    int year = 2000;
    int month = 1;
    int day = 1;
    int hour = 0;
    int minute = 0;
    int second = 0;
};

class Ds3231 {
public:
    static constexpr uint8_t kDefaultAddr = 0x68;

    explicit Ds3231(SoftI2C &bus, uint8_t addr = kDefaultAddr);

    // Address-only probe: true if the chip acknowledges.
    bool present();

    bool read(DateTime &out);

    // Sets the time, in 24-hour mode, and clears the oscillator-stop flag so
    // that lost_power() reports on the chip's life from this moment on. The
    // chip restarts its seconds divider on the write, so call this on a second
    // boundary and the two stay in step to within a few milliseconds.
    bool write(const DateTime &t);

    // The oscillator-stop flag, register 0x0F bit 7. It latches whenever the
    // oscillator has stopped, which on this board means USB and the coin cell
    // were *both* gone — so a clear flag is the proof that BT1 did its job.
    // Reading it never clears it; only a write would, and we do not write.
    bool lost_power(bool &flag);

    // The on-chip temperature sensor, 0.25 C per step. It is what the chip
    // uses to trim the crystal; a plausible room temperature is a good sign
    // the die is really talking rather than the bus echoing something.
    bool temperature_c(float &celsius);

private:
    SoftI2C &bus_;
    uint8_t  addr_;
};

}  // namespace drivers
