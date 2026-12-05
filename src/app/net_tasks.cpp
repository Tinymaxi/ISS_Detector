#include "app/net_tasks.hpp"

#include <cstdio>
#include <cstring>

namespace app {
namespace {

constexpr uint32_t kNtpIntervalMs = 6 * 60 * 60 * 1000;
constexpr uint32_t kNtpFirstRetryMs = 20 * 1000;
constexpr uint32_t kNtpMaxRetryMs = 15 * 60 * 1000;

constexpr uint32_t kElementsMaxAgeS = 12 * 60 * 60;
constexpr uint32_t kElementsFirstRetryMs = 2 * 60 * 1000;
constexpr uint32_t kElementsMaxRetryMs = 30 * 60 * 1000;

struct Source {
    const char *host;
    const char *path;
};

// Two publishers of the same two lines, tried in turn. CelesTrak is the
// reference; ARISS, the amateur-radio group that runs the station's ham
// radio, keeps a copy of its own.
constexpr Source kSources[] = {
    {"celestrak.org", "/NORAD/elements/gp.php?CATNR=25544&FORMAT=TLE"},
    {"live.ariss.org", "/iss.txt"},
};
constexpr int kSourceCount = sizeof(kSources) / sizeof(kSources[0]);

// Finds the station's two element lines in a reply. They are located by how
// they begin, not by position, so a name line in front, blank lines, either
// kind of line ending or even some surrounding HTML make no difference.
bool find_elements(const char *body, char line1[70], char line2[70]) {
    const char *p = body;
    while ((p = strstr(p, "1 25544")) != nullptr) {
        const bool at_line_start = p == body || p[-1] == '\n' || p[-1] == '\r';
        if (at_line_start && strlen(p) >= 69) {
            const char *q = strstr(p + 69, "2 25544");
            // The second line follows the first directly: allow only the
            // line ending between them.
            if (q != nullptr && q - (p + 69) <= 2 && strlen(q) >= 69) {
                memcpy(line1, p, 69);
                line1[69] = '\0';
                memcpy(line2, q, 69);
                line2[69] = '\0';
                return true;
            }
        }
        p += 7;
    }
    return false;
}

}  // namespace

bool NetTasks::enabled() const { return (settings_.get().flags & kFlagWifiOff) == 0; }

void NetTasks::set_enabled(bool on) {
    Settings &s = settings_.get();
    s.flags = static_cast<uint8_t>(on ? s.flags & ~kFlagWifiOff : s.flags | kFlagWifiOff);
    wifi_.set_radio(on);
    if (on && s.wifi_ssid[0] != '\0') {
        printf("wifi: switched on, joining \"%s\"\n", s.wifi_ssid);
        wifi_.connect(s.wifi_ssid, s.wifi_password);
    } else if (!on) {
        printf("wifi: switched off\n");
    }
}

void NetTasks::begin() {
    const Settings &s = settings_.get();
    if (!enabled()) {
        wifi_.set_radio(false);
        printf("wifi: switched off in the settings\n");
        return;
    }
    if (wifi_.radio_ok() && s.wifi_ssid[0] != '\0') {
        printf("wifi: joining \"%s\"\n", s.wifi_ssid);
        wifi_.connect(s.wifi_ssid, s.wifi_password);
    }
}

void NetTasks::refresh() {
    next_ntp_ = get_absolute_time();
    ntp_backoff_ms_ = 0;
    refresh_elements_ = true;
    next_elements_try_ = get_absolute_time();
    elements_backoff_ms_ = 0;
}

void NetTasks::sync_time_now() {
    next_ntp_ = get_absolute_time();
    ntp_backoff_ms_ = 0;
}

bool NetTasks::take_connected() {
    const bool e = event_connected_;
    event_connected_ = false;
    return e;
}

bool NetTasks::take_time_synced() {
    const bool e = event_time_;
    event_time_ = false;
    return e;
}

bool NetTasks::take_elements_updated() {
    const bool e = event_elements_;
    event_elements_ = false;
    return e;
}

const char *NetTasks::wifi_status() const {
    if (!enabled()) return "ausgeschaltet";
    switch (wifi_.state()) {
        case net::Wifi::State::kOff:        return "Funk defekt";
        case net::Wifi::State::kIdle:       return "nicht eingerichtet";
        case net::Wifi::State::kConnecting: return "verbinde...";
        case net::Wifi::State::kUp:         return "verbunden";
        case net::Wifi::State::kWaiting:
            switch (wifi_.last_failure()) {
                case net::Wifi::Failure::kBadPassword: return "Passwort falsch?";
                case net::Wifi::Failure::kNotFound:    return "Netz nicht da";
                default:                               return "kein Empfang";
            }
    }
    return "";
}

void NetTasks::start_ntp() {
    if (ntp_.start(&NetTasks::on_ntp, this)) {
        // Pencil in a retry now; a success overwrites it with the long wait.
        ntp_backoff_ms_ = ntp_backoff_ms_ == 0 ? kNtpFirstRetryMs : ntp_backoff_ms_ * 2;
        if (ntp_backoff_ms_ > kNtpMaxRetryMs) ntp_backoff_ms_ = kNtpMaxRetryMs;
        next_ntp_ = make_timeout_time_ms(ntp_backoff_ms_);
    }
}

void NetTasks::on_ntp(void *arg, bool ok, uint32_t unix_s, uint32_t frac_ms) {
    NetTasks *self = static_cast<NetTasks *>(arg);
    if (!ok) {
        printf("ntp: no answer\n");
        return;
    }
    const bool     had_time = self->time_.valid();
    const int32_t  delta = had_time ? static_cast<int32_t>(unix_s - self->time_.now()) : 0;
    self->time_.set_from_ntp(unix_s, frac_ms);
    self->ntp_done_once_ = true;
    self->ntp_backoff_ms_ = 0;
    self->next_ntp_ = make_timeout_time_ms(kNtpIntervalMs);
    self->event_time_ = true;
    if (had_time) {
        printf("ntp: synced, clock was off by %ld s\n", static_cast<long>(delta));
    } else {
        printf("ntp: synced, clock set for the first time\n");
    }
}

void NetTasks::start_elements_fetch() {
    const Source &src = kSources[source_];
    if (http_.start(src.host, src.path, &NetTasks::on_elements, this)) {
        printf("iss: fetching elements from %s\n", src.host);
        elements_backoff_ms_ =
            elements_backoff_ms_ == 0 ? kElementsFirstRetryMs : elements_backoff_ms_ * 2;
        if (elements_backoff_ms_ > kElementsMaxRetryMs) elements_backoff_ms_ = kElementsMaxRetryMs;
        next_elements_try_ = make_timeout_time_ms(elements_backoff_ms_);
    }
}

void NetTasks::on_elements(void *arg, int status, const char *body, size_t) {
    NetTasks     *self = static_cast<NetTasks *>(arg);
    const Source &src = kSources[self->source_];

    char line1[70], line2[70];
    if (status == 200 && find_elements(body, line1, line2) &&
        self->iss_.offer_elements(line1, line2, self->time_.now())) {
        printf("iss: elements from %s accepted, epoch %.2f days old\n", src.host,
               static_cast<double>(self->iss_.elements_age_days()));
        self->refresh_elements_ = false;
        self->elements_backoff_ms_ = 0;
        self->event_elements_ = true;
        return;
    }

    // Leave the retry that start_elements_fetch pencilled in, and ask the
    // other publisher next time.
    printf("iss: fetch from %s failed (status %d)\n", src.host, status);
    self->source_ = (self->source_ + 1) % kSourceCount;
}

void NetTasks::poll() {
    ntp_.poll();
    http_.poll();

    const bool up = wifi_.up();
    if (up && !was_up_) {
        char ip[20];
        wifi_.ip_string(ip, sizeof(ip));
        printf("wifi: connected to \"%s\", address %s, %d dBm\n", wifi_.ssid(), ip, wifi_.rssi());
        event_connected_ = true;
        // Ask for the time straight away; the schedule takes over from there.
        next_ntp_ = get_absolute_time();
        ntp_backoff_ms_ = 0;
    } else if (!up && was_up_) {
        printf("wifi: link lost\n");
    }
    was_up_ = up;
    if (!up) return;

    if (!ntp_.busy() && time_reached(next_ntp_)) start_ntp();

    // The elements wait for the clock: without the time there is no telling
    // how old the ones in hand are, and nothing useful to do with new ones.
    if (!time_.valid() || http_.busy() || !time_reached(next_elements_try_)) return;

    const Settings &s = settings_.get();
    const uint32_t  now = time_.now();
    const bool      never = s.tle_fetched == 0;
    const bool      old = now > s.tle_fetched && now - s.tle_fetched > kElementsMaxAgeS;
    // A fetch time in the future means the clock was wrong when it was
    // written; do not let that block fetching for ever.
    const bool      nonsense = s.tle_fetched > now + 86400;
    if (never || old || nonsense || refresh_elements_) start_elements_fetch();
}

}  // namespace app
