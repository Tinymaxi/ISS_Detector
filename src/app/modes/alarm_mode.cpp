#include <cstdio>

#include "app/modes/modes.hpp"

namespace app {
namespace {

constexpr Colour kAlarmOn{255, 90, 0};
constexpr Colour kAlarmOff{90, 32, 0};

}  // namespace

void AlarmMode::handle(const Input &in) {
    Settings &cfg = app_.settings.get();

    if (field_ == Field::kNone) {
        // On a tap rather than as the button goes down. Holding the button
        // is how the lights are put out at bedtime, and that must not switch
        // off the alarm that was set a moment before.
        if (in.button_tap) {
            cfg.alarm_on = !cfg.alarm_on;
            app_.settings.save();
            app_.sounds.play(cfg.alarm_on ? Sound::kSaved : Sound::kBack);
        } else if (in.click) {
            hour_ = cfg.alarm_hour;
            minute_ = cfg.alarm_minute;
            tone_ = cfg.alarm_tone % Sounds::ringtone_count();
            field_ = Field::kHour;
            app_.sounds.play(Sound::kSelect);
        }
        return;
    }

    if (in.hold || in.button) {
        field_ = Field::kNone;  // give up, leaving the alarm as it was
        app_.sounds.stop();     // a ringtone being tried out included
        app_.sounds.play(Sound::kBack);
        return;
    }

    if (in.turn != 0) {
        switch (field_) {
            case Field::kHour:
                hour_ = wrap_index(hour_, in.turn, 24);
                app_.sounds.tick(in.turn);
                break;
            case Field::kMinute:
                minute_ = wrap_index(minute_, app_.input.accelerated(in.turn), 60);
                app_.sounds.tick(in.turn);
                break;
            default:
                // Each ringtone plays as the knob reaches it, so it can be
                // chosen by ear.
                tone_ = wrap_index(tone_, in.turn, Sounds::ringtone_count());
                app_.sounds.stop();
                app_.sounds.play_ringtone(tone_);
                break;
        }
    }

    if (in.click) {
        switch (field_) {
            case Field::kHour:
                field_ = Field::kMinute;
                app_.sounds.play(Sound::kSelect);
                break;
            case Field::kMinute:
                field_ = Field::kTone;
                app_.sounds.stop();
                app_.sounds.play_ringtone(tone_);
                break;
            default: {
                // Setting a time means wanting to be woken at it.
                cfg.alarm_hour = static_cast<uint8_t>(hour_);
                cfg.alarm_minute = static_cast<uint8_t>(minute_);
                cfg.alarm_tone = static_cast<uint8_t>(tone_);
                cfg.alarm_on = true;
                app_.settings.save();
                field_ = Field::kNone;
                app_.sounds.stop();
                app_.sounds.play(Sound::kSaved);

                char when[24];
                snprintf(when, sizeof(when), "%02d:%02d Uhr", hour_, minute_);
                app_.toast(SYM_BELL " Wecker gestellt", when);
                break;
            }
        }
    }
}

void AlarmMode::draw(uint32_t now_ms) {
    Screen         &lcd = app_.screen;
    Digits         &digits = app_.digits;
    Ring           &ring = app_.ring;
    const Settings &cfg = app_.settings.get();

    const bool editing = field_ != Field::kNone;
    const int  h = editing ? hour_ : cfg.alarm_hour;
    const int  m = editing ? minute_ : cfg.alarm_minute;

    if (field_ == Field::kTone) {
        lcd.line(0, "Weckton: drehen");
        lcd.line(1, Sounds::ringtone_name(tone_));
    } else if (editing) {
        lcd.line(0, "Wecker stellen");
        lcd.linef(1, "%s    %02d:%02d", field_ == Field::kHour ? "Stunde:" : "Minute:", h, m);
        lcd.cursor(field_ == Field::kHour ? 12 : 15, 1);
    } else {
        lcd.linef(0, "Wecker     %02d:%02d", h, m);
        if (!cfg.alarm_on) {
            lcd.line(1, "aus  (Knopf=an)");
        } else if ((now_ms / 3000) % 3 == 2) {
            lcd.linef(1, "Ton: %s", Sounds::ringtone_name(cfg.alarm_tone));
        } else if (app_.time.valid()) {
            // How long until it next goes off: today if that is still ahead,
            // otherwise tomorrow.
            const LocalTime t = app_.time.local_now();
            int             minutes = (h * 60 + m) - (t.hour * 60 + t.minute);
            if (minutes <= 0) minutes += 24 * 60;
            char until[24];
            App::format_until(until, sizeof(until), static_cast<uint32_t>(minutes) * 60u);
            lcd.linef(1, "an, in %s", until);
        } else {
            lcd.line(1, "an");
        }
    }

    digits.colour(editing || cfg.alarm_on ? kAlarmOn : kAlarmOff);
    digits.clock(h, m, true);

    // A twelve-hour dial: the alarm as a bright amber mark, the present hour
    // as a dim blue one, so the gap between them is the sleep that is left.
    ring.clear();
    for (int q = 0; q < 4; q++) ring.add(q * 6, {0.0f, 0.04f, 0.18f});
    if (app_.time.valid()) {
        const LocalTime t = app_.time.local_now();
        ring.dot((static_cast<float>(t.hour % 12) + static_cast<float>(t.minute) / 60.0f) * 2.0f,
                 {0.0f, 0.22f, 0.50f});
    }
    const float level = cfg.alarm_on || editing ? 1.0f : 0.35f;
    ring.dot((static_cast<float>(h % 12) + static_cast<float>(m) / 60.0f) * 2.0f,
             Rgb{1.0f, 0.40f, 0.0f}.scaled(level));
}

}  // namespace app
