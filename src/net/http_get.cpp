#include "net/http_get.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "lwip/dns.h"
#include "lwip/pbuf.h"
#include "lwip/tcp.h"

namespace net {
namespace {

constexpr uint16_t kHttpPort = 80;
constexpr uint32_t kTimeoutMs = 15000;

// Errors reported through the callback in place of an HTTP status.
constexpr int kErrDns = -1;
constexpr int kErrConnect = -2;
constexpr int kErrTimeout = -3;
constexpr int kErrMalformed = -4;

}  // namespace

bool HttpGet::start(const char *host, const char *path, Done done, void *arg) {
    if (state_ != State::kIdle) return false;
    if (strlen(host) >= sizeof(host_) || strlen(path) >= sizeof(path_)) return false;

    strcpy(host_, host);
    strcpy(path_, path);
    done_ = done;
    arg_ = arg;
    length_ = 0;
    deadline_ = make_timeout_time_ms(kTimeoutMs);
    state_ = State::kResolving;

    const err_t err = dns_gethostbyname(host_, &server_, &HttpGet::on_dns, this);
    if (err == ERR_OK) {
        open();
    } else if (err != ERR_INPROGRESS) {
        finish(kErrDns);
    }
    return true;
}

void HttpGet::on_dns(const char *, const ip_addr_t *addr, void *arg) {
    HttpGet *self = static_cast<HttpGet *>(arg);
    if (self->state_ != State::kResolving) return;
    if (addr == nullptr) {
        self->finish(kErrDns);
        return;
    }
    self->server_ = *addr;
    self->open();
}

void HttpGet::open() {
    pcb_ = tcp_new_ip_type(IPADDR_TYPE_ANY);
    if (pcb_ == nullptr) {
        finish(kErrConnect);
        return;
    }
    tcp_arg(pcb_, this);
    tcp_recv(pcb_, &HttpGet::on_data);
    tcp_err(pcb_, &HttpGet::on_error);

    state_ = State::kConnecting;
    if (tcp_connect(pcb_, &server_, kHttpPort, &HttpGet::on_connected) != ERR_OK) {
        close_pcb(true);
        finish(kErrConnect);
    }
}

err_t HttpGet::on_connected(void *arg, struct tcp_pcb *pcb, err_t err) {
    HttpGet *self = static_cast<HttpGet *>(arg);
    if (err != ERR_OK || self->state_ != State::kConnecting) return ERR_OK;

    // A generic client name on purpose: nothing about the box or its owner
    // belongs in a request to somebody else's server.
    char      request[256];
    const int n = snprintf(request, sizeof(request),
                           "GET %s HTTP/1.0\r\n"
                           "Host: %s\r\n"
                           "User-Agent: iss-box/1.0\r\n"
                           "Accept: text/plain\r\n"
                           "Connection: close\r\n\r\n",
                           self->path_, self->host_);
    if (n <= 0 || n >= static_cast<int>(sizeof(request)) ||
        tcp_write(pcb, request, static_cast<u16_t>(n), TCP_WRITE_FLAG_COPY) != ERR_OK) {
        self->close_pcb(true);
        self->finish(kErrConnect);
        return ERR_ABRT;  // tells lwIP the connection is already gone
    }
    tcp_output(pcb);
    self->state_ = State::kReceiving;
    return ERR_OK;
}

err_t HttpGet::on_data(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t) {
    HttpGet *self = static_cast<HttpGet *>(arg);

    if (p == nullptr) {
        // The server has sent everything and closed its side.
        const bool aborted = self->close_pcb(false);
        self->finish(0);
        return aborted ? ERR_ABRT : ERR_OK;
    }

    // Keep what fits. A reply longer than the buffer is not one this client
    // was written for, and the caller's parser will reject the stump.
    const size_t room = kBufferSize - 1 - self->length_;
    const size_t take = p->tot_len < room ? p->tot_len : room;
    if (take > 0) {
        pbuf_copy_partial(p, self->buffer_ + self->length_, static_cast<u16_t>(take), 0);
        self->length_ += take;
    }
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}

void HttpGet::on_error(void *arg, err_t) {
    // lwIP has already freed the connection by the time it calls this, so the
    // pointer must be dropped, not closed.
    HttpGet *self = static_cast<HttpGet *>(arg);
    self->pcb_ = nullptr;
    if (self->state_ != State::kIdle) self->finish(kErrConnect);
}

// Returns true if the connection had to be aborted rather than closed, which
// a caller inside an lwIP callback must report back as ERR_ABRT.
bool HttpGet::close_pcb(bool abort) {
    if (pcb_ == nullptr) return false;
    tcp_arg(pcb_, nullptr);
    tcp_recv(pcb_, nullptr);
    tcp_err(pcb_, nullptr);
    const bool aborted = abort || tcp_close(pcb_) != ERR_OK;
    if (aborted) tcp_abort(pcb_);
    pcb_ = nullptr;
    return aborted;
}

void HttpGet::finish(int error) {
    state_ = State::kIdle;
    buffer_[length_] = '\0';

    int         status = error;
    const char *body = buffer_;
    size_t      body_len = 0;

    if (error == 0) {
        // "HTTP/1.x 200 OK", then headers, a blank line, and the body.
        status = kErrMalformed;
        if (length_ > 12 && strncmp(buffer_, "HTTP/", 5) == 0) {
            const char *space = strchr(buffer_, ' ');
            const char *blank = strstr(buffer_, "\r\n\r\n");
            if (space != nullptr && blank != nullptr) {
                status = atoi(space + 1);
                body = blank + 4;
                body_len = length_ - static_cast<size_t>(body - buffer_);
            }
        }
    }

    if (done_ != nullptr) done_(arg_, status, body, body_len);
}

void HttpGet::poll() {
    if (state_ == State::kIdle) return;
    if (time_reached(deadline_)) {
        close_pcb(true);
        finish(kErrTimeout);
    }
}

}  // namespace net
