// The WiFi link: joining, staying joined, and listing what is in range.
//
// Nothing here blocks. Joining a network takes several seconds and can fail
// in three different ways, and the box has a ring to animate and a knob to
// answer while that happens — so connect() only starts the attempt, and
// poll() walks it forward from the main loop.
//
// Once given a network it does not give up: a failed attempt is retried with
// a growing pause, and a link that drops is picked up again. A router that is
// rebooted at three in the morning should not need anybody to press anything.
//
// Nor should a chip that stops answering. Every call into it has a time limit
// (see cyw43_box_config.h); one that runs out has the chip switched off, and
// on again a moment later from cold, and the network joined again. Before,
// such a chip held the main loop until the watchdog restarted the whole box.
//
// The security type is not asked for, because nobody setting up a toy with a
// knob should have to know whether their router speaks WPA2 or WPA3. The
// attempts simply rotate through the modes the chip offers; the common one
// goes first and the others follow on retry.

#pragma once

#include <cstddef>
#include <cstdint>

#include "pico/stdlib.h"

// The driver's scan record, declared here at global scope so that this header
// does not have to pull in the whole wireless stack.
struct _cyw43_ev_scan_result_t;

namespace net {

struct ScanEntry {
    char    ssid[33] = {};
    int16_t rssi = 0;      // dBm; closer to zero is stronger
    bool    secured = false;
};

class Wifi {
public:
    static constexpr int kMaxScan = 16;

    enum class State {
        kOff,         // the radio did not come up; nothing else here will work
        kIdle,        // up, with no network to join
        kConnecting,  // an attempt is in the air
        kUp,          // joined, with an address
        kWaiting,     // the last attempt failed; another is scheduled
    };

    enum class Failure { kNone, kNotFound, kBadPassword, kTimeout, kOther };

    // Powers the radio and puts it in station mode. This also loads a program
    // into PIO1, so it has to run before the rotary encoder claims address 0
    // there — see main.cpp.
    bool begin();

    // Runs the network stack and advances whatever is in progress. Call every
    // time round the main loop; in poll mode nothing happens between calls.
    void poll();

    // Starts joining, replacing any network already in use. An empty password
    // means an open network.
    void connect(const char *ssid, const char *password);

    // Leaves the network and stops retrying.
    void disconnect();

    // Switches the radio's WiFi side off altogether, or on again. Off, it
    // leaves any network, stops trying to join one, refuses to scan and sends
    // nothing at all; on, it is ready for connect() again.
    void set_radio(bool on);
    bool radio_on() const { return !radio_down_; }

    State   state() const { return state_; }
    bool    up() const { return state_ == State::kUp; }
    bool    radio_ok() const { return state_ != State::kOff; }
    Failure last_failure() const { return failure_; }

    // Failed attempts since connect() was last called. The setup screen waits
    // for a couple before it tells somebody their password is wrong, because
    // the first failure may only mean the wrong security mode was tried.
    uint32_t failures() const { return failures_; }

    const char *ssid() const { return ssid_; }
    int         rssi() const;  // dBm, or 0 when not joined
    void        ip_string(char *out, size_t len) const;

    // Looks for networks. Results arrive over the next few seconds; they are
    // sorted strongest first once scanning() goes false. Starting a scan sets
    // aside any join in progress.
    bool             start_scan();
    bool             scanning() const { return scanning_; }
    int              scan_count() const { return scan_count_; }
    const ScanEntry &scan(int i) const { return scan_[i]; }

private:
    void no_power_saving();

public:
    // After a watchdog restart: what the WiFi chip's driver was doing when
    // the previous run stopped, or nullptr if it was doing nothing.
    static const char *hung_in();

    // The time one call into the chip may take before the chip counts as not
    // answering, and is switched off and on again. Changeable from the
    // console, to try that out; 0 goes back to the built-in limit.
    static void     set_call_limit_ms(uint32_t ms);
    static uint32_t call_limit_ms();
    static uint32_t built_in_call_limit_ms();

private:
    bool power_up();
    void chip_stalled();
    void wake_after_stall();
    void start_attempt();
    void attempt_failed(Failure why);
    static int on_scan_result(void *env, const ::_cyw43_ev_scan_result_t *result);
    void       add_scan_result(const char *ssid, size_t len, int16_t rssi, bool secured);

    State    state_ = State::kOff;
    Failure  failure_ = Failure::kNone;
    uint32_t failures_ = 0;
    uint32_t attempt_ = 0;

    char ssid_[33] = {};
    char password_[65] = {};

    absolute_time_t deadline_{};     // when the current attempt is abandoned
    absolute_time_t next_check_{};   // rate limit on asking the chip for status
    absolute_time_t retry_at_{};
    int             bad_checks_ = 0;

    bool      scanning_ = false;
    bool      radio_down_ = false;  // switched off with set_radio(), or after it stopped answering
    bool      stalled_ = false;     // switched off because it stopped answering; back on at wake_at_
    absolute_time_t wake_at_{};
    uint32_t  stalls_ = 0;          // times in a row; the pause before it comes back grows
    ScanEntry scan_[kMaxScan];
    int       scan_count_ = 0;
};

}  // namespace net
