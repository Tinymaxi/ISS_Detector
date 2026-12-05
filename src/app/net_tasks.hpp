// What the box uses the network for, and when.
//
// Exactly two things, both small and both rare:
//
//   The time, from an NTP server — on connecting, then every six hours. The
//   DS3231 keeps time perfectly well in between; this is to keep *it* honest.
//
//   The station's orbital elements — two lines of text, at most twice a day.
//   The orbit changes slowly, and the people who publish the elements ask not
//   to be polled more often than every couple of hours. The time of the last
//   fetch is kept in flash, so even a box that is switched off and on all day
//   does not ask again until twelve hours have passed.
//
// If WiFi is down, nothing here happens and nothing breaks: the clock runs on
// the DS3231 and the passes on the elements already in hand.

#pragma once

#include <cstdint>

#include "app/iss_tracker.hpp"
#include "app/settings.hpp"
#include "app/timekeeper.hpp"
#include "net/http_get.hpp"
#include "net/ntp.hpp"
#include "net/wifi.hpp"
#include "pico/stdlib.h"

namespace app {

class NetTasks {
public:
    NetTasks(net::Wifi &wifi, Timekeeper &time, IssTracker &iss, SettingsStore &settings)
        : wifi_(wifi), time_(time), iss_(iss), settings_(settings) {}

    // Joins the saved network, if there is one and the WiFi is switched on.
    void begin();

    // The WiFi switch in Einstellungen, saved with the settings. Off, the
    // radio sends nothing and the box lives on its DS3231 and the orbital
    // elements it already has, which stay good for a couple of weeks.
    void set_enabled(bool on);
    bool enabled() const;

    // Call every time round the main loop.
    void poll();

    // Fetch the time and the elements again as soon as possible, whatever the
    // schedule says. For the "Info" screen and the serial console.
    void refresh();

    // Only the time, as soon as possible: "Uhr stellen > aus dem Internet".
    // The elements keep to their schedule, which their publishers ask for.
    void sync_time_now();

    // Each true once after the thing happened, for the app to announce.
    bool take_connected();
    bool take_time_synced();
    bool take_elements_updated();

    // Short German status for the settings screen: what the link is doing.
    const char *wifi_status() const;

private:
    void start_ntp();
    void start_elements_fetch();

    static void on_ntp(void *arg, bool ok, uint32_t unix_s, uint32_t frac_ms);
    static void on_elements(void *arg, int status, const char *body, size_t len);

    net::Wifi     &wifi_;
    Timekeeper    &time_;
    IssTracker    &iss_;
    SettingsStore &settings_;

    net::Ntp     ntp_;
    net::HttpGet http_;

    bool was_up_ = false;
    bool event_connected_ = false;
    bool event_time_ = false;
    bool event_elements_ = false;

    bool            ntp_done_once_ = false;
    absolute_time_t next_ntp_{};
    uint32_t        ntp_backoff_ms_ = 0;

    bool            refresh_elements_ = false;
    absolute_time_t next_elements_try_{};
    uint32_t        elements_backoff_ms_ = 0;
    int             source_ = 0;
};

}  // namespace app
