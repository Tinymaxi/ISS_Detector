#include "net/ntp.hpp"

#include <cstring>

#include "lwip/dns.h"
#include "lwip/pbuf.h"
#include "lwip/udp.h"

namespace net {
namespace {

constexpr uint16_t kNtpPort = 123;
constexpr size_t   kPacketLen = 48;
constexpr uint32_t kReplyTimeoutMs = 4000;
constexpr uint32_t kDnsTimeoutMs = 8000;

// Seconds between the NTP epoch (1900) and the Unix one (1970).
constexpr uint32_t kNtpToUnix = 2208988800u;

// Anything earlier than this is not a time, it is a broken server. 2026-01-01.
constexpr uint32_t kEarliestPlausible = 1767225600u;

// Three independent operators, so one being down or blocked is not the end.
const char *const kServers[] = {"pool.ntp.org", "time.cloudflare.com", "time.google.com"};
constexpr int     kServerCount = sizeof(kServers) / sizeof(kServers[0]);
constexpr int     kMaxTries = 2 * kServerCount;

uint32_t be32(const uint8_t *p) {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

}  // namespace

bool Ntp::start(Done done, void *arg) {
    if (state_ != State::kIdle) return false;
    done_ = done;
    arg_ = arg;
    tries_ = 0;
    try_server();
    return true;
}

void Ntp::try_server() {
    if (tries_ >= kMaxTries) {
        finish(false, 0, 0);
        return;
    }
    tries_++;

    state_ = State::kResolving;
    deadline_ = make_timeout_time_ms(kDnsTimeoutMs);

    const err_t err = dns_gethostbyname(kServers[server_index_], &server_, &Ntp::on_dns, this);
    if (err == ERR_OK) {
        send_request();  // the address was already cached
    } else if (err != ERR_INPROGRESS) {
        next_server();
    }
}

void Ntp::next_server() {
    server_index_ = (server_index_ + 1) % kServerCount;
    try_server();
}

void Ntp::on_dns(const char *, const ip_addr_t *addr, void *arg) {
    Ntp *self = static_cast<Ntp *>(arg);
    if (self->state_ != State::kResolving) return;  // an answer to a question we gave up on
    if (addr == nullptr) {
        self->next_server();
        return;
    }
    self->server_ = *addr;
    self->send_request();
}

void Ntp::send_request() {
    if (pcb_ == nullptr) {
        pcb_ = udp_new_ip_type(IPADDR_TYPE_ANY);
        if (pcb_ == nullptr) {
            finish(false, 0, 0);
            return;
        }
        udp_recv(pcb_, &Ntp::on_packet, this);
    }

    struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, kPacketLen, PBUF_RAM);
    if (p == nullptr) {
        finish(false, 0, 0);
        return;
    }
    uint8_t *req = static_cast<uint8_t *>(p->payload);
    memset(req, 0, kPacketLen);
    req[0] = 0x23;  // no leap warning, protocol version 4, mode 3 (client)

    sent_us_ = time_us_64();
    const err_t err = udp_sendto(pcb_, p, &server_, kNtpPort);
    pbuf_free(p);

    if (err != ERR_OK) {
        next_server();
        return;
    }
    state_ = State::kWaiting;
    deadline_ = make_timeout_time_ms(kReplyTimeoutMs);
}

void Ntp::on_packet(void *arg, struct udp_pcb *, struct pbuf *p, const ip_addr_t *addr,
                    uint16_t port) {
    Ntp *self = static_cast<Ntp *>(arg);
    if (p == nullptr) return;

    uint8_t      reply[kPacketLen];
    const bool   complete = p->tot_len >= kPacketLen &&
                            pbuf_copy_partial(p, reply, kPacketLen, 0) == kPacketLen;
    pbuf_free(p);

    if (self->state_ != State::kWaiting || !complete) return;
    if (port != kNtpPort || !ip_addr_cmp(addr, &self->server_)) return;

    const uint8_t mode = reply[0] & 0x07;
    const uint8_t stratum = reply[1];
    const uint32_t seconds = be32(&reply[40]);   // the server's transmit timestamp
    const uint32_t fraction = be32(&reply[44]);

    // Stratum 0 is a "kiss of death" — the server telling us to go away.
    if (mode != 4 || stratum == 0 || seconds == 0) {
        self->next_server();
        return;
    }

    // Unsigned arithmetic carries this through the NTP rollover in 2036.
    uint32_t unix_s = seconds - kNtpToUnix;
    if (unix_s < kEarliestPlausible) {
        self->next_server();
        return;
    }

    const uint64_t rtt_us = time_us_64() - self->sent_us_;
    uint32_t       ms = static_cast<uint32_t>((static_cast<uint64_t>(fraction) * 1000u) >> 32) +
                        static_cast<uint32_t>(rtt_us / 2000u);
    unix_s += ms / 1000u;
    ms %= 1000u;

    self->finish(true, unix_s, ms);
}

void Ntp::finish(bool ok, uint32_t unix_s, uint32_t frac_ms) {
    // The socket is kept for next time rather than closed here: this can run
    // from inside its own receive callback, and a stray late reply is simply
    // ignored because the state is idle.
    state_ = State::kIdle;
    if (done_ != nullptr) done_(arg_, ok, unix_s, frac_ms);
}

void Ntp::poll() {
    if (state_ == State::kIdle) return;
    if (time_reached(deadline_)) next_server();
}

}  // namespace net
