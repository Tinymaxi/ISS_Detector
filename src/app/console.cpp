#include "app/console.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "app/boot_guard.hpp"
#include "app/clock_themes.hpp"
#include "drivers/i2c_bus.hpp"
#include "hardware/watchdog.h"
#include "pico/bootrom.h"
#include "pico/stdlib.h"

namespace app {
namespace {

// In the order of ModeId.
const char *const kModeNames[] = {"uhr",   "iss",   "himmel", "luft",  "pups",   "spiel", "rechnen",
                                  "witze", "disco", "wecker", "timer", "schlaf", "setup"};
static_assert(sizeof(kModeNames) / sizeof(kModeNames[0]) == static_cast<size_t>(ModeId::kCount),
              "a console name for every mode");

void print_help() {
    printf(
        "\n"
        "  s                     show what is on the LCD, the digits and the ring\n"
        "  status                time, WiFi, ISS data, sensors, settings\n"
        "  passes                the list of coming visible ISS passes\n"
        "\n"
        "  r [n] / l [n]         turn the knob right / left n clicks\n"
        "  ok                    press the knob         hold    hold it down (back)\n"
        "  b                     press the big button   bh      hold it down   blong  for 5 s\n"
        "  dark                  lights out, as if it had been held for five seconds; again, or b, for on\n"
        "  night                 the night clock now, whatever the hour; again to leave it\n"
        "  mode <name>           uhr iss himmel luft pups spiel rechnen witze disco\n"
        "                        wecker timer schlaf setup\n"
        "  theme [n]             the clock's colours: list them, or choose one\n"
        "  face [n]              what the clock's ring shows: list them, or choose one\n"
        "  ringdim <0-2>         the clock's ring: full, dimmed, faint\n"
        "  ringlift [pct]        the whole ring this much brighter than drawn, 100 = as drawn\n"
        "                        (until restarted; to try a level out)\n"
        "  lamp <0-3>            the button's lamp: breathes, steady, off, out after 5 idle min\n"
        "\n"
        "  wifi <ssid> [pass]    join a network and remember it     wifi off   forget it\n"
        "  radio <on|daily|off>  the WiFi on, once a day, or off, as in the settings\n"
        "  sync                  with the WiFi daily: sync now\n"
        "  wifilimit [ms]        the time a call into the WiFi chip may take before the chip\n"
        "                        is switched off and on again; 0 = built in\n"
        "                        (until restarted; to try that out)\n"
        "  loc <lat> <lon> [m]   set the home location, degrees north and east\n"
        "  zone <min> <0|1>      minutes east of UTC; 1 = European summer time\n"
        "  time <unix>           set the clock by hand (UTC seconds)\n"
        "  refresh               fetch the time and the ISS data again now\n"
        "\n"
        "  demo [s]              a pretend ISS pass starting in s seconds (default 40)\n"
        "  arm <n> / disarm      ask to be called for pass n, or for none\n"
        "  alarm <hh:mm|off|now> set the alarm clock, or set it off\n"
        "  tone [n]              the alarm's ringtones: list them, or play one\n"
        "  timer <s> | stop      start the kitchen timer for s seconds (0 = stopwatch), or stop it\n"
        "  co2 <ppm>             pretend the CO2 sensor reads this (0 = real sensor)\n"
        "  stale <days>          pretend the ISS data is this old (0 = its real age)\n"
        "  stars <n>             set the stars RECHNEN has collected, e.g. 0 after testing\n"
        "  records clear         the game's and the pups' best and RECHNEN's stars back to 0\n"
        "  gas <x> | now         pretend the gas reads x times its reference (0 = real); now = alarm\n"
        "  sound <n> / sounds    play sound n / list them\n"
        "  vol <0-3>             volume\n"
        "\n"
        "  i2c scan              list what answers on the I2C bus\n"
        "  i2c w <addr> <b> ...  write bytes (hex) one at a time, saying which are acknowledged\n"
        "  i2c r <addr> <n>      read n bytes (hex address)\n"
        "  i2c f <addr> <b> ...  send the bytes whatever the device answers\n"
        "  i2c speed <us> / stretch <us>   the bus's quarter clock, and its wait for a held clock\n"
        "  light <0-255>         set the LCD's backlight straight away (a test)\n"
        "  lcdrgb <r> <g> <b>    the backlight's three channels, each as given (a test)\n"
        "  nightdim [n]          the night digits lit one frame in n: 1 (the default) is\n"
        "                        steady; higher is dimmer but flickers (1-32)\n"
        "\n"
        "  factory               forget every setting       reboot / bootsel\n"
        "  hang                  hold the main loop: the watchdog restarts the box, and the\n"
        "                        next start says where it was stuck (to try that out)\n"
        "\n");
}

}  // namespace

void Console::poll() {
    for (int budget = 0; budget < 32; budget++) {
        const int c = getchar_timeout_us(0);
        if (c == PICO_ERROR_TIMEOUT) return;

        if (c == '\r' || c == '\n') {
            if (length_ > 0) {
                line_[length_] = '\0';
                length_ = 0;
                execute(line_);
            }
        } else if (c == 0x08 || c == 0x7F) {
            if (length_ > 0) length_--;
        } else if (c >= 0x20 && c < 0x7F && length_ < sizeof(line_) - 1) {
            line_[length_++] = static_cast<char>(c);
        }
    }
}

void Console::print_status() {
    const Settings &cfg = app_.settings.get();
    net::Wifi      &wifi = app_.wifi();

    printf("\n--- status ---\n");
    BootGuard::report();
    if (BootGuard::watchdog_restart() && net::Wifi::hung_in() != nullptr) {
        printf("boot: the WiFi chip's driver was busy with \"%s\" then\n", net::Wifi::hung_in());
    }
    printf("up       %lu s since this start\n",
           static_cast<unsigned long>(to_ms_since_boot(get_absolute_time()) / 1000));
    if (app_.time.valid()) {
        static const char *const kSource[] = {"none", "DS3231", "NTP", "set by hand"};
        const uint32_t           now = app_.time.now();
        const LocalTime          t = app_.time.local(now);
        printf("time     %04d-%02d-%02d %02d:%02d:%02d local (%s), unix %lu, from %s\n", t.year,
               t.month, t.day, t.hour, t.minute, t.second, t.summer ? "summer" : "winter",
               static_cast<unsigned long>(now), kSource[static_cast<int>(app_.time.source())]);
    } else {
        printf("time     unknown%s\n", app_.time.rtc_present() ? " (DS3231 present but never set)"
                                                               : " (no DS3231 answering)");
    }

    char ip[20];
    wifi.ip_string(ip, sizeof(ip));
    printf("wifi     %s", app_.network.wifi_status());
    if (app_.settings.wifi_configured()) printf(", network \"%s\"", cfg.wifi_ssid);
    if (wifi.up()) printf(", %s, %d dBm", ip, wifi.rssi());
    printf("\n");
    if (app_.network.daily()) {
        char last[24] = "never";
        if (app_.network.last_sync_ok() != 0) {
            const LocalTime t = app_.time.local(app_.network.last_sync_ok());
            snprintf(last, sizeof last, "%02d.%02d. %02d:%02d", t.day, t.month, t.hour, t.minute);
        }
        const uint32_t next = app_.network.next_sync_in_s();
        printf("         daily: %s; last good sync %s; %s; next in %luh %02lumin\n",
               app_.network.syncing() ? "SYNCING NOW" : "asleep", last,
               app_.network.sync_failing() ? app_.network.sync_failure() : "no failures",
               static_cast<unsigned long>(next / 3600), static_cast<unsigned long>((next % 3600) / 60));
    }

    printf("place    %.3f N, %.3f E, %d m%s\n", static_cast<double>(cfg.latitude_deg),
           static_cast<double>(cfg.longitude_deg), cfg.altitude_m,
           cfg.location_set ? "" : " (default, not confirmed)");
    printf("zone     UTC%+d min, summer time rule %u\n", cfg.utc_offset_min, cfg.dst_rule);

    printf("iss      elements %.2f days old%s%s, %d passes listed%s\n",
           static_cast<double>(app_.iss.elements_age_days()),
           app_.iss.builtin_elements() ? " (built in)" : "",
           app_.iss.elements_stale() ? " STALE" : "", app_.iss.count(),
           app_.iss.searching() ? ", searching" : "");
    if (app_.iss.last_search_ms() != 0) {
        printf("         last search: %lu evaluations in %lu ms\n",
               static_cast<unsigned long>(app_.iss.last_search_evals()),
               static_cast<unsigned long>(app_.iss.last_search_ms()));
    }
    const auto &live = app_.iss.live();
    if (live.valid) {
        printf("         now: bearing %.0f, %.1f deg %s the horizon, %.0f km, over %.1f N %.1f E%s\n",
               live.look.az_deg, live.look.el_deg < 0 ? -live.look.el_deg : live.look.el_deg,
               live.look.el_deg < 0 ? "below" : "above", live.look.range_km, live.ground.lat_deg,
               live.ground.lon_deg, live.sunlit ? ", sunlit" : ", in shadow");
    }
    const astro::Pass *target = app_.iss.target();
    if (target != nullptr && app_.time.valid()) {
        const LocalTime t = app_.time.local(target->start);
        printf("         target: %02d.%02d. %02d:%02d:%02d, %u stars%s%s\n", t.day, t.month, t.hour,
               t.minute, t.second, target->stars, app_.iss.armed() ? ", ARMED" : "",
               app_.iss.demo() ? ", DEMO" : "");
    }

    const Air &air = app_.air();
    if (air.valid) {
        printf("air      %u ppm, %.1f C, %.0f %%rH%s\n", air.co2_ppm,
               static_cast<double>(air.temperature_c), static_cast<double>(air.humidity_pct),
               air.stuffy ? "  STUFFY" : "");
    } else {
        printf("air      %s\n", air.sensor ? "sensor present, no reading yet" : "no CO2 sensor");
    }
    printf("gas      %.3f V, baseline %.3f V, score %d\n",
           static_cast<double>(app_.gas().latest_volts()),
           static_cast<double>(app_.gas().baseline_volts()),
           app_.gas().score(app_.gas().excess_volts()));

    printf("gas watch reference %.3f V, reading %.2f x it%s%s%s\n",
           static_cast<double>(app_.gas_reference()), static_cast<double>(app_.gas_ratio()),
           app_.gas_learning() ? ", still learning (first ten minutes)" : "",
           app_.gas_high_ms() ? ", HIGH" : "", (cfg.flags & kFlagGasAlarmOff) ? ", alarm off" : "");
    if (app_.gas_high_ms()) {
        printf("         high for %lu s\n", static_cast<unsigned long>(app_.gas_high_ms() / 1000));
    }

    printf("alarm    %02u:%02u %s, ringtone %s\n", cfg.alarm_hour, cfg.alarm_minute,
           cfg.alarm_on ? "on" : "off", Sounds::ringtone_name(cfg.alarm_tone));
    {
        const KitchenTimer &t = app_.timer;
        static const char *const kState[] = {"ready", "RUNNING", "paused"};
        const unsigned long      shown = t.shown_ms(app_.now_ms()) / 1000;
        printf("timer    %s, set to %lu:%02lu, %s, showing %lu:%02lu\n",
               t.stopwatch() ? "stopwatch" : "countdown",
               static_cast<unsigned long>(t.set_seconds() / 60),
               static_cast<unsigned long>(t.set_seconds() % 60),
               kState[static_cast<int>(t.state())], shown / 60, shown % 60);
    }
    char night_hours[12];
    if (static_cast<NightMode>(cfg.night_mode) == NightMode::kAuto) {
        snprintf(night_hours, sizeof(night_hours), "%u-%u", cfg.night_from_hour, cfg.night_to_hour);
    } else {
        snprintf(night_hours, sizeof(night_hours), "off");
    }
    printf("clock    ring %s; colours %d of %d, %s; lights %s; night clock %s\n",
           clock_face_name(cfg.clock_face), cfg.clock_theme % clock_theme_count() + 1, clock_theme_count(),
           clock_theme_name(cfg.clock_theme),
           app_.peeking() ? "OUT (showing the time)" : app_.dark() ? "OUT" : app_.night() ? "NIGHT CLOCK" : "on",
           night_hours);
    printf("disco    sound %s\n", (cfg.flags & kFlagDiscoSound) ? "on" : "off");
    {
        static const char *const kLamp[kButtonLampChoices] = {"breathes", "glows steadily", "off",
                                                              "breathes, out after 5 idle minutes"};
        printf("button   lamp %s, now at %u\n", kLamp[cfg.button_lamp % kButtonLampChoices],
               app_.button_lamp_level());
    }
    if (app_.sky.sun_known()) {
        char rise[8], set[8];
        SkyInfo::format(rise, sizeof(rise), app_.sky.sunrise_min());
        SkyInfo::format(set, sizeof(set), app_.sky.sunset_min());
        const astro::MoonPhase &m = app_.sky.moon();
        printf("sky      sunrise %s, sunset %s; moon %.0f%% lit, %s, full in %.1f days, new in %.1f\n",
               rise, set, 100.0 * m.illuminated, m.waxing ? "waxing" : "waning", m.days_to_full,
               m.days_to_new);
    }
    printf("sound    volume %u, ISS alert mode %u\n", cfg.volume, cfg.iss_alert);
    printf("ring     twelve o'clock at pixel %u, %s\n", cfg.ring_offset,
           cfg.ring_reversed ? "counting anticlockwise" : "counting clockwise");
    printf("records  game %u, pups %u; sums: %u stars, level %u\n", cfg.game_best, cfg.pups_best,
           static_cast<unsigned>(cfg.math_stars), static_cast<unsigned>(cfg.math_level));
    {
        // The last thing the box did on its own, for "what was that noise?".
        const BoxEvent e = static_cast<BoxEvent>(cfg.last_event);
        const char    *what = e == BoxEvent::kAlarm      ? "the alarm clock rang"
                              : e == BoxEvent::kTimer    ? "the kitchen timer rang"
                              : e == BoxEvent::kGas      ? "the gas alarm rang"
                              : e == BoxEvent::kWatchdog ? "the watchdog restarted it"
                                                         : nullptr;
        if (what == nullptr) {
            printf("last     nothing recorded\n");
        } else {
            char when[32] = "at a time not known";
            if (cfg.last_event_time != 0) {
                const LocalTime t = app_.time.local(cfg.last_event_time);
                snprintf(when, sizeof when, "%02d.%02d. %02d:%02d", t.day, t.month, t.hour, t.minute);
            }
            printf("last     %s, %s", what, when);
            if (e == BoxEvent::kWatchdog) {
                printf(", hung in \"%s\"", BootGuard::name(static_cast<LoopStep>(cfg.last_event_detail)));
            }
            printf("\n");
        }
    }
    {
        const drivers::Lcd1602Rgb &lcd = app_.screen.lcd();
        static const char *const   kKind[] = {"NONE FOUND", "PCA9633", "three-channel"};
        printf("lcd      %s; backlight %s at 0x%02X, last sent %u %u %u, %s\n",
               app_.screen.present() ? "present" : "NOT ANSWERING",
               kKind[static_cast<int>(lcd.backlight())], lcd.backlight_addr(), lcd.backlight_sent(0),
               lcd.backlight_sent(1), lcd.backlight_sent(2),
               lcd.backlight_acked() ? "acknowledged" : "NOT ACKNOWLEDGED");
    }
    app_.dump_display();
    printf("\n");
}

void Console::print_passes() {
    if (!app_.time.valid()) {
        printf("no time yet, so no passes\n");
        return;
    }
    printf("\n%d visible passes%s:\n", app_.iss.count(),
           app_.iss.searching() ? " so far (still searching)" : "");
    for (int i = 0; i < app_.iss.count(); i++) {
        const astro::Pass &p = app_.iss.pass(i);
        const LocalTime    a = app_.time.local(p.start);
        const LocalTime    b = app_.time.local(p.end);
        printf("  %2d  %s %02d.%02d. %02d:%02d:%02d - %02d:%02d:%02d  %u*  top %2.0f deg  "
               "mag %+.1f  %s (%.0f) > %s (%.0f)%s\n",
               i, weekday_short(a.weekday), a.day, a.month, a.hour, a.minute, a.second, b.hour,
               b.minute, b.second, p.stars, static_cast<double>(p.peak_el),
               static_cast<double>(p.magnitude), astro::compass_point(p.start_az),
               static_cast<double>(p.start_az), astro::compass_point(p.end_az),
               static_cast<double>(p.end_az), app_.iss.is_armed(p) ? "  ARMED" : "");
    }
    printf("\n");
}

// For finding out what a device on the bus will take: "i2c w 2d 01 ff" sends
// the address and then each byte, and reports the acknowledgement of each, not
// giving up at the first refusal the way the drivers do.
static void i2c_command(char *sub, char *rest) {
    drivers::SoftI2C &bus = drivers::i2c_bus();
    if (sub == nullptr) return;
    if (!strcmp(sub, "scan")) {
        printf("i2c: answering:");
        int found = 0;
        for (uint8_t a = 0x08; a < 0x78; a++) {
            if (bus.probe(a)) {
                printf(" 0x%02X", a);
                found++;
            }
        }
        printf("%s\n", found ? "" : " nothing");
        return;
    }
    if (!strcmp(sub, "speed") || !strcmp(sub, "stretch")) {
        char *value = strtok(rest, " ");
        if (value != nullptr) {
            const uint us = static_cast<uint>(strtoul(value, nullptr, 10));
            if (!strcmp(sub, "speed")) {
                bus.set_bit_delay_us(us);
            } else {
                bus.set_stretch_timeout_us(us);
            }
        }
        printf("i2c: quarter clock %u us, waits %u us for a held clock\n", bus.bit_delay_us(),
               bus.stretch_timeout_us());
        return;
    }
    char *addr_text = strtok(rest, " ");
    if (addr_text == nullptr) return;
    const uint8_t addr = static_cast<uint8_t>(strtoul(addr_text, nullptr, 16));
    if (!strcmp(sub, "f")) {
        uint8_t bytes[16];
        size_t  n = 0;
        for (char *b = strtok(nullptr, " "); b != nullptr && n < sizeof(bytes); b = strtok(nullptr, " ")) {
            bytes[n++] = static_cast<uint8_t>(strtoul(b, nullptr, 16));
        }
        const uint32_t acks = bus.write_regardless(addr, bytes, n);
        printf("i2c: 0x%02X sent %zu byte%s regardless; acknowledged:", addr, n, n == 1 ? "" : "s");
        for (size_t i = 0; i <= n; i++) printf(" %s", (acks >> i) & 1u ? "y" : "n");
        printf("\n");
    } else if (!strcmp(sub, "w")) {
        uint8_t bytes[16];
        size_t  n = 0;
        for (char *b = strtok(nullptr, " "); b != nullptr && n < sizeof(bytes); b = strtok(nullptr, " ")) {
            bytes[n++] = static_cast<uint8_t>(strtoul(b, nullptr, 16));
        }
        // One byte at a time, each time from the start, so a refusal of one
        // does not hide what the next would have done.
        printf("i2c: 0x%02X address %s", addr, bus.probe(addr) ? "ACK" : "NACK");
        for (size_t i = 1; i <= n; i++) {
            const bool ok = bus.write(addr, bytes, i);
            printf(", %zu byte%s %s", i, i == 1 ? "" : "s", ok ? "ACK" : "NACK");
        }
        printf("\n");
    } else if (!strcmp(sub, "r")) {
        char   *count_text = strtok(nullptr, " ");
        size_t  n = count_text ? strtoul(count_text, nullptr, 10) : 1;
        uint8_t data[16] = {};
        if (n > sizeof(data)) n = sizeof(data);
        const bool ok = bus.read(addr, data, n);
        printf("i2c: read 0x%02X %s:", addr, ok ? "ACK" : "NACK");
        for (size_t i = 0; i < n; i++) printf(" %02X", data[i]);
        printf("\n");
    }
}

void Console::execute(char *line) {
    // The I2C test command takes any number of bytes, so it is split off
    // before the usual three arguments are cut out of the line.
    if (!strncmp(line, "i2c ", 4)) {
        char *rest = line + 4;
        char *space = strchr(rest, ' ');
        if (space != nullptr) *space = '\0';
        i2c_command(rest, space != nullptr ? space + 1 : nullptr);
        return;
    }

    char *cmd = strtok(line, " ");
    if (cmd == nullptr) return;
    char *a1 = strtok(nullptr, " ");
    char *a2 = strtok(nullptr, " ");
    char *a3 = strtok(nullptr, " ");

    Settings &cfg = app_.settings.get();
    Input     in;

    if (!strcmp(cmd, "help") || !strcmp(cmd, "?")) {
        print_help();
    } else if (!strcmp(cmd, "s") || !strcmp(cmd, "screen")) {
        app_.dump_display();
    } else if (!strcmp(cmd, "status")) {
        print_status();
    } else if (!strcmp(cmd, "passes")) {
        print_passes();

    } else if (!strcmp(cmd, "r") || !strcmp(cmd, "l")) {
        const int n = a1 ? atoi(a1) : 1;
        in.turn = cmd[0] == 'r' ? n : -n;
        app_.input.inject(in);
    } else if (!strcmp(cmd, "ok")) {
        in.click = true;
        app_.input.inject(in);
    } else if (!strcmp(cmd, "hold")) {
        in.hold = true;
        app_.input.inject(in);
    } else if (!strcmp(cmd, "b")) {
        // A short press: down, and up again.
        in.button = true;
        in.button_tap = true;
        in.button_release = true;
        app_.input.inject(in);
    } else if (!strcmp(cmd, "bh")) {
        in.button_hold = true;
        app_.input.inject(in);
    } else if (!strcmp(cmd, "blong")) {
        // As if held for the five seconds: down, held, and long.
        in.button = true;
        in.button_hold = true;
        in.button_long = true;
        app_.input.inject(in);
    } else if (!strcmp(cmd, "dark")) {
        if (app_.dark()) {
            app_.wake_up();
        } else {
            app_.lights_out();
        }
    } else if (!strcmp(cmd, "night")) {
        if (app_.night()) {
            app_.leave_night(true);
        } else {
            app_.enter_night(true);
        }
    } else if (!strcmp(cmd, "lamp") && a1) {
        const int n = atoi(a1);
        if (n >= 0 && n < kButtonLampChoices) {
            cfg.button_lamp = static_cast<uint8_t>(n);
            app_.settings.save();
        }
        printf("button lamp %d (0 breathes, 1 steady, 2 off, 3 out after 5 idle minutes)\n", cfg.button_lamp);
    } else if (!strcmp(cmd, "ringdim") && a1) {
        const int n = atoi(a1);
        if (n >= 0 && n < kClockRingDimChoices) {
            cfg.flags = with_clock_ring_dim(cfg.flags, n);
            app_.settings.save();
        }
        printf("clock ring brightness %d (0 full, 1 dimmed, 2 faint)\n", clock_ring_dim(cfg.flags));
    } else if (!strcmp(cmd, "ringlift")) {
        if (a1) {
            const int pct = atoi(a1);
            if (pct >= 50 && pct <= 400) app_.ring.set_lift(static_cast<float>(pct) / 100.0f);
        }
        printf("ring lift %d %% (built in: %d %%)\n", static_cast<int>(app_.ring.lift() * 100.0f + 0.5f),
               static_cast<int>(Ring::kDefaultLift * 100.0f + 0.5f));
    } else if (!strcmp(cmd, "face")) {
        const int count = static_cast<int>(ClockFace::kCount);
        if (a1) {
            const int n = atoi(a1);
            if (n >= 1 && n <= count) {
                cfg.clock_face = static_cast<uint8_t>(n - 1);
                app_.save_settings_soon();
                printf("clock ring: %s\n", clock_face_name(cfg.clock_face));
            } else {
                printf("there are %d; 'face' lists them\n", count);
            }
        } else {
            for (int i = 0; i < count; i++) {
                printf("  %d  %s%s\n", i + 1, clock_face_name(i),
                       i == cfg.clock_face % count ? "   <- now" : "");
            }
        }
    } else if (!strcmp(cmd, "theme")) {
        if (a1) {
            const int n = atoi(a1);
            if (n >= 1 && n <= clock_theme_count()) {
                cfg.clock_theme = static_cast<uint8_t>(n - 1);
                app_.save_settings_soon();
                printf("clock colours: %s\n", clock_theme_name(cfg.clock_theme));
            } else {
                printf("there are %d; 'theme' lists them\n", clock_theme_count());
            }
        } else {
            for (int i = 0; i < clock_theme_count(); i++) {
                printf("  %2d  %-12s %s%s\n", i + 1, clock_theme_name(i),
                       clock_theme_animated(i) ? "moves" : "still",
                       i == cfg.clock_theme % clock_theme_count() ? "   <- now" : "");
            }
        }
    } else if (!strcmp(cmd, "mode") && a1) {
        for (int i = 0; i < static_cast<int>(ModeId::kCount); i++) {
            if (!strcmp(a1, kModeNames[i])) app_.go(static_cast<ModeId>(i));
        }

    } else if (!strcmp(cmd, "wifi") && a1) {
        if (!strcmp(a1, "off")) {
            app_.wifi().disconnect();
            cfg.wifi_ssid[0] = cfg.wifi_password[0] = '\0';
            app_.settings.save();
            printf("wifi forgotten\n");
        } else {
            strncpy(cfg.wifi_ssid, a1, sizeof(cfg.wifi_ssid) - 1);
            cfg.wifi_ssid[sizeof(cfg.wifi_ssid) - 1] = '\0';
            strncpy(cfg.wifi_password, a2 ? a2 : "", sizeof(cfg.wifi_password) - 1);
            cfg.wifi_password[sizeof(cfg.wifi_password) - 1] = '\0';
            app_.settings.save();
            app_.wifi().connect(cfg.wifi_ssid, cfg.wifi_password);
            printf("joining \"%s\" — watch for 'wifi: connected'\n", cfg.wifi_ssid);
        }
    } else if (!strcmp(cmd, "nightdim")) {
        if (a1) app_.set_night_dim(atoi(a1));
        printf("night digits: each segment lit one frame in %d\n", app_.night_dim());
    } else if (!strcmp(cmd, "light") && a1) {
        app_.screen.backlight_test(static_cast<uint8_t>(atoi(a1)));
        printf("lcd light %d: %s\n", atoi(a1),
               app_.screen.lcd().backlight_acked() ? "taken" : "NOT TAKEN");
    } else if (!strcmp(cmd, "lcdrgb") && a1 && a2 && a3) {
        app_.screen.backlight_channels_test(static_cast<uint8_t>(atoi(a1)), static_cast<uint8_t>(atoi(a2)),
                                            static_cast<uint8_t>(atoi(a3)));
        printf("lcd channels %d %d %d: %s\n", atoi(a1), atoi(a2), atoi(a3),
               app_.screen.lcd().backlight_acked() ? "taken" : "NOT TAKEN");
    } else if (!strcmp(cmd, "radio") && a1) {
        app_.network.set_radio(!strcmp(a1, "off")     ? NetTasks::Radio::kOff
                               : !strcmp(a1, "daily") ? NetTasks::Radio::kDaily
                                                      : NetTasks::Radio::kOn);
        app_.settings.save();
    } else if (!strcmp(cmd, "sync")) {
        app_.network.sync_now();
        printf("daily sync: %s\n", app_.network.daily() ? "starting now" : "only in 'radio daily'");
    } else if (!strcmp(cmd, "loc") && a1 && a2) {
        cfg.latitude_deg = static_cast<float>(atof(a1));
        cfg.longitude_deg = static_cast<float>(atof(a2));
        if (a3) cfg.altitude_m = static_cast<int16_t>(atoi(a3));
        cfg.location_set = true;
        app_.settings.save();
        app_.iss.location_changed();
        printf("location set; working out the passes again\n");
    } else if (!strcmp(cmd, "zone") && a1) {
        cfg.utc_offset_min = static_cast<int16_t>(atoi(a1));
        if (a2) cfg.dst_rule = atoi(a2) ? 1 : 0;
        app_.settings.save();
        app_.apply_settings();
    } else if (!strcmp(cmd, "time") && a1) {
        app_.time.set_manual(static_cast<uint32_t>(strtoul(a1, nullptr, 10)));
        printf("clock set by hand\n");
    } else if (!strcmp(cmd, "refresh")) {
        app_.network.refresh();
        printf("asked for the time and the ISS data again\n");

    } else if (!strcmp(cmd, "demo")) {
        if (!app_.time.valid()) {
            printf("the demo needs the time; use 'time <unix>' or join a network\n");
        } else {
            app_.iss.start_demo(a1 ? static_cast<uint32_t>(atoi(a1)) : 40);
            app_.go(ModeId::kIss);
            printf("demo pass started\n");
        }
    } else if (!strcmp(cmd, "arm") && a1) {
        const int i = atoi(a1);
        if (i >= 0 && i < app_.iss.count()) {
            app_.iss.arm(app_.iss.pass(i));
            printf("armed pass %d\n", i);
        }
    } else if (!strcmp(cmd, "disarm")) {
        app_.iss.disarm();
    } else if (!strcmp(cmd, "alarm") && a1) {
        if (!strcmp(a1, "now")) {
            app_.ring_alarm();
        } else if (!strcmp(a1, "off")) {
            cfg.alarm_on = false;
            app_.settings.save();
        } else {
            int h = 0, m = 0;
            if (sscanf(a1, "%d:%d", &h, &m) == 2 && h >= 0 && h < 24 && m >= 0 && m < 60) {
                cfg.alarm_hour = static_cast<uint8_t>(h);
                cfg.alarm_minute = static_cast<uint8_t>(m);
                cfg.alarm_on = true;
                app_.settings.save();
                printf("alarm set for %02d:%02d\n", h, m);
            }
        }
    } else if (!strcmp(cmd, "tone")) {
        if (a1) {
            const int i = atoi(a1);
            app_.sounds.stop();
            app_.sounds.play_ringtone(i);
            printf("playing %s\n", Sounds::ringtone_name(i));
        } else {
            for (int i = 0; i < Sounds::ringtone_count(); i++) {
                printf("  %2d  %s%s\n", i, Sounds::ringtone_name(i),
                       i == cfg.alarm_tone % Sounds::ringtone_count() ? "   <- the alarm's" : "");
            }
        }
    } else if (!strcmp(cmd, "timer") && a1) {
        KitchenTimer &t = app_.timer;
        if (!strcmp(a1, "stop")) {
            t.reset();
            printf("timer stopped\n");
        } else {
            t.reset();
            t.set(static_cast<uint32_t>(atoi(a1)));
            t.start(app_.now_ms());
            printf("timer started: %s\n", t.stopwatch() ? "stopwatch" : "countdown");
        }
    } else if (!strcmp(cmd, "gas") && a1) {
        if (!strcmp(a1, "now")) {
            app_.ring_now(Ringing::kGas);
        } else {
            app_.fake_gas(static_cast<float>(atof(a1)));
            printf("gas watch reads %s\n", atof(a1) > 0.0 ? "the pretend value" : "the sensor");
        }
    } else if (!strcmp(cmd, "co2") && a1) {
        app_.fake_co2(static_cast<uint16_t>(atoi(a1)));
    } else if (!strcmp(cmd, "stale") && a1) {
        app_.iss.pretend_age_days(static_cast<float>(atof(a1)));
        printf("the ISS data counts as %.1f days old%s\n", static_cast<double>(app_.iss.elements_age_days()),
               app_.iss.elements_stale() ? ": too old" : "");
    } else if (!strcmp(cmd, "stars") && a1) {
        const long n = atol(a1);
        cfg.math_stars = static_cast<uint16_t>(n < 0 ? 0 : n > 0xFFFF ? 0xFFFF : n);
        app_.settings.save();
        printf("RECHNEN has %u stars\n", static_cast<unsigned>(cfg.math_stars));
    } else if (!strcmp(cmd, "records") && a1 && !strcmp(a1, "clear")) {
        app_.clear_records();
        printf("records cleared: game 0, pups 0, RECHNEN 0 stars (level %u stays)\n",
               static_cast<unsigned>(cfg.math_level));
    } else if (!strcmp(cmd, "sounds")) {
        for (int i = 0; i < static_cast<int>(Sound::kCount); i++) {
            printf("  %2d  %s\n", i, Sounds::name(static_cast<Sound>(i)));
        }
    } else if (!strcmp(cmd, "sound") && a1) {
        const int i = atoi(a1);
        if (i >= 0 && i < static_cast<int>(Sound::kCount)) {
            app_.sounds.stop();
            app_.sounds.play(static_cast<Sound>(i));
            printf("playing %s\n", Sounds::name(static_cast<Sound>(i)));
        }
    } else if (!strcmp(cmd, "vol") && a1) {
        cfg.volume = static_cast<uint8_t>(atoi(a1) & 3);
        app_.settings.save();
        app_.apply_settings();

    } else if (!strcmp(cmd, "factory")) {
        app_.wifi().disconnect();
        app_.settings.reset();
        app_.apply_settings();
        app_.iss.location_changed();
        printf("all settings back to defaults\n");
    } else if (!strcmp(cmd, "wifilimit")) {
        if (a1) {
            const int ms = atoi(a1);
            // Under the watchdog's eight seconds, or there is nothing to try.
            if (ms >= 0 && ms <= 6000) net::Wifi::set_call_limit_ms(static_cast<uint32_t>(ms));
        }
        const unsigned long built_in = net::Wifi::built_in_call_limit_ms();
        const unsigned long now = net::Wifi::call_limit_ms();
        printf("a call into the WiFi chip may take %lu ms (built in: %lu ms)\n", now != 0 ? now : built_in,
               built_in);
    } else if (!strcmp(cmd, "hang")) {
        printf("holding the main loop; the watchdog restarts the box in 8 s\n");
        while (true) tight_loop_contents();
    } else if (!strcmp(cmd, "reboot")) {
        watchdog_reboot(0, 0, 10);
        while (true) tight_loop_contents();
    } else if (!strcmp(cmd, "bootsel")) {
        reset_usb_boot(0, 0);
    } else {
        printf("unknown command '%s' — try 'help'\n", cmd);
    }
}

}  // namespace app
