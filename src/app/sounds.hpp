// Every noise the box makes, in one place.
//
// The buzzer driver plays a list of notes; this decides which list, how loud,
// and whether it is allowed to cut off what is already playing. That last
// part matters: turning the knob ticks, and a tick must never be able to
// silence the ISS alarm it happens to coincide with.
//
// The part is a magnetic buzzer that only really sings between about 1.9 and
// 2.8 kHz. The melodies stay near that band where they need to carry — the
// alarms most of all — and stray outside it only for effect, which is what
// the sliding notes are for: a sweep through resonance swells and fades by
// itself, and sounds much more like a spaceship than a row of beeps does.

#pragma once

#include <cstdint>

#include "drivers/buzzer.hpp"

namespace app {

enum class Sound : uint8_t {
    kStartup,
    kSelect,
    kBack,
    kError,
    kMode,
    kSaved,
    kTime,
    kWifiOk,
    kWifiFail,
    kIssSoon,     // ten minutes to go
    kIssMinute,   // one minute to go: a march, to fetch people from other rooms
    kIssBeep,     // each of the last ten seconds
    kIssBeepHigh, // the last three
    kIssAlarm,    // it is up: go outside
    kIssBye,
    kAlarmClock,
    kAlarmOff,
    kGameStart,
    kGameMiss,
    kGameOver,
    kGameRecord,
    kCo2Warn,
    kPupsBeep,
    kPupsGo,
    kPupsNothing,
    kPupsSmall,
    kPupsGood,
    kPupsBig,
    kPupsRecord,
    kColour,      // the clock changed its colours
    kNight,       // lights out
    kWake,        // and on again
    kGamePerfect, // a hit dead on twelve o'clock
    kTimerDone,   // the kitchen timer has run out
    kGasAlarm,    // the gas sensor has read high for minutes
    kDiscoNext,   // the disco moves on to its next show
    kMathRight,   // a sum answered right
    kMathWrong,   // ...or not, yet
    kMathDone,    // the end of a round of ten
    kJokeDrum,    // ba-dum-tss: the answer to a joke
    kCount,
};

class Sounds {
public:
    explicit Sounds(drivers::Buzzer &buzzer) : buzzer_(buzzer) {}

    // 0 off, 1 quiet, 2 medium, 3 loud. The alarm clock is the one sound that
    // ignores "off": a silent alarm is not an alarm.
    void set_volume(uint8_t level);

    // Call every time round the main loop.
    void update();

    // Plays a sound unless something more important is already playing.
    void play(Sound sound);

    // One detent of the knob: a higher tick clockwise, a lower one back.
    void tick(int direction);

    // A hit in the reaction game. Each level is a semitone higher than the
    // last, so a good run climbs audibly.
    void game_hit(int level, bool perfect);

    // The Pups-o-Meter's Geiger-counter click, pitched by the reading.
    void geiger(int score);

    // One note of the disco's beat. It is the least important sound there
    // is: it never interrupts anything, and anything interrupts it.
    void beat(uint16_t freq_hz, uint16_t ms, uint16_t glide_to_hz = 0, float level = 0.6f);

    // The alarm clock's ringtones. Played as an alarm: at least at medium
    // volume, and not to be talked over.
    void        play_ringtone(int index);
    static int  ringtone_count();
    static const char *ringtone_name(int index);  // for the LCD
    static int  birthday_ringtone();              // "Happy Birthday"'s number

    void stop();
    bool playing() const { return buzzer_.is_playing(); }

    // True only while an alarm-class sound is playing.
    bool alarm_playing() const { return buzzer_.is_playing() && priority_ >= 3; }

    static const char *name(Sound sound);

private:
    void start(const drivers::Buzzer::Note *notes, size_t count, float level, uint8_t priority,
               uint8_t min_volume = 0);

    drivers::Buzzer &buzzer_;
    uint8_t          volume_ = 2;
    uint8_t          priority_ = 0;

    // For sounds built at run time; must outlive their playback.
    drivers::Buzzer::Note scratch_[4] = {};
    drivers::Buzzer::Note beat_[1] = {};
};

}  // namespace app
