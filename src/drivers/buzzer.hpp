// Magnetic buzzer, driven through an NPN transistor from a PWM pin.
//
// The part is a UDB-05B: 5 V, 30 mA, resonant at 2300 +/- 400 Hz. 30 mA is over
// the RP2040's 12 mA per-pin rating, so GP9 drives a 2N2222A base through 1k
// rather than the coil itself. That costs nothing here — a base is just another
// load to switch — and it runs the buzzer at the 5 V its output is rated at.
//
// The tone generation is lifted from the Buzzer project in ~/pico/Buzzer —
// picking a clock divider and wrap value that land on the requested frequency
// is the fiddly part and that code is proven.
//
// The sequencing is not. That version played melodies by sleeping between
// notes, which would freeze the ring mid-animation. Here a melody is a state
// machine advanced by update(), so the box keeps drawing while it sings — the
// ISS alarm in particular has to sound *while* the compass keeps updating.
//
// Melodies are static arrays rather than std::vector, so playing one costs no
// allocation.

#pragma once

#include <cstddef>
#include <cstdint>

#include "pico/stdlib.h"

namespace drivers {

class Buzzer {
public:
    struct Note {
        uint16_t freq_hz;      // 0 = rest
        uint16_t duration_ms;
        // If non-zero the pitch slides from freq_hz to here over the note, and
        // the note runs into the next without a gap. That is what turns a row
        // of beeps into a siren, a laser or a falling "aww". Left out of an
        // initialiser it is zero, so plain {freq, ms} notes still work.
        uint16_t glide_to_hz = 0;
    };

    explicit Buzzer(uint gpio);

    void init();

    // Call every time round the main loop.
    void update();

    bool is_playing() const { return melody_ != nullptr; }

    // Starts a melody, replacing anything already playing. The array must
    // outlive playback — use the static melodies below or a constexpr array.
    void play(const Note *melody, size_t length, float volume = 0.6f);

    void beep(uint16_t freq_hz = 2300, uint16_t duration_ms = 60, float volume = 0.6f);
    void stop();

    // Scales everything, 0 to 1 — the box's volume setting. Each sound keeps
    // its own relative level on top of this.
    void set_master_volume(float v);
    float master_volume() const { return master_; }

    // --- built-in melodies -------------------------------------------------
    static const Note *startup(size_t &length);
    static const Note *click(size_t &length);
    static const Note *iss_alert(size_t &length);   // urgent, for a pass
    static const Note *fanfare(size_t &length);     // a good score
    static const Note *raspberry(size_t &length);   // a bad one

private:
    void start_tone(uint32_t freq_hz);
    void stop_tone();
    void begin_note(size_t index);

    // A hardware timer that silences the note at its end even if update()
    // is late — the WiFi chip can hold the main loop up for seconds while it
    // looks for a network, and a click that started just before would
    // otherwise whistle on all that time.
    void        arm_silence(absolute_time_t at);
    void        disarm_silence();
    static int64_t on_silence(alarm_id_t id, void *self);
    alarm_id_t  silence_ = 0;

    uint  gpio_;
    uint  slice_ = 0;
    uint  channel_ = 0;
    float volume_ = 0.6f;
    float master_ = 1.0f;

    // The note in progress, for sliding its pitch as it plays.
    absolute_time_t note_start_{};
    absolute_time_t next_glide_{};
    uint32_t        sounding_us_ = 0;

    const Note *melody_ = nullptr;
    size_t      length_ = 0;
    size_t      index_ = 0;

    // Each note stops slightly before the next begins, so repeated notes are
    // heard as separate rather than one long tone.
    absolute_time_t tone_end_{};
    absolute_time_t note_end_{};
    bool            tone_on_ = false;

    // A one-shot beep is just a one-note melody, stored here so callers do not
    // have to keep an array alive.
    Note scratch_{0, 0, 0};
};

}  // namespace drivers
