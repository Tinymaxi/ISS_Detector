#include <cmath>
#include <cstdio>
#include <cstring>

#include "app/modes/modes.hpp"

namespace app {
namespace {

enum Item {
    kItemWifi,
    kItemRadio,
    kItemPlace,
    kItemZone,
    kItemIssAlert,
    kItemVolume,
    kItemNight,
    kItemLamp,
    kItemRingLight,
    kItemGas,
    kItemRing,
    kItemClock,
    kItemBirthday,
    kItemDemo,
    kItemInfo,
    kItemBack,
    kItemCount,
};

constexpr const char *kItemNames[kItemCount] = {
    "WLAN",        "WLAN-Funk", "Standort", "Zeitzone", "ISS-Alarm", "Ton", "Nachtuhr", "Knopflicht",
    "Uhr-Ring",    "Gasalarm",
    "Ring ausrichten", "Uhr stellen", "Geburtstag", "ISS-Demo", "Info", "Zurück",
};

// Somewhere to start from. Town-centre precision is all a pass prediction
// needs — ten kilometres either way moves it by about a second — so picking
// the nearest of these is as good as typing coordinates, and a lot quicker.
struct Place {
    const char *name;
    float       lat, lon;
    int16_t     alt_m;
};

constexpr Place kPlaces[] = {
    {"Bern", 46.948f, 7.447f, 540},        {"Zürich", 47.377f, 8.540f, 410},
    {"Basel", 47.560f, 7.588f, 260},       {"Genf", 46.204f, 6.143f, 375},
    {"Lausanne", 46.520f, 6.633f, 495},    {"Luzern", 47.050f, 8.306f, 435},
    {"St. Gallen", 47.424f, 9.377f, 675},  {"Winterthur", 47.500f, 8.724f, 440},
    {"Lugano", 46.004f, 8.951f, 275},      {"Chur", 46.850f, 9.532f, 595},
    {"Thun", 46.758f, 7.628f, 560},        {"Biel", 47.137f, 7.247f, 435},
    {"Fribourg", 46.806f, 7.162f, 610},    {"Schaffhausen", 47.697f, 8.635f, 400},
    {"Sion", 46.233f, 7.360f, 500},        {"Berlin", 52.520f, 13.405f, 35},
    {"Hamburg", 53.551f, 9.994f, 10},      {"München", 48.137f, 11.575f, 520},
    {"Köln", 50.938f, 6.960f, 55},         {"Frankfurt", 50.110f, 8.682f, 110},
    {"Stuttgart", 48.776f, 9.183f, 245},   {"Wien", 48.208f, 16.373f, 170},
    {"Salzburg", 47.800f, 13.045f, 425},   {"Innsbruck", 47.269f, 11.404f, 575},
    {"Graz", 47.071f, 15.439f, 355},
};
constexpr int kPlaceCount = sizeof(kPlaces) / sizeof(kPlaces[0]);
// The list is: type it in yourself, then the towns, then "back".
constexpr int kPlaceListCount = kPlaceCount + 2;

constexpr int kInfoPages = 6;

// Give up on a network after this long, or once each security mode has had
// its turn — whichever comes first.
constexpr uint32_t kConnectTimeoutMs = 50000;
constexpr uint32_t kConnectFailures = 3;
constexpr uint32_t kScanTimeoutMs = 15000;
constexpr uint32_t kWakeTimeoutMs = 5000;  // the radio waking, with the WiFi once a day
constexpr uint32_t kDoneShowMs = 3000;

// WPA2 will not accept a shorter password, so there is no point trying one.
constexpr int kMinPasswordLength = 8;

const char *lamp_word(uint8_t v) {
    switch (static_cast<ButtonLamp>(v)) {
        case ButtonLamp::kSteady:   return "leuchtet ruhig";
        case ButtonLamp::kOff:      return "aus";
        case ButtonLamp::kWhenUsed: return "bei Benutzung";
        default:                    return "atmet";
    }
}

const char *volume_word(uint8_t v) {
    switch (v) {
        case 0:  return "aus";
        case 1:  return "leise";
        case 2:  return "mittel";
        default: return "laut";
    }
}

const char *alert_word(uint8_t a) {
    switch (static_cast<IssAlert>(a)) {
        case IssAlert::kOff:    return "aus";
        case IssAlert::kChosen: return "nur gewählte";
        default:                return "Tag 7-21 Uhr";
    }
}

int days_in_month(int year, int month) {
    static const int k[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool       leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return month == 2 && leap ? 29 : k[(month - 1) % 12];
}

void format_zone(char *out, size_t len, int minutes) {
    const int a = minutes < 0 ? -minutes : minutes;
    if (a % 60 == 0) {
        snprintf(out, len, "UTC%c%d", minutes < 0 ? '-' : '+', a / 60);
    } else {
        snprintf(out, len, "UTC%c%d:%02d", minutes < 0 ? '-' : '+', a / 60, a % 60);
    }
}

}  // namespace

void SetupMode::enter() {
    state_ = State::kTop;
    wizard_ = false;
}

bool SetupMode::wants_radio() const {
    return state_ >= State::kWifiScan && state_ <= State::kWifiFailed;
}

void SetupMode::cancel() {
    // Walking away mid-way through joining a network must not leave the box
    // trying a half-typed password for ever.
    const bool in_wifi = state_ >= State::kWifiScan && state_ <= State::kWifiFailed;
    if (in_wifi) leave_wifi(true);
    state_ = State::kTop;
    wizard_ = false;
}

void SetupMode::start_wizard() {
    wizard_ = true;
    start_wifi_scan();
}

void SetupMode::open_menu() {
    state_ = State::kMenu;
    state_since_ms_ = app_.now_ms();
}

int SetupMode::wifi_list_count() const {
    // The networks, then "search again", "forget" if there is one to forget,
    // and "back".
    return app_.wifi().scan_count() + (app_.settings.wifi_configured() ? 3 : 2);
}

void SetupMode::start_wifi_scan() {
    if (!app_.network.enabled()) {
        app_.sounds.play(Sound::kError);
        app_.toast("WLAN ist aus", "WLAN-Funk = an");
        wizard_ = false;
        open_menu();
        return;
    }
    // "Suche WLAN" straight away. With the WiFi on once a day the radio is
    // asleep: this state wakes it (wants_radio), and tick() starts the scan
    // once it is up.
    state_ = State::kWifiScan;
    state_since_ms_ = app_.now_ms();
    list_index_ = 0;
    scan_started_ = false;
    if (app_.wifi().radio_on()) begin_scan();
}

void SetupMode::begin_scan() {
    if (app_.wifi().start_scan()) {
        scan_started_ = true;
        state_since_ms_ = app_.now_ms();
        return;
    }
    app_.sounds.play(Sound::kError);
    app_.toast("WLAN-Funk", "nicht bereit");
    wizard_ = false;
    open_menu();
}

void SetupMode::leave_wifi(bool restore) {
    // If a new network was being tried and did not work out, go back to the
    // one that was saved, rather than leaving the radio on the failed one.
    // With the WiFi once a day the radio is about to sleep, so nothing to
    // go back to.
    if (restore && !app_.network.daily()) {
        const Settings &cfg = app_.settings.get();
        net::Wifi      &wifi = app_.wifi();
        if (!app_.settings.wifi_configured()) {
            wifi.disconnect();
        } else if (strcmp(wifi.ssid(), cfg.wifi_ssid) != 0 || !wifi.up()) {
            wifi.connect(cfg.wifi_ssid, cfg.wifi_password);
        }
    }
    wizard_ = false;
    open_menu();
}

void SetupMode::wifi_connect() {
    app_.wifi().connect(ssid_, password_);
    state_ = State::kWifiConnecting;
    state_since_ms_ = app_.now_ms();
}

void SetupMode::wifi_list_select() {
    net::Wifi &wifi = app_.wifi();
    const int  networks = wifi.scan_count();
    Settings  &cfg = app_.settings.get();

    if (list_index_ < networks) {
        const net::ScanEntry &e = wifi.scan(list_index_);
        strncpy(ssid_, e.ssid, sizeof(ssid_) - 1);
        ssid_[sizeof(ssid_) - 1] = '\0';
        ssid_secured_ = e.secured;
        app_.sounds.play(Sound::kSelect);

        if (!ssid_secured_) {
            password_[0] = '\0';
            wifi_connect();
            return;
        }
        // Coming back to the network already in use, offer its password to
        // correct rather than making somebody type the whole thing again.
        const bool same = strcmp(ssid_, cfg.wifi_ssid) == 0;
        entry_.begin(same ? cfg.wifi_password : "", 63);
        state_ = State::kWifiPassword;
        return;
    }

    int extra = list_index_ - networks;
    if (extra == 0) {
        app_.sounds.play(Sound::kSelect);
        start_wifi_scan();
        return;
    }
    if (app_.settings.wifi_configured() && extra == 1) {
        wifi.disconnect();
        cfg.wifi_ssid[0] = '\0';
        cfg.wifi_password[0] = '\0';
        app_.settings.save();
        app_.sounds.play(Sound::kSaved);
        app_.toast("WLAN gelöscht", "");
        wizard_ = false;
        open_menu();
        return;
    }
    app_.sounds.play(Sound::kBack);
    leave_wifi(true);
}

void SetupMode::save_location(float lat, float lon, int alt_m, const char *name) {
    Settings &cfg = app_.settings.get();
    cfg.latitude_deg = lat;
    cfg.longitude_deg = lon;
    cfg.altitude_m = static_cast<int16_t>(alt_m);
    cfg.location_set = true;
    app_.settings.save();
    app_.iss.location_changed();
    app_.sounds.play(Sound::kSaved);
    app_.toast("Standort:", name, 3000);
    wizard_ = false;
    open_menu();
}

void SetupMode::place_select() {
    const Settings &cfg = app_.settings.get();
    if (list_index_ == 0) {
        lat_centi_ = static_cast<int>(lroundf(cfg.latitude_deg * 100.0f));
        lon_centi_ = static_cast<int>(lroundf(cfg.longitude_deg * 100.0f));
        fine_ = false;
        state_ = State::kLatitude;
        app_.sounds.play(Sound::kSelect);
    } else if (list_index_ <= kPlaceCount) {
        const Place &p = kPlaces[list_index_ - 1];
        save_location(p.lat, p.lon, p.alt_m, p.name);
    } else {
        app_.sounds.play(Sound::kBack);
        wizard_ = false;
        open_menu();
    }
}

void SetupMode::activate(int item) {
    Settings &cfg = app_.settings.get();
    app_.sounds.play(Sound::kSelect);

    switch (item) {
        case kItemWifi:
            start_wifi_scan();
            break;

        case kItemRadio: {
            // On; daily, waking once a day to fetch the time and the orbit
            // data; off, when the radio sends nothing at all and the box
            // keeps going on its own clock and the orbit data it already has.
            using Radio = NetTasks::Radio;
            const Radio now = app_.network.radio();
            const Radio next = now == Radio::kOn ? Radio::kDaily : now == Radio::kDaily ? Radio::kOff : Radio::kOn;
            app_.network.set_radio(next);
            app_.settings.save();
            if (next == Radio::kOn) {
                app_.toast("WLAN an", "verbinde...");
            } else if (next == Radio::kDaily) {
                app_.toast("WLAN 1x am Tag", "holt Zeit + ISS");
            } else {
                app_.toast("WLAN aus", "Funk ist still");
            }
            break;
        }

        case kItemPlace:
            list_index_ = 0;
            state_ = State::kPlaceList;
            break;

        case kItemZone:
            zone_min_ = cfg.utc_offset_min;
            zone_rule_ = cfg.dst_rule;
            state_ = State::kZoneOffset;
            break;

        case kItemIssAlert:
            // Three choices, so pressing simply steps round them.
            cfg.iss_alert = static_cast<uint8_t>((cfg.iss_alert + 2) % 3);
            app_.settings.save();
            break;

        case kItemVolume:
            cfg.volume = static_cast<uint8_t>((cfg.volume + 3) % 4);
            app_.settings.save();
            app_.apply_settings();
            app_.sounds.play(Sound::kSaved);  // hear what was just chosen
            break;

        case kItemNight:
            // On or off, and when on, the hours: the box goes to the faint red
            // clock in them by itself; see app.hpp.
            night_on_ = static_cast<NightMode>(cfg.night_mode) == NightMode::kAuto;
            night_from_ = cfg.night_from_hour;
            night_to_ = cfg.night_to_hour;
            state_ = State::kNightOnOff;
            break;

        case kItemLamp:
            // Four choices, stepped round like the ISS alarm's; the lamp
            // shows each straight away.
            for (int i = 0; i < kButtonLampChoices; i++) {
                if (static_cast<uint8_t>(kButtonLampOrder[i]) == cfg.button_lamp) {
                    cfg.button_lamp = static_cast<uint8_t>(kButtonLampOrder[(i + 1) % kButtonLampChoices]);
                    break;
                }
            }
            app_.settings.save();
            break;

        case kItemRingLight:
            // Full, dimmed, faint; UHR's ring shows each on leaving the menu.
            cfg.flags = with_clock_ring_dim(cfg.flags, (clock_ring_dim(cfg.flags) + 1) % kClockRingDimChoices);
            app_.settings.save();
            break;

        case kItemGas:
            cfg.flags = static_cast<uint8_t>(cfg.flags ^ kFlagGasAlarmOff);
            app_.settings.save();
            break;

        case kItemRing:
            ring_offset_ = cfg.ring_offset;
            ring_reversed_ = cfg.ring_reversed;
            state_ = State::kRingTop;
            break;

        case kItemClock:
            // From the internet if it can be, otherwise by hand to start with.
            clock_by_hand_ = !app_.network.enabled() || !app_.wifi().up();
            state_ = State::kClockHow;
            break;

        case kItemBirthday:
            birthday_day_ = cfg.birthday_day;
            birthday_month_ = cfg.birthday_month == 0 ? 1 : cfg.birthday_month;
            state_ = State::kBirthdayDay;
            break;

        case kItemDemo:
            if (!app_.time.valid()) {
                app_.sounds.play(Sound::kError);
                app_.toast("Erst die Uhrzeit", "(WLAN oder Hand)");
                break;
            }
            app_.iss.start_demo(40);
            state_ = State::kTop;
            app_.go(ModeId::kIss);
            break;

        case kItemInfo:
            info_page_ = 0;
            state_ = State::kInfo;
            break;

        default:
            state_ = State::kTop;
            break;
    }
}

void SetupMode::start_clock_by_hand() {
    LocalTime t;
    if (app_.time.valid()) {
        t = app_.time.local_now();
    } else {
        t.year = 2026;
        t.month = 1;
        t.day = 1;
        t.hour = 12;
    }
    clock_[0] = t.day;
    clock_[1] = t.month;
    clock_[2] = t.year;
    clock_[3] = t.hour;
    clock_[4] = t.minute;
    clock_field_ = 0;
    state_ = State::kClockSet;
}

void SetupMode::handle(const Input &in) {
    Settings &cfg = app_.settings.get();
    const bool back = in.hold || in.button;

    switch (state_) {
        case State::kTop:
            if (in.click) {
                menu_index_ = 0;
                open_menu();
                app_.sounds.play(Sound::kSelect);
            }
            break;

        case State::kMenu:
            if (in.turn != 0) {
                menu_index_ = wrap_index(menu_index_, in.turn, kItemCount);
                app_.sounds.tick(in.turn);
            }
            if (in.click) {
                activate(menu_index_);
            } else if (back) {
                app_.sounds.play(Sound::kBack);
                state_ = State::kTop;
            }
            break;

        case State::kWifiScan:
            if (back) {
                app_.sounds.play(Sound::kBack);
                leave_wifi(true);
            }
            break;

        case State::kWifiList:
            if (in.turn != 0) {
                list_index_ = wrap_index(list_index_, in.turn, wifi_list_count());
                app_.sounds.tick(in.turn);
            }
            if (in.click) {
                wifi_list_select();
            } else if (back) {
                app_.sounds.play(Sound::kBack);
                leave_wifi(true);
            }
            break;

        case State::kWifiPassword: {
            // Here the big button belongs to the keyboard: it changes the
            // character set. Holding the knob is the way out.
            const TextEntry::Result r = entry_.handle(in, app_.sounds);
            if (r == TextEntry::Result::kCancelled) {
                state_ = State::kWifiList;
            } else if (r == TextEntry::Result::kDone) {
                if (static_cast<int>(strlen(entry_.text())) < kMinPasswordLength) {
                    app_.sounds.play(Sound::kError);
                    app_.toast("Passwort braucht", "mind. 8 Zeichen", 2200);
                } else {
                    strncpy(password_, entry_.text(), sizeof(password_) - 1);
                    password_[sizeof(password_) - 1] = '\0';
                    wifi_connect();
                }
            }
            break;
        }

        case State::kWifiConnecting:
            if (back) {
                app_.sounds.play(Sound::kBack);
                leave_wifi(true);
            }
            break;

        case State::kWifiDone:
            // Any press moves on; tick() does the same after a few seconds.
            if (in.click || back) state_since_ms_ = app_.now_ms() - kDoneShowMs;
            break;

        case State::kWifiFailed:
            if (in.click) {
                app_.sounds.play(Sound::kSelect);
                if (ssid_secured_) {
                    entry_.begin(password_, 63);
                    state_ = State::kWifiPassword;
                } else {
                    start_wifi_scan();
                }
            } else if (back) {
                app_.sounds.play(Sound::kBack);
                leave_wifi(true);
            }
            break;

        case State::kPlaceList:
            if (in.turn != 0) {
                list_index_ = wrap_index(list_index_, in.turn, kPlaceListCount);
                app_.sounds.tick(in.turn);
            }
            if (in.click) {
                place_select();
            } else if (back) {
                app_.sounds.play(Sound::kBack);
                wizard_ = false;
                open_menu();
            }
            break;

        case State::kLatitude:
        case State::kLongitude: {
            const bool lat = state_ == State::kLatitude;
            int       &value = lat ? lat_centi_ : lon_centi_;
            const int  limit = lat ? 9000 : 18000;
            if (in.turn != 0) {
                // Whole degrees first, then hundredths; spinning the knob
                // fast covers ground, turning it slowly lands on the number.
                value = clamp_add(value, app_.input.accelerated(in.turn) * (fine_ ? 1 : 100), -limit,
                                  limit);
                app_.sounds.tick(in.turn);
            }
            if (in.click) {
                app_.sounds.play(Sound::kSelect);
                if (!fine_) {
                    fine_ = true;
                } else if (lat) {
                    fine_ = false;
                    state_ = State::kLongitude;
                } else {
                    save_location(static_cast<float>(lat_centi_) / 100.0f,
                                  static_cast<float>(lon_centi_) / 100.0f, cfg.altitude_m,
                                  "gespeichert");
                }
            } else if (back) {
                app_.sounds.play(Sound::kBack);
                list_index_ = 0;
                state_ = State::kPlaceList;
            }
            break;
        }

        case State::kZoneOffset:
            if (in.turn != 0) {
                // Half-hour steps reach every zone people actually live in,
                // from UTC-12 to UTC+14.
                zone_min_ = clamp_add(zone_min_, in.turn * 30, -720, 840);
                app_.sounds.tick(in.turn);
            }
            if (in.click) {
                app_.sounds.play(Sound::kSelect);
                state_ = State::kZoneRule;
            } else if (back) {
                app_.sounds.play(Sound::kBack);
                open_menu();
            }
            break;

        case State::kZoneRule:
            if (in.turn != 0) {
                zone_rule_ = zone_rule_ ? 0 : 1;
                app_.sounds.tick(in.turn);
            }
            if (in.click) {
                cfg.utc_offset_min = static_cast<int16_t>(zone_min_);
                cfg.dst_rule = static_cast<uint8_t>(zone_rule_);
                app_.settings.save();
                app_.apply_settings();
                app_.sounds.play(Sound::kSaved);
                open_menu();
            } else if (back) {
                app_.sounds.play(Sound::kBack);
                open_menu();
            }
            break;

        case State::kNightOnOff:
            if (in.turn != 0) {
                night_on_ = !night_on_;
                app_.sounds.tick(in.turn);
            }
            if (in.click) {
                if (night_on_) {
                    app_.sounds.play(Sound::kSelect);
                    state_ = State::kNightFrom;
                } else {
                    save_night();
                }
            } else if (back) {
                app_.sounds.play(Sound::kBack);
                open_menu();
            }
            break;

        case State::kNightFrom:
        case State::kNightTo: {
            const bool from = state_ == State::kNightFrom;
            int       &hour = from ? night_from_ : night_to_;
            const int  other = from ? night_to_ : night_from_;
            if (in.turn != 0) {
                hour = wrap_index(hour, in.turn, 24);
                // Beginning and ending at the same hour would be no night,
                // so that one is stepped over.
                if (hour == other) hour = wrap_index(hour, in.turn > 0 ? 1 : -1, 24);
                app_.sounds.tick(in.turn);
            }
            if (in.click) {
                if (from) {
                    app_.sounds.play(Sound::kSelect);
                    state_ = State::kNightTo;
                } else {
                    save_night();
                }
            } else if (back) {
                app_.sounds.play(Sound::kBack);
                open_menu();
            }
            break;
        }

        case State::kRingTop:
            if (in.turn != 0) {
                ring_offset_ = wrap_index(ring_offset_, in.turn, Ring::kCount);
                app_.sounds.tick(in.turn);
            }
            if (in.click) {
                app_.sounds.play(Sound::kSelect);
                state_ = State::kRingDirection;
            } else if (back) {
                app_.sounds.play(Sound::kBack);
                open_menu();
            }
            break;

        case State::kRingDirection:
            if (in.turn != 0) {
                ring_reversed_ = !ring_reversed_;
                app_.sounds.tick(in.turn);
            }
            if (in.click) {
                cfg.ring_offset = static_cast<uint8_t>(ring_offset_);
                cfg.ring_reversed = ring_reversed_;
                app_.settings.save();
                app_.apply_settings();
                app_.sounds.play(Sound::kSaved);
                app_.toast("Ring", "ausgerichtet");
                open_menu();
            } else if (back) {
                app_.sounds.play(Sound::kBack);
                open_menu();
            }
            break;

        case State::kClockHow:
            if (in.turn != 0) {
                clock_by_hand_ = !clock_by_hand_;
                app_.sounds.tick(in.turn);
            }
            if (in.click) {
                if (clock_by_hand_) {
                    app_.sounds.play(Sound::kSelect);
                    start_clock_by_hand();
                } else if (!app_.network.enabled()) {
                    // The WiFi switched off is the usual reason, so say so.
                    app_.sounds.play(Sound::kError);
                    app_.toast("WLAN ist aus", "WLAN-Funk = an");
                } else if (!app_.fetch_time_now()) {
                    app_.sounds.play(Sound::kError);
                    app_.toast("Kein WLAN", app_.network.wifi_status());
                } else {
                    app_.sounds.play(Sound::kSelect);
                    app_.toast("Uhrzeit", "wird geholt...", 4000);
                    open_menu();
                }
            } else if (back) {
                app_.sounds.play(Sound::kBack);
                open_menu();
            }
            break;

        case State::kClockSet: {
            static const int kLow[5] = {1, 1, 2026, 0, 0};
            static const int kHigh[5] = {31, 12, 2099, 23, 59};
            if (in.turn != 0) {
                const int span = kHigh[clock_field_] - kLow[clock_field_] + 1;
                clock_[clock_field_] =
                    kLow[clock_field_] + wrap_index(clock_[clock_field_] - kLow[clock_field_], in.turn, span);
                app_.sounds.tick(in.turn);
            }
            if (in.click) {
                if (clock_field_ < 4) {
                    clock_field_++;
                    app_.sounds.play(Sound::kSelect);
                } else {
                    // The 31st of a short month becomes its last day.
                    const int last = days_in_month(clock_[2], clock_[1]);
                    if (clock_[0] > last) clock_[0] = last;
                    app_.time.set_manual(
                        app_.time.from_local(clock_[2], clock_[1], clock_[0], clock_[3], clock_[4], 0));
                    app_.sounds.play(Sound::kSaved);
                    char when[24];
                    snprintf(when, sizeof(when), "%02d:%02d Uhr", clock_[3], clock_[4]);
                    app_.toast("Uhr gestellt", when);
                    open_menu();
                }
            } else if (back) {
                app_.sounds.play(Sound::kBack);
                open_menu();
            }
            break;
        }

        case State::kBirthdayDay:
            if (in.turn != 0) {
                // Day 0, before the 1st, is "nobody's birthday".
                birthday_day_ = wrap_index(birthday_day_, in.turn, 32);
                app_.sounds.tick(in.turn);
            }
            if (in.click) {
                if (birthday_day_ == 0) {
                    save_birthday();
                } else {
                    app_.sounds.play(Sound::kSelect);
                    state_ = State::kBirthdayMonth;
                }
            } else if (back) {
                app_.sounds.play(Sound::kBack);
                open_menu();
            }
            break;

        case State::kBirthdayMonth:
            if (in.turn != 0) {
                birthday_month_ = 1 + wrap_index(birthday_month_ - 1, in.turn, 12);
                app_.sounds.tick(in.turn);
            }
            if (in.click) {
                save_birthday();
            } else if (back) {
                app_.sounds.play(Sound::kBack);
                open_menu();
            }
            break;

        case State::kInfo:
            if (in.turn != 0) {
                info_page_ = wrap_index(info_page_, in.turn, kInfoPages);
                app_.sounds.tick(in.turn);
            }
            if (in.click && info_page_ == 3) {
                // On the ISS-data page a press asks for fresh data now.
                app_.network.refresh();
                app_.sounds.play(Sound::kSelect);
                app_.toast("ISS-Daten", app_.wifi().up() ? "werden geholt" : "kein WLAN");
            } else if (in.click || back) {
                app_.sounds.play(Sound::kBack);
                open_menu();
            }
            break;
    }
}

void SetupMode::tick(uint32_t now_ms) {
    const uint32_t elapsed = now_ms - state_since_ms_;
    net::Wifi     &wifi = app_.wifi();

    switch (state_) {
        case State::kWifiScan:
            if (!scan_started_) {
                if (wifi.radio_on() || elapsed > kWakeTimeoutMs) begin_scan();
                break;
            }
            if (!wifi.scanning() || elapsed > kScanTimeoutMs) {
                list_index_ = 0;
                state_ = State::kWifiList;
            }
            break;

        case State::kWifiConnecting:
            if (wifi.up()) {
                // It worked, so now — and only now — it is worth remembering.
                Settings &cfg = app_.settings.get();
                strncpy(cfg.wifi_ssid, ssid_, sizeof(cfg.wifi_ssid) - 1);
                cfg.wifi_ssid[sizeof(cfg.wifi_ssid) - 1] = '\0';
                strncpy(cfg.wifi_password, password_, sizeof(cfg.wifi_password) - 1);
                cfg.wifi_password[sizeof(cfg.wifi_password) - 1] = '\0';
                app_.settings.save();
                app_.sounds.play(Sound::kWifiOk);
                // With the WiFi once a day, the day's sync now, while the
                // radio is awake anyway: the time and the ISS data from the
                // new network, before the radio goes back to sleep.
                if (app_.network.daily()) app_.network.sync_now();
                state_ = State::kWifiDone;
                state_since_ms_ = now_ms;
            } else if (wifi.failures() >= kConnectFailures || elapsed > kConnectTimeoutMs) {
                app_.sounds.play(Sound::kWifiFail);
                state_ = State::kWifiFailed;
                state_since_ms_ = now_ms;
            }
            break;

        case State::kWifiDone:
            if (elapsed >= kDoneShowMs) {
                // First time through, carry straight on to "where are you".
                if (wizard_ && !app_.settings.get().location_set) {
                    list_index_ = 0;
                    state_ = State::kPlaceList;
                } else {
                    wizard_ = false;
                    open_menu();
                }
            }
            break;

        default:
            break;
    }
}

void SetupMode::save_night() {
    Settings &cfg = app_.settings.get();
    cfg.night_mode = static_cast<uint8_t>(night_on_ ? NightMode::kAuto : NightMode::kOff);
    cfg.night_from_hour = static_cast<uint8_t>(night_from_);
    cfg.night_to_hour = static_cast<uint8_t>(night_to_);
    app_.settings.save();
    app_.sounds.play(Sound::kSaved);

    char hours[24];
    snprintf(hours, sizeof(hours), "%d bis %d Uhr", night_from_, night_to_);
    app_.toast("Nachtuhr", night_on_ ? hours : "aus");
    open_menu();
}

void SetupMode::save_birthday() {
    Settings &cfg = app_.settings.get();
    // The 31st of a short month becomes its last day; a leap year's, so that
    // the 29th of February can be somebody's birthday.
    if (birthday_day_ > 0) {
        const int last = days_in_month(2028, birthday_month_);
        if (birthday_day_ > last) birthday_day_ = last;
    }
    cfg.birthday_day = static_cast<uint8_t>(birthday_day_);
    cfg.birthday_month = static_cast<uint8_t>(birthday_day_ > 0 ? birthday_month_ : 0);
    app_.settings.save();
    app_.sounds.play(Sound::kSaved);

    char when[24];
    snprintf(when, sizeof(when), "%d. %s", birthday_day_, month_long(birthday_month_));
    app_.toast("Geburtstag", birthday_day_ > 0 ? when : "keiner");
    open_menu();
}

void SetupMode::menu_value(int item, char *out, size_t len) const {
    const Settings &cfg = app_.settings.get();
    switch (item) {
        case kItemWifi:
            snprintf(out, len, "%s", app_.settings.wifi_configured() ? cfg.wifi_ssid : "noch keins");
            break;
        case kItemRadio:
            snprintf(out, len, "%s", app_.network.daily() ? "1x am Tag" : app_.network.enabled() ? "an" : "aus");
            break;
        case kItemPlace: {
            const float lat = cfg.latitude_deg, lon = cfg.longitude_deg;
            snprintf(out, len, "%.2f" SYM_DEG "%c %.2f" SYM_DEG "%c",
                     static_cast<double>(lat < 0 ? -lat : lat), lat < 0 ? 'S' : 'N',
                     static_cast<double>(lon < 0 ? -lon : lon), lon < 0 ? 'W' : 'O');
            break;
        }
        case kItemZone: {
            char zone[16];
            format_zone(zone, sizeof(zone), cfg.utc_offset_min);
            snprintf(out, len, "%s%s", zone, cfg.dst_rule ? ", Sommerz." : "");
            break;
        }
        case kItemIssAlert:
            snprintf(out, len, "%s", alert_word(cfg.iss_alert));
            break;
        case kItemVolume:
            snprintf(out, len, "%s", volume_word(cfg.volume));
            break;
        case kItemNight:
            if (static_cast<NightMode>(cfg.night_mode) == NightMode::kAuto) {
                snprintf(out, len, "%u-%u Uhr rot", cfg.night_from_hour, cfg.night_to_hour);
            } else {
                snprintf(out, len, "aus");
            }
            break;
        case kItemLamp:
            snprintf(out, len, "%s", lamp_word(cfg.button_lamp));
            break;
        case kItemRingLight: {
            static const char *const kWords[kClockRingDimChoices] = {"hell", "gedämpft", "schwach"};
            snprintf(out, len, "%s", kWords[clock_ring_dim(cfg.flags)]);
            break;
        }
        case kItemGas:
            snprintf(out, len, "%s", (cfg.flags & kFlagGasAlarmOff) != 0 ? "aus" : "an");
            break;
        case kItemClock:
            if (app_.time.valid()) {
                const LocalTime t = app_.time.local_now();
                snprintf(out, len, "%02d.%02d. %02d:%02d", t.day, t.month, t.hour, t.minute);
            } else {
                snprintf(out, len, "unbekannt");
            }
            break;
        case kItemBirthday:
            if (cfg.birthday_day > 0) {
                snprintf(out, len, "%u. %s", cfg.birthday_day, month_long(cfg.birthday_month));
            } else {
                snprintf(out, len, "keiner");
            }
            break;
        case kItemDemo:
            snprintf(out, len, "drücken = Start");
            break;
        case kItemBack:
            out[0] = '\0';
            break;
        default:
            snprintf(out, len, "drücken");
            break;
    }
}

void SetupMode::draw(uint32_t now_ms) {
    Screen         &lcd = app_.screen;
    Digits         &digits = app_.digits;
    Ring           &ring = app_.ring;
    net::Wifi      &wifi = app_.wifi();
    const Settings &cfg = app_.settings.get();
    const uint32_t  elapsed = now_ms - state_since_ms_;
    char            text[64];

    ring.clear();
    digits.colour({200, 200, 200});
    digits.clear();

    // A pair of dots chasing round: "working on it".
    auto spinner = [&](const Rgb &c) {
        const float pos = static_cast<float>(now_ms % 1200) / 50.0f;
        ring.dot(pos, c);
        ring.dot(pos + 12.0f, c);
    };

    switch (state_) {
        case State::kTop: {
            lcd.line(0, "Einstellungen");
            lcd.line(1, "drücken = öffnen");
            digits.text("SEt");
            for (int i = 0; i < 3; i++) {
                ring.dot(static_cast<float>(now_ms % 9600) / 400.0f + static_cast<float>(i) * 8.0f,
                         {0.35f, 0.35f, 0.35f});
            }
            break;
        }

        case State::kMenu: {
            lcd.line(0, kItemNames[menu_index_]);
            menu_value(menu_index_, text, sizeof(text));
            lcd.line(1, text);
            digits.number(menu_index_ + 1);
            // Where in the list this is, as a mark round the ring.
            ring.dot(static_cast<float>(menu_index_) * Ring::kCount / kItemCount, {0.7f, 0.7f, 0.7f});
            break;
        }

        case State::kWifiScan: {
            lcd.line(0, "Suche WLAN");
            static const char *const kDots[4] = {"", ".", "..", "..."};
            lcd.line(1, kDots[(now_ms / 400) % 4]);
            spinner({0.0f, 0.4f, 1.0f});
            break;
        }

        case State::kWifiList: {
            const int networks = wifi.scan_count();
            const int count = wifi_list_count();
            if (list_index_ >= count) list_index_ = count - 1;
            lcd.line(0, networks > 0 ? "Welches WLAN?" : "Kein WLAN da");
            if (list_index_ < networks) {
                const net::ScanEntry &e = wifi.scan(list_index_);
                lcd.line(1, e.ssid);
                // Signal strength as an arc: -90 dBm is barely there, -40 is
                // sitting on the router.
                float s = (static_cast<float>(e.rssi) + 90.0f) / 50.0f;
                s = s < 0.05f ? 0.05f : (s > 1.0f ? 1.0f : s);
                ring.arc(0.0f, s * Ring::kCount, {0.0f, 0.35f, 0.9f});
            } else {
                const int extra = list_index_ - networks;
                if (extra == 0) {
                    lcd.line(1, "(neu suchen)");
                } else if (app_.settings.wifi_configured() && extra == 1) {
                    lcd.line(1, "(WLAN löschen)");
                } else {
                    lcd.line(1, "(zurück)");
                }
            }
            digits.number(list_index_ + 1);
            break;
        }

        case State::kWifiPassword:
            entry_.draw(lcd);
            digits.text("PASS");
            break;

        case State::kWifiConnecting:
            lcd.line(0, "Verbinde mit");
            lcd.line(1, ssid_);
            spinner({0.9f, 0.6f, 0.0f});
            digits.number(static_cast<int>(elapsed / 1000));
            break;

        case State::kWifiDone: {
            lcd.line(0, SYM_TICK " Verbunden!");
            wifi.ip_string(text, sizeof(text));
            lcd.line(1, text);
            ring.fill({0.0f, 0.5f, 0.1f});
            break;
        }

        case State::kWifiFailed:
            switch (wifi.last_failure()) {
                case net::Wifi::Failure::kBadPassword: lcd.line(0, "Passwort falsch?"); break;
                case net::Wifi::Failure::kNotFound:    lcd.line(0, "Netz nicht da"); break;
                default:                               lcd.line(0, "Keine Verbindung"); break;
            }
            lcd.line(1, "nochmal: drücken");
            ring.fill({0.5f, 0.0f, 0.0f});
            break;

        case State::kPlaceList: {
            lcd.line(0, "Wo bist du?");
            if (list_index_ == 0) {
                lcd.line(1, "(Koordinaten)");
            } else if (list_index_ <= kPlaceCount) {
                lcd.line(1, kPlaces[list_index_ - 1].name);
            } else {
                lcd.line(1, "(zurück)");
            }
            digits.number(list_index_ + 1);
            break;
        }

        case State::kLatitude: {
            const int a = lat_centi_ < 0 ? -lat_centi_ : lat_centi_;
            lcd.line(0, "Breitengrad");
            lcd.linef(1, "%c %2d.%02d" SYM_DEG, lat_centi_ < 0 ? 'S' : 'N', a / 100, a % 100);
            lcd.cursor(fine_ ? 6 : 3, 1);
            snprintf(text, sizeof(text), "%2d.%02d", a / 100, a % 100);
            digits.text(text);
            break;
        }

        case State::kLongitude: {
            const int a = lon_centi_ < 0 ? -lon_centi_ : lon_centi_;
            lcd.line(0, "Längengrad");
            lcd.linef(1, "%c %3d.%02d" SYM_DEG, lon_centi_ < 0 ? 'W' : 'O', a / 100, a % 100);
            lcd.cursor(fine_ ? 7 : 4, 1);
            if (a >= 10000) {
                digits.number(a / 100);
            } else {
                snprintf(text, sizeof(text), "%2d.%02d", a / 100, a % 100);
                digits.text(text);
            }
            break;
        }

        case State::kZoneOffset: {
            lcd.line(0, "Zeitzone");
            format_zone(text, sizeof(text), zone_min_);
            lcd.line(1, text);
            break;
        }

        case State::kZoneRule:
            lcd.line(0, "Sommerzeit");
            lcd.line(1, zone_rule_ ? "automatisch (EU)" : "keine");
            break;

        case State::kNightOnOff:
            lcd.line(0, "Nachtuhr");
            if (night_on_) {
                lcd.linef(1, "an, %d-%d Uhr", night_from_, night_to_);
            } else {
                lcd.line(1, "aus");
            }
            digits.text(night_on_ ? "  An" : " AUS");
            break;

        case State::kNightFrom:
        case State::kNightTo: {
            // Both hours in view, the cursor under the one being turned, and
            // that one on the digits as the time it stands for.
            const bool from = state_ == State::kNightFrom;
            lcd.line(0, from ? "Nachtuhr ab" : "Nachtuhr bis");
            lcd.linef(1, "%02d:00 - %02d:00", night_from_, night_to_);
            lcd.cursor(from ? 1 : 9, 1);
            digits.clock(from ? night_from_ : night_to_, 0, true);
            break;
        }

        case State::kRingTop:
            lcd.line(0, "Licht nach oben");
            lcd.line(1, "drehen, drücken");
            ring.set_physical(ring_offset_, {1.0f, 1.0f, 1.0f});
            digits.number(ring_offset_);
            break;

        case State::kRingDirection: {
            // White on top, and a green one that should sit to its right. If
            // it shows up on the left, the ring counts the other way round.
            lcd.line(0, "Grün rechts?");
            lcd.line(1, "sonst drehen");
            const int step = ring_reversed_ ? -3 : 3;
            ring.set_physical(ring_offset_, {1.0f, 1.0f, 1.0f});
            ring.set_physical(ring_offset_ + step, {0.0f, 0.9f, 0.0f});
            ring.set_physical(ring_offset_ - step, {0.45f, 0.0f, 0.0f});
            break;
        }

        case State::kClockHow:
            lcd.line(0, "Uhr stellen:");
            lcd.line(1, clock_by_hand_ ? "von Hand" : "aus dem Internet");
            if (app_.time.valid()) {
                const LocalTime t = app_.time.local_now();
                digits.clock(t.hour, t.minute, t.second % 2 == 0);
            }
            break;

        case State::kClockSet: {
            static const int kCursor[5] = {1, 4, 9, 12, 15};
            lcd.line(0, "Uhr stellen");
            lcd.linef(1, "%02d.%02d.%04d %02d:%02d", clock_[0], clock_[1], clock_[2], clock_[3],
                      clock_[4]);
            lcd.cursor(kCursor[clock_field_], 1);
            digits.clock(clock_[3], clock_[4], true);
            break;
        }

        case State::kBirthdayDay:
        case State::kBirthdayMonth: {
            const bool day = state_ == State::kBirthdayDay;
            lcd.line(0, "Geburtstag");  // the cursor shows which half is turning
            if (birthday_day_ == 0) {
                lcd.line(1, "keiner");
            } else {
                lcd.linef(1, "%d. %s", birthday_day_, month_long(birthday_month_));
                lcd.cursor(day ? (birthday_day_ < 10 ? 0 : 1) : 3 + (birthday_day_ < 10 ? 0 : 1), 1);
                digits.pair(birthday_day_, birthday_month_, false);
                digits.dot(1, true);
            }
            break;
        }

        case State::kInfo: {
            digits.number(info_page_ + 1);
            switch (info_page_) {
                case 0:
                    lcd.linef(0, "WLAN %s", app_.network.wifi_status());
                    lcd.line(1, app_.settings.wifi_configured() ? cfg.wifi_ssid : "-");
                    break;
                case 1:
                    lcd.line(0, "IP-Adresse");
                    wifi.ip_string(text, sizeof(text));
                    lcd.line(1, text);
                    break;
                case 2: {
                    static const char *const kSource[4] = {"unbekannt", "Uhrenchip", "Internet",
                                                           "von Hand"};
                    lcd.linef(0, "Zeit: %s", kSource[static_cast<int>(app_.time.source())]);
                    if (app_.time.last_ntp() != 0 && app_.time.now() >= app_.time.last_ntp()) {
                        char ago[24];
                        App::format_until(ago, sizeof(ago), app_.time.now() - app_.time.last_ntp());
                        lcd.linef(1, "Sync vor %s", ago);
                    } else {
                        lcd.line(1, "noch kein Sync");
                    }
                    break;
                }
                case 3:
                    lcd.line(0, app_.iss.builtin_elements() ? "ISS-Daten (alt)" : "ISS-Daten");
                    if (!app_.time.valid()) {
                        lcd.line(1, "Uhrzeit fehlt");
                    } else {
                        lcd.linef(1, "%.1f Tage alt", static_cast<double>(app_.iss.elements_age_days()));
                    }
                    break;
                case 4:
                    lcd.linef(0, "CO2 %s Uhr %s", app_.air().sensor ? "ok" : "--",
                              app_.time.rtc_present() ? "ok" : "--");
                    lcd.linef(1, "Gas %.2fV x%.1f", static_cast<double>(app_.gas().latest_volts()),
                              static_cast<double>(app_.gas_ratio()));
                    break;
                default:
                    lcd.line(0, "ISS-Box 1.0");
                    lcd.line(1, __DATE__);
                    break;
            }
            break;
        }
    }
}

}  // namespace app
