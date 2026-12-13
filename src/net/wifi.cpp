#include "net/wifi.hpp"

#include <cstdio>
#include <cstring>

#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "pico/cyw43_arch.h"

namespace net {
namespace {

constexpr uint32_t kAttemptTimeoutMs = 25000;
constexpr uint32_t kStatusIntervalMs = 250;
constexpr uint32_t kLinkWatchIntervalMs = 2000;
constexpr int      kBadChecksBeforeDrop = 3;

// Security modes to try, in order, cycling. WPA2 with AES is what almost every
// home router offers, including the ones that also offer WPA3. The second
// covers routers set to WPA3 only, the third old ones still mixing in TKIP.
constexpr uint32_t kAuthModes[] = {
    CYW43_AUTH_WPA2_AES_PSK,
    CYW43_AUTH_WPA3_WPA2_AES_PSK,
    CYW43_AUTH_WPA2_MIXED_PSK,
};
constexpr uint32_t kAuthModeCount = sizeof(kAuthModes) / sizeof(kAuthModes[0]);

// How long to wait before attempt n+1. Quick at first, because the first
// failures are usually just the wrong security mode; slow later, because by
// then the router is simply off and there is no point hammering the radio.
uint32_t retry_delay_ms(uint32_t failures) {
    if (failures <= kAuthModeCount) return 1500;
    if (failures <= 8) return 15000;
    if (failures <= 20) return 60000;
    return 300000;
}

// What the driver is doing, kept through a watchdog restart: RAM keeps its
// contents then, and this is left out of what is cleared at start-up. A
// power-up leaves rubbish in it, which the magic number tells apart.
uint32_t __uninitialized_ram(g_in_chip);
constexpr uint32_t kInChipMagic = 0xC4300000u;
const char        *g_hung_in = nullptr;

enum ChipCall : uint32_t {
    kNothing, kStart, kPowerDown, kStation, kPowerSaving, kLeave, kJoin,
    kLinkStatus, kPoll, kScan, kScanStatus, kSignal, kChipCallCount,
};
const char *const kChipCallName[kChipCallCount] = {
    "", "start", "power down", "station mode", "power saving", "leave", "join",
    "link status", "poll", "scan", "scan status", "signal",
};

// How long one call into the chip may take, all its commands together; see
// cyw43_box_config.h. A call takes a few milliseconds when the chip is well.
// Starting it loads its firmware, which takes about half a second.
constexpr uint32_t kChipCallMs = 2000;
constexpr uint32_t kChipStartMs = 5000;

// The time limit of the call running now, and whether one has run out since
// poll() last looked.
bool            g_chip_timed = false;
absolute_time_t g_chip_deadline{};
bool            g_chip_ran_out = false;
uint32_t        g_chip_limit_ms = 0;  // set from the console, to try this out; 0 for the above

// After the chip has stopped answering, the pause before it is switched on
// again: short the first time, longer if it keeps happening.
uint32_t stall_pause_ms(uint32_t stalls) {
    if (stalls <= 1) return 2000;
    if (stalls <= 3) return 60000;
    return 300000;
}

template <typename F>
auto in_chip(ChipCall call, F f) {
    struct Mark {
        explicit Mark(ChipCall c) {
            g_in_chip = kInChipMagic | c;
            const uint32_t ms = g_chip_limit_ms != 0              ? g_chip_limit_ms
                                : (c == kStart || c == kStation) ? kChipStartMs
                                                                 : kChipCallMs;
            g_chip_deadline = make_timeout_time_ms(ms);
            g_chip_timed = true;
        }
        ~Mark() {
            g_chip_timed = false;
            g_in_chip = kInChipMagic | kNothing;
        }
    } mark(call);
    return f();
}

}  // namespace

// The driver asks this each time round its waits for the chip.
extern "C" bool iss_box_chip_time_is_up(void) {
    if (!g_chip_timed || !time_reached(g_chip_deadline)) return false;
    g_chip_ran_out = true;
    return true;
}

const char *Wifi::hung_in() { return g_hung_in; }

void     Wifi::set_call_limit_ms(uint32_t ms) { g_chip_limit_ms = ms; }
uint32_t Wifi::call_limit_ms() { return g_chip_limit_ms; }
uint32_t Wifi::built_in_call_limit_ms() { return kChipCallMs; }

// The chip's power saving lets it doze between beacons. With a weak signal
// and joins that fail, a join started while it dozes could wait for it for
// good, hanging the main loop until the watchdog restarted the box (seen on
// the box in December 2026). The radio is on for minutes a day at most, so
// saving power there saves nothing worth having.
void Wifi::no_power_saving() {
    const int rc = in_chip(kPowerSaving, [] { return cyw43_wifi_pm(&cyw43_state, CYW43_NONE_PM); });
    if (rc != 0) printf("wifi: could not switch power saving off (%d)\n", rc);
}

bool Wifi::begin() {
    // Before anything here overwrites it: what the driver was doing when the
    // last run stopped. Only worth saying after a watchdog restart.
    const uint32_t was = g_in_chip;
    const uint32_t call = was & 0xFFFFu;
    if ((was & 0xFFFF0000u) == kInChipMagic && call != kNothing && call < kChipCallCount) {
        g_hung_in = kChipCallName[call];
    }
    g_in_chip = kInChipMagic | kNothing;

    // Channels 12 and 13 are legal across Europe and routers there do pick
    // them, but the chip's "worldwide" default will not go above 11.
    if (in_chip(kStart, [] { return cyw43_arch_init_with_country(CYW43_COUNTRY_SWITZERLAND); }) != 0) {
        state_ = State::kOff;
        return false;
    }
    in_chip(kStation, [] { cyw43_arch_enable_sta_mode(); });
    no_power_saving();
    state_ = State::kIdle;
    return true;
}

// A new join takes over from whatever the chip was doing, so there is no
// leaving the network first — as the SDK's own retries do. Leaving and then
// joining had the chip stop answering for seconds at a time (seen on the box
// in December 2026).
void Wifi::connect(const char *ssid, const char *password) {
    if (state_ == State::kOff || (radio_down_ && !stalled_)) return;

    strncpy(ssid_, ssid ? ssid : "", sizeof(ssid_) - 1);
    ssid_[sizeof(ssid_) - 1] = '\0';
    strncpy(password_, password ? password : "", sizeof(password_) - 1);
    password_[sizeof(password_) - 1] = '\0';

    failures_ = 0;
    attempt_ = 0;
    failure_ = Failure::kNone;

    if (ssid_[0] == '\0') {
        state_ = State::kIdle;
        return;
    }
    if (stalled_) {
        state_ = State::kWaiting;  // joined once the chip is back on
        return;
    }
    start_attempt();
}

void Wifi::disconnect() {
    if (state_ == State::kOff) return;
    if (!radio_down_) in_chip(kLeave, [] { return cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA); });
    ssid_[0] = '\0';
    password_[0] = '\0';
    state_ = State::kIdle;
}

// Off is the chip powered down altogether, not just its station mode put
// away: switched on again it starts from cold, with its firmware loaded
// afresh, which takes about a second. Only putting station mode away and
// back left the chip, now and then, not answering at all — every command it
// was sent then waited out its timeout, and enough of those in a row held
// the main loop up past the watchdog (seen on the box in December 2026).
void Wifi::set_radio(bool on) {
    if (state_ == State::kOff) return;  // no working radio to switch
    if (!on) {
        ssid_[0] = '\0';
        password_[0] = '\0';
        state_ = State::kIdle;
        scanning_ = false;
        stalled_ = false;  // off stays off, also for a chip waiting to come back on
        if (!radio_down_) {
            // No leaving the network first: powering the chip down drops the
            // link anyway, and a chip in a bad way makes even that one command
            // wait out its timeout.
            in_chip(kPowerDown, [] { cyw43_arch_deinit(); });
            radio_down_ = true;
        }
    } else if (radio_down_) {
        stalled_ = false;  // wanted now, whatever pause it was waiting out
        if (!power_up()) return;  // still down; the next try may do better
        state_ = State::kIdle;
    }
}

bool Wifi::power_up() {
    if (in_chip(kStart, [] { return cyw43_arch_init_with_country(CYW43_COUNTRY_SWITZERLAND); }) != 0) {
        printf("wifi: the chip did not start again\n");
        return false;
    }
    in_chip(kStation, [] { cyw43_arch_enable_sta_mode(); });
    no_power_saving();
    radio_down_ = false;
    return true;
}

// A call into the chip ran out of time: the chip has stopped answering, or
// answers too slowly to be of any use. Switched off and on again it starts
// from cold, with its firmware loaded afresh, which is what brings it back.
// Meanwhile the box carries on without it — the screens say "kein Empfang" —
// and the network it was on is joined again once it is back.
void Wifi::chip_stalled() {
    g_chip_ran_out = false;
    if (radio_down_) return;  // switched off already
    stalls_++;
    const uint32_t pause_ms = stall_pause_ms(stalls_);
    printf("wifi: the chip stopped answering; switched off, on again in %lu s\n",
           static_cast<unsigned long>(pause_ms / 1000));
    in_chip(kPowerDown, [] { cyw43_arch_deinit(); });
    radio_down_ = true;
    stalled_ = true;
    wake_at_ = make_timeout_time_ms(pause_ms);
    scanning_ = false;
    if (ssid_[0] != '\0') {
        failure_ = Failure::kOther;
        state_ = State::kWaiting;
    } else {
        state_ = State::kIdle;
    }
}

void Wifi::wake_after_stall() {
    stalled_ = false;
    if (!power_up()) {
        stalls_++;
        stalled_ = true;
        wake_at_ = make_timeout_time_ms(stall_pause_ms(stalls_));
        return;
    }
    if (g_chip_ran_out) return;  // already not answering again: the next poll() switches it off
    printf("wifi: the chip is on again\n");
    if (state_ == State::kWaiting) retry_at_ = get_absolute_time();  // and joins straight away
}

void Wifi::start_attempt() {
    const bool     open = password_[0] == '\0';
    const uint32_t auth = open ? CYW43_AUTH_OPEN : kAuthModes[attempt_ % kAuthModeCount];
    attempt_++;

    const int rc = in_chip(kJoin, [&] { return cyw43_arch_wifi_connect_async(ssid_, open ? nullptr : password_, auth); });
    if (rc != 0) {
        attempt_failed(Failure::kOther);
        return;
    }
    state_ = State::kConnecting;
    deadline_ = make_timeout_time_ms(kAttemptTimeoutMs);
    next_check_ = make_timeout_time_ms(kStatusIntervalMs);
}

void Wifi::attempt_failed(Failure why) {
    failure_ = why;
    failures_++;
    state_ = State::kWaiting;
    retry_at_ = make_timeout_time_ms(retry_delay_ms(failures_));
}

void Wifi::poll() {
    if (state_ == State::kOff) return;  // nothing to talk to
    if (g_chip_ran_out) chip_stalled();
    if (stalled_ && time_reached(wake_at_)) wake_after_stall();
    if (radio_down_) return;

    in_chip(kPoll, [] { cyw43_arch_poll(); });

    if (scanning_ && !in_chip(kScanStatus, [] { return cyw43_wifi_scan_active(&cyw43_state); })) {
        scanning_ = false;
        // Strongest first: the network somebody wants is nearly always the
        // one their box is sitting next to.
        for (int i = 1; i < scan_count_; i++) {
            const ScanEntry key = scan_[i];
            int             j = i - 1;
            while (j >= 0 && scan_[j].rssi < key.rssi) {
                scan_[j + 1] = scan_[j];
                j--;
            }
            scan_[j + 1] = key;
        }
    }

    switch (state_) {
        case State::kConnecting: {
            if (!time_reached(next_check_)) break;
            next_check_ = make_timeout_time_ms(kStatusIntervalMs);

            const int link = in_chip(kLinkStatus, [] { return cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA); });
            if (link == CYW43_LINK_UP) {
                state_ = State::kUp;
                failure_ = Failure::kNone;
                bad_checks_ = 0;
                stalls_ = 0;
                next_check_ = make_timeout_time_ms(kLinkWatchIntervalMs);
            } else if (link == CYW43_LINK_BADAUTH) {
                attempt_failed(Failure::kBadPassword);
            } else if (link == CYW43_LINK_NONET) {
                attempt_failed(Failure::kNotFound);
            } else if (link == CYW43_LINK_FAIL) {
                attempt_failed(Failure::kOther);
            } else if (time_reached(deadline_)) {
                attempt_failed(Failure::kTimeout);
            }
            break;
        }

        case State::kUp: {
            if (!time_reached(next_check_)) break;
            next_check_ = make_timeout_time_ms(kLinkWatchIntervalMs);

            // One bad reading is not a dropped link — the chip reports odd
            // states for a moment while it roams or renews its lease.
            if (in_chip(kLinkStatus, [] { return cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA); }) == CYW43_LINK_UP) {
                bad_checks_ = 0;
            } else if (++bad_checks_ >= kBadChecksBeforeDrop) {
                bad_checks_ = 0;
                attempt_ = 0;  // start again from the mode that worked last time round
                attempt_failed(Failure::kOther);
            }
            break;
        }

        case State::kWaiting:
            if (!scanning_ && ssid_[0] != '\0' && time_reached(retry_at_)) start_attempt();
            break;

        case State::kIdle:
        case State::kOff:
            break;
    }
}

int Wifi::rssi() const {
    if (state_ != State::kUp) return 0;
    int32_t value = 0;
    if (in_chip(kSignal, [&] { return cyw43_wifi_get_rssi(&cyw43_state, &value); }) != 0) return 0;
    return static_cast<int>(value);
}

void Wifi::ip_string(char *out, size_t len) const {
    if (len == 0) return;
    if (state_ != State::kUp) {
        snprintf(out, len, "-");
        return;
    }
    const ip4_addr_t *addr = netif_ip4_addr(&cyw43_state.netif[CYW43_ITF_STA]);
    snprintf(out, len, "%s", ip4addr_ntoa(addr));
}

bool Wifi::start_scan() {
    if (state_ == State::kOff || radio_down_) return false;
    if (scanning_) return true;

    // The chip cannot join and scan at once. A join in progress is set aside;
    // it is retried from the top once the scan is over, if nobody has picked
    // a different network by then.
    if (state_ == State::kConnecting) {
        in_chip(kLeave, [] { return cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA); });
        state_ = State::kWaiting;
        retry_at_ = make_timeout_time_ms(1000);
    }

    scan_count_ = 0;
    cyw43_wifi_scan_options_t options = {};
    if (in_chip(kScan, [&] { return cyw43_wifi_scan(&cyw43_state, &options, this, &Wifi::on_scan_result); }) != 0) {
        return false;
    }
    scanning_ = true;
    return true;
}

int Wifi::on_scan_result(void *env, const cyw43_ev_scan_result_t *result) {
    if (env == nullptr || result == nullptr) return 0;
    static_cast<Wifi *>(env)->add_scan_result(reinterpret_cast<const char *>(result->ssid),
                                              result->ssid_len, result->rssi,
                                              result->auth_mode != 0);
    return 0;
}

void Wifi::add_scan_result(const char *ssid, size_t len, int16_t rssi, bool secured) {
    // Hidden networks announce themselves with an empty name; there is nothing
    // to show for them and nothing to select.
    if (len == 0 || len > 32 || ssid[0] == '\0') return;

    // A network is reported once per access point and once per channel sweep.
    // Keep one line per name, at the best strength heard.
    for (int i = 0; i < scan_count_; i++) {
        if (strlen(scan_[i].ssid) == len && memcmp(scan_[i].ssid, ssid, len) == 0) {
            if (rssi > scan_[i].rssi) scan_[i].rssi = rssi;
            return;
        }
    }

    int slot = scan_count_;
    if (slot >= kMaxScan) {
        // Full: the weakest makes way, if this one is stronger.
        slot = 0;
        for (int i = 1; i < kMaxScan; i++) {
            if (scan_[i].rssi < scan_[slot].rssi) slot = i;
        }
        if (scan_[slot].rssi >= rssi) return;
    } else {
        scan_count_++;
    }

    memcpy(scan_[slot].ssid, ssid, len);
    scan_[slot].ssid[len] = '\0';
    scan_[slot].rssi = rssi;
    scan_[slot].secured = secured;
}

}  // namespace net
