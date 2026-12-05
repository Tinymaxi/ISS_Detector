// The smallest HTTP client that will fetch two lines of text.
//
// One GET at a time, HTTP/1.0, plain TCP, the whole reply collected into a
// fixed buffer and handed over when the server closes the connection. No
// redirects, no keep-alive, no TLS.
//
// No TLS is a decision, not an omission. The only thing fetched is the ISS's
// orbital elements, which are public, and which carry their own check digits
// that the caller verifies. Encrypting that would cost a TLS stack and several
// seconds of handshake on every fetch to protect nothing. It does mean this
// must never be used for anything that matters if tampered with.
//
// HTTP/1.0 is deliberate as well: it rules out a chunked reply, so the body
// is simply everything after the blank line.

#pragma once

#include <cstddef>
#include <cstdint>

#include "lwip/err.h"
#include "lwip/ip_addr.h"
#include "pico/stdlib.h"

struct tcp_pcb;
struct pbuf;

namespace net {

class HttpGet {
public:
    static constexpr size_t kBufferSize = 2048;

    // status is the HTTP status code, or negative if the request never got
    // that far. body is only valid during the call and is NUL-terminated.
    using Done = void (*)(void *arg, int status, const char *body, size_t len);

    // False if a request is already running, or the names are too long.
    bool start(const char *host, const char *path, Done done, void *arg);

    // Abandons a request that has taken too long.
    void poll();

    bool busy() const { return state_ != State::kIdle; }

private:
    enum class State { kIdle, kResolving, kConnecting, kReceiving };

    void open();
    void finish(int error);
    bool close_pcb(bool abort);

    static void  on_dns(const char *name, const ip_addr_t *addr, void *arg);
    static err_t on_connected(void *arg, struct tcp_pcb *pcb, err_t err);
    static err_t on_data(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err);
    static void  on_error(void *arg, err_t err);

    State           state_ = State::kIdle;
    Done            done_ = nullptr;
    void           *arg_ = nullptr;
    struct tcp_pcb *pcb_ = nullptr;
    ip_addr_t       server_{};
    absolute_time_t deadline_{};

    char   host_[48] = {};
    char   path_[96] = {};
    char   buffer_[kBufferSize] = {};
    size_t length_ = 0;
};

}  // namespace net
