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

}  // namespace

bool Wifi::begin() {
    // Channels 12 and 13 are legal across Europe and routers there do pick
    // them, but the chip's "worldwide" default will not go above 11.
    if (cyw43_arch_init_with_country(CYW43_COUNTRY_SWITZERLAND) != 0) {
        state_ = State::kOff;
        return false;
    }
    cyw43_arch_enable_sta_mode();
    state_ = State::kIdle;
    return true;
}

void Wifi::connect(const char *ssid, const char *password) {
    if (state_ == State::kOff || radio_down_) return;
    if (state_ == State::kConnecting || state_ == State::kUp) {
        cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    }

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
    start_attempt();
}

void Wifi::disconnect() {
    if (state_ == State::kOff) return;
    cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    ssid_[0] = '\0';
    password_[0] = '\0';
    state_ = State::kIdle;
}

void Wifi::set_radio(bool on) {
    if (state_ == State::kOff) return;  // no working radio to switch
    if (!on && !radio_down_) {
        disconnect();
        cyw43_arch_disable_sta_mode();
        radio_down_ = true;
    } else if (on && radio_down_) {
        cyw43_arch_enable_sta_mode();
        radio_down_ = false;
    }
}

void Wifi::start_attempt() {
    const bool     open = password_[0] == '\0';
    const uint32_t auth = open ? CYW43_AUTH_OPEN : kAuthModes[attempt_ % kAuthModeCount];
    attempt_++;

    const int rc = cyw43_arch_wifi_connect_async(ssid_, open ? nullptr : password_, auth);
    if (rc != 0) {
        attempt_failed(Failure::kOther);
        return;
    }
    state_ = State::kConnecting;
    deadline_ = make_timeout_time_ms(kAttemptTimeoutMs);
    next_check_ = make_timeout_time_ms(kStatusIntervalMs);
}

void Wifi::attempt_failed(Failure why) {
    cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    failure_ = why;
    failures_++;
    state_ = State::kWaiting;
    retry_at_ = make_timeout_time_ms(retry_delay_ms(failures_));
}

void Wifi::poll() {
    if (state_ == State::kOff) return;

    cyw43_arch_poll();

    if (scanning_ && !cyw43_wifi_scan_active(&cyw43_state)) {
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

            const int link = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
            if (link == CYW43_LINK_UP) {
                state_ = State::kUp;
                failure_ = Failure::kNone;
                bad_checks_ = 0;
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
            if (cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) == CYW43_LINK_UP) {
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
    if (cyw43_wifi_get_rssi(&cyw43_state, &value) != 0) return 0;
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
        cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
        state_ = State::kWaiting;
        retry_at_ = make_timeout_time_ms(1000);
    }

    scan_count_ = 0;
    cyw43_wifi_scan_options_t options = {};
    if (cyw43_wifi_scan(&cyw43_state, &options, this, &Wifi::on_scan_result) != 0) return false;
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
