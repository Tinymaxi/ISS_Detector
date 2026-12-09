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

// Daily: the first sync a minute after switching on, then every night at
// four, when nobody is using the box; a failed one again after an hour.
// Each gets four minutes to join and fetch.
constexpr uint32_t kFirstSyncMs = 60 * 1000;
constexpr int      kSyncHour = 4;                          // local time
constexpr uint32_t kSyncEveryMs = 24u * 60 * 60 * 1000;   // with the clock not set
constexpr uint32_t kSyncRetryMs = 60 * 60 * 1000;
constexpr uint32_t kSyncWindowMs = 4 * 60 * 1000;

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

NetTasks::Radio NetTasks::radio() const {
    const uint8_t f = settings_.get().flags;
    if ((f & kFlagWifiOff) != 0) return Radio::kOff;
    return (f & kFlagWifiDaily) != 0 ? Radio::kDaily : Radio::kOn;
}

void NetTasks::set_radio(Radio r) {
    Settings &s = settings_.get();
    uint8_t   f = static_cast<uint8_t>(s.flags & ~(kFlagWifiOff | kFlagWifiDaily));
    if (r == Radio::kOff) f |= kFlagWifiOff;
    if (r == Radio::kDaily) f |= kFlagWifiDaily;
    s.flags = f;
    window_ = false;
    held_ = false;
    failures_ = 0;
    failure_ = "";

    if (r == Radio::kOn) {
        wifi_.set_radio(true);
        if (s.wifi_ssid[0] != '\0') {
            printf("wifi: switched on, joining \"%s\"\n", s.wifi_ssid);
            wifi_.connect(s.wifi_ssid, s.wifi_password);
        }
    } else if (r == Radio::kDaily) {
        // A sync straight away, so it is clear at once whether it works; the
        // radio goes to sleep when that is done.
        printf("wifi: daily\n");
        sync_now();
    } else {
        wifi_.set_radio(false);
        printf("wifi: switched off\n");
    }
}

void NetTasks::sync_now() {
    next_sync_ = get_absolute_time();
    next_sync_set_ = true;
    sync_asked_ = true;
}

uint32_t NetTasks::next_sync_in_s() const {
    if (!next_sync_set_) return 0;
    const int64_t us = absolute_time_diff_us(get_absolute_time(), next_sync_);
    return us > 0 ? static_cast<uint32_t>(us / 1000000) : 0;
}

void NetTasks::begin(bool wifi_hung) {
    const Settings &s = settings_.get();
    if (radio() == Radio::kOff) {
        wifi_.set_radio(false);
        printf("wifi: switched off in the settings\n");
        return;
    }
    if (radio() == Radio::kDaily) {
        wifi_.set_radio(false);
        next_sync_ = make_timeout_time_ms(wifi_hung ? kSyncRetryMs : kFirstSyncMs);
        next_sync_set_ = true;
        printf("wifi: daily, first sync in %s\n", wifi_hung ? "an hour (it hung last time)" : "a minute");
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
    if (daily() && !window_ && !held_) {
        if (settings_.get().wifi_ssid[0] == '\0') return "nicht eingerichtet";
        return failures_ > 0 ? "Sync fehlt" : "schläft";
    }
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
    self->time_in_window_ = true;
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

bool NetTasks::elements_due() const {
    const Settings &s = settings_.get();
    const uint32_t  now = time_.now();
    const bool      never = s.tle_fetched == 0;
    const bool      old = now > s.tle_fetched && now - s.tle_fetched > kElementsMaxAgeS;
    // A fetch time in the future means the clock was wrong when it was
    // written; do not let that block fetching for ever.
    const bool      nonsense = s.tle_fetched > now + 86400;
    return never || old || nonsense || refresh_elements_;
}

void NetTasks::open_window() {
    const Settings &s = settings_.get();
    if (s.wifi_ssid[0] == '\0' || !wifi_.radio_ok()) {
        close_window(false);
        failure_ = s.wifi_ssid[0] == '\0' ? "nicht eingerichtet" : "Funk defekt";
        return;
    }
    window_ = true;
    window_ends_ = make_timeout_time_ms(kSyncWindowMs);
    time_in_window_ = false;
    sync_asked_ = false;
    wifi_.set_radio(true);
    // Already on that network (Einstellungen has just joined it, or the
    // WiFi was on all along): no need to join again, only to ask the time.
    if (wifi_.up() && strcmp(wifi_.ssid(), s.wifi_ssid) == 0) {
        printf("wifi: daily sync, on \"%s\" already\n", s.wifi_ssid);
    } else {
        printf("wifi: daily sync, joining \"%s\"\n", s.wifi_ssid);
        wifi_.connect(s.wifi_ssid, s.wifi_password);
    }
    next_ntp_ = get_absolute_time();
    ntp_backoff_ms_ = 0;
}

// Until four in the morning: tonight's, or tomorrow night's if that has
// gone or is only minutes away.
uint32_t NetTasks::ms_until_night_sync() const {
    if (!time_.valid()) return kSyncEveryMs;
    const LocalTime t = time_.local_now();
    int32_t s = kSyncHour * 3600 - (t.hour * 3600 + t.minute * 60 + t.second);
    if (s < 5 * 60) s += 24 * 3600;
    return static_cast<uint32_t>(s) * 1000u;
}

void NetTasks::close_window(bool ok) {
    if (ok) {
        last_sync_ok_ = time_.now();
        failures_ = 0;
        failure_ = "";
        next_sync_ = make_timeout_time_ms(ms_until_night_sync());
        printf("wifi: daily sync done, radio off until %d:00\n", kSyncHour);
    } else {
        failures_++;
        // Why, in the words the settings use, as it stood at the end.
        if (window_) {
            failure_ = !wifi_.up() ? wifi_status() : !time_in_window_ ? "Zeitserver weg" : "ISS-Daten fehlen";
        }
        next_sync_ = make_timeout_time_ms(kSyncRetryMs);
        printf("wifi: daily sync failed (%s), trying again in an hour\n", failure_);
    }
    next_sync_set_ = true;
    window_ = false;
    if (!hold_) wifi_.set_radio(false);
}

void NetTasks::poll_daily() {
    // Einstellungen looking for a network: awake, whatever the schedule, and
    // joined to nothing. Joining the saved network here only for the search
    // to set the join aside again had the chip stop answering for seconds.
    if (hold_ && !held_ && !window_) {
        held_ = true;
        wifi_.set_radio(true);
    } else if (!hold_ && held_) {
        held_ = false;
        if (!window_) wifi_.set_radio(false);
    }

    if (!window_) {
        if (next_sync_set_ && time_reached(next_sync_) && (sync_asked_ || !in_use_)) open_window();
        return;
    }
    // Done once the time has come and the elements are fresh.
    if (time_in_window_ && time_.valid() && !elements_due() && !http_.busy()) {
        close_window(true);
    } else if (time_reached(window_ends_)) {
        close_window(false);
    }
}

void NetTasks::poll() {
    ntp_.poll();
    http_.poll();
    if (daily()) poll_daily();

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

    if (elements_due()) start_elements_fetch();
}

}  // namespace app
