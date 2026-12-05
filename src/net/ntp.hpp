// One question to a time server: what time is it?
//
// SNTP, the simple end of NTP: a 48-byte UDP packet out, one back carrying the
// server's clock. The answer is good to a few tens of milliseconds over a home
// connection, which is far better than the box needs — the ISS countdown wants
// the second right, not the millisecond.
//
// The reply is corrected for half the round trip, on the assumption that the
// packet took as long to come back as it took to get there.
//
// Like everything in net/, start() only begins the exchange. The answer
// arrives in the callback, from inside Wifi::poll().

#pragma once

#include <cstdint>

#include "lwip/ip_addr.h"
#include "pico/stdlib.h"

struct udp_pcb;
struct pbuf;

namespace net {

class Ntp {
public:
    // unix_s and frac_ms are the time at the instant the callback runs.
    using Done = void (*)(void *arg, bool ok, uint32_t unix_s, uint32_t frac_ms);

    // False if a query is already under way.
    bool start(Done done, void *arg);

    // Times out a server that does not answer and moves on to the next.
    void poll();

    bool busy() const { return state_ != State::kIdle; }

private:
    enum class State { kIdle, kResolving, kWaiting };

    void try_server();
    void send_request();
    void next_server();
    void finish(bool ok, uint32_t unix_s, uint32_t frac_ms);

    static void on_dns(const char *name, const ip_addr_t *addr, void *arg);
    static void on_packet(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr,
                          uint16_t port);

    State           state_ = State::kIdle;
    Done            done_ = nullptr;
    void           *arg_ = nullptr;
    struct udp_pcb *pcb_ = nullptr;
    ip_addr_t       server_{};
    int             server_index_ = 0;
    int             tries_ = 0;
    uint64_t        sent_us_ = 0;
    absolute_time_t deadline_{};
};

}  // namespace net
