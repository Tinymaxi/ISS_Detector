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
//
// The WiFi can be on all the time, off, or *daily*: then the radio sleeps,
// and every night at four (and once a minute after switching on) it wakes,
// joins the network, fetches the time and the elements, and goes back to sleep as soon as it has them (or after a few
// minutes of trying). A failed day is tried again every hour, and the box
// says so on the clock. Waking the radio holds the box up for most of a
// second, so the day's sync waits until nobody is using the box, and
// Einstellungen wakes it only to find or join a network; fetching the time
// by hand runs the day's sync there and then.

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
    // `wifi_hung`: the watchdog has just restarted the box because the WiFi
    // hung; the daily sync then waits an hour rather than a minute, so that
    // a chip in a bad way cannot restart the box over and over.
    void begin(bool wifi_hung = false);

    // The WiFi switch in Einstellungen, saved with the settings. Off, the
    // radio sends nothing and the box lives on its DS3231 and the orbital
    // elements it already has, which stay good for a couple of weeks.
    enum class Radio : uint8_t { kOn, kDaily, kOff };
    void  set_radio(Radio r);
    Radio radio() const;
    bool  enabled() const { return radio() != Radio::kOff; }  // on, or daily
    bool  daily() const { return radio() == Radio::kDaily; }
    void  set_enabled(bool on) { set_radio(on ? Radio::kOn : Radio::kOff); }

    // Daily: keep the radio awake while this is true (the app holds it while
    // Einstellungen finds or joins a network).
    void hold_awake(bool hold) { hold_ = hold; }

    // Daily: somebody is using the box, so the scheduled sync waits.
    void set_in_use(bool in_use) { in_use_ = in_use; }

    // Daily: sync as soon as possible, whatever the schedule says, and
    // whether or not the box is in use.
    void sync_now();

    // Daily: how the last sync went. 0 for never, in unix seconds.
    uint32_t    last_sync_ok() const { return last_sync_ok_; }
    bool        sync_failing() const { return failures_ > 0; }
    const char *sync_failure() const { return failure_; }  // why, short German
    bool        syncing() const { return window_; }
    // Seconds until the next try, for the console.
    uint32_t next_sync_in_s() const;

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
    bool elements_due() const;
    void poll_daily();
    void open_window();
    void close_window(bool ok);
    uint32_t ms_until_night_sync() const;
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

    // Daily.
    bool            hold_ = false;
    bool            held_ = false;          // the radio is up because of hold_
    bool            in_use_ = false;
    bool            sync_asked_ = false;    // sync_now(): no waiting for quiet
    bool            window_ = false;        // a sync is under way
    absolute_time_t window_ends_{};
    bool            time_in_window_ = false;
    absolute_time_t next_sync_{};
    bool            next_sync_set_ = false;
    uint32_t        last_sync_ok_ = 0;
    int             failures_ = 0;
    const char     *failure_ = "";
};

}  // namespace app
