#include "drivers/ds3231.hpp"

namespace drivers {
namespace {

int from_bcd(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }

uint8_t to_bcd(int v) { return static_cast<uint8_t>(((v / 10) << 4) | (v % 10)); }

// 1 = Monday ... 7 = Sunday. The chip only stores what it is given and counts
// on from there; nothing in it checks the weekday against the date. Sakamoto's
// method.
int day_of_week(int y, int m, int d) {
    static const int kOffsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) y -= 1;
    const int sunday_zero = (y + y / 4 - y / 100 + y / 400 + kOffsets[m - 1] + d) % 7;
    return sunday_zero == 0 ? 7 : sunday_zero;
}

}  // namespace

Ds3231::Ds3231(SoftI2C &bus, uint8_t addr) : bus_(bus), addr_(addr) {}

bool Ds3231::present() { return bus_.probe(addr_); }

bool Ds3231::read(DateTime &out) {
    uint8_t reg = 0x00;
    uint8_t t[7] = {};
    if (!bus_.write_then_read(addr_, &reg, 1, t, sizeof(t))) return false;

    out.second = from_bcd(t[0] & 0x7F);
    out.minute = from_bcd(t[1] & 0x7F);

    // Bit 6 set means 12-hour mode, and then bit 5 is AM/PM rather than part
    // of the tens digit.
    if (t[2] & 0x40) {
        out.hour = from_bcd(t[2] & 0x1F) % 12;
        if (t[2] & 0x20) out.hour += 12;
    } else {
        out.hour = from_bcd(t[2] & 0x3F);
    }

    out.day = from_bcd(t[4] & 0x3F);
    out.month = from_bcd(t[5] & 0x1F);
    out.year = 2000 + from_bcd(t[6]);
    return true;
}

bool Ds3231::write(const DateTime &t) {
    if (t.year < 2000 || t.year > 2099) return false;

    const uint8_t frame[8] = {
        0x00,  // start at the seconds register
        to_bcd(t.second),
        to_bcd(t.minute),
        to_bcd(t.hour),  // bit 6 clear: 24-hour mode
        static_cast<uint8_t>(day_of_week(t.year, t.month, t.day)),
        to_bcd(t.day),
        to_bcd(t.month),
        to_bcd(t.year - 2000),
    };
    if (!bus_.write(addr_, frame, sizeof(frame))) return false;

    // EOSC (control bit 7) set would stop the oscillator on battery, which is
    // exactly when it is needed. It powers up clear; make sure it still is.
    uint8_t reg = 0x0E;
    uint8_t control = 0;
    if (bus_.write_then_read(addr_, &reg, 1, &control, 1) && (control & 0x80)) {
        const uint8_t fix[2] = {0x0E, static_cast<uint8_t>(control & 0x7F)};
        bus_.write(addr_, fix, 2);
    }

    // Clear OSF (status bit 7): the time is trustworthy again.
    reg = 0x0F;
    uint8_t status = 0;
    if (!bus_.write_then_read(addr_, &reg, 1, &status, 1)) return false;
    const uint8_t clear[2] = {0x0F, static_cast<uint8_t>(status & 0x7F)};
    return bus_.write(addr_, clear, 2);
}

bool Ds3231::lost_power(bool &flag) {
    uint8_t reg = 0x0F;
    uint8_t status = 0;
    if (!bus_.write_then_read(addr_, &reg, 1, &status, 1)) return false;
    flag = (status & 0x80) != 0;
    return true;
}

bool Ds3231::temperature_c(float &celsius) {
    uint8_t reg = 0x11;
    uint8_t t[2] = {};
    if (!bus_.write_then_read(addr_, &reg, 1, t, sizeof(t))) return false;
    celsius = static_cast<int8_t>(t[0]) + (t[1] >> 6) * 0.25f;
    return true;
}

}  // namespace drivers
