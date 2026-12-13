#include "app/sounds.hpp"

#include <cmath>

namespace app {
namespace {

using Note = drivers::Buzzer::Note;

// Equal-tempered pitches, sixth to eighth octave. The buzzer is loudest from
// B6 to F7; notes outside that are quieter, which the melodies use on purpose.
constexpr uint16_t G5 = 784;
constexpr uint16_t C6 = 1047, Cs6 = 1109, D6 = 1175, Ds6 = 1245, E6 = 1319, F6 = 1397, Fs6 = 1480, G6 = 1568;
constexpr uint16_t Gs6 = 1661, A6 = 1760, As6 = 1865, B6 = 1976;
constexpr uint16_t C7 = 2093, Cs7 = 2217, D7 = 2349, Ds7 = 2489, E7 = 2637, F7 = 2794, Fs7 = 2960;
constexpr uint16_t G7 = 3136, Gs7 = 3322, A7 = 3520;
constexpr uint16_t C8 = 4186;

// How loud each master setting is. The buzzer's loudness follows the width of
// the drive pulse, and not in a straight line: these three come out roughly
// evenly spaced to the ear.
constexpr float kMaster[4] = {0.0f, 0.07f, 0.24f, 0.85f};

// --- the melodies ------------------------------------------------------------
// {pitch, milliseconds} or {pitch, milliseconds, slide-to}. Pitch 0 is a rest.

constexpr Note kStartup[] = {
    {E6, 200, E7}, {0, 40}, {C7, 80}, {E7, 80}, {G7, 80}, {C8, 220},
};
constexpr Note kSelect[] = {{C7, 35}, {G7, 55}};
constexpr Note kBack[] = {{G7, 35}, {C7, 55}};
constexpr Note kError[] = {{1500, 170, 900}, {0, 40}, {1100, 140}};
constexpr Note kMode[] = {{E7, 30}};
constexpr Note kSaved[] = {{C7, 60}, {E7, 60}, {G7, 130}};
constexpr Note kTime[] = {{E7, 80}, {G7, 80}, {C8, 170}};

constexpr Note kWifiOk[] = {{A6, 70}, {C7, 70}, {E7, 70}, {A7, 190}};
constexpr Note kWifiFail[] = {{E7, 100}, {C7, 100}, {A6, 240, 1300}};

// Ten minutes out: a rising sweep and three pings, like something arriving.
constexpr Note kIssSoon[] = {
    {G6, 260, G7}, {0, 60}, {G7, 90}, {0, 50}, {G7, 90}, {0, 50}, {C8, 230},
};
constexpr Note kIssBeep[] = {{C7, 70}};
constexpr Note kIssBeepHigh[] = {{G7, 100}};

// The one that has to carry from another room: three whoops through the
// buzzer's resonance, then the two-tone siren that sits right on top of it.
constexpr Note kIssAlarm[] = {
    {1500, 320, 3000}, {0, 60}, {1500, 320, 3000}, {0, 60}, {1500, 320, 3000}, {0, 90},
    {C7, 150}, {E7, 150}, {C7, 150}, {E7, 150}, {C7, 150}, {E7, 150}, {G7, 420},
};
constexpr Note kIssBye[] = {{3000, 360, 1500}, {0, 80}, {E7, 90}, {C7, 240}};

// One bar of an alarm clock. The alarm repeats it for as long as it rings.
constexpr Note kAlarmClock[] = {
    {D7, 110}, {0, 70}, {D7, 110}, {0, 70}, {D7, 110}, {0, 70}, {D7, 110}, {0, 420},
};
constexpr Note kAlarmOff[] = {{G7, 60}, {E7, 60}, {C7, 150}};

constexpr Note kGameStart[] = {{C7, 80}, {0, 40}, {C7, 80}, {0, 40}, {G7, 240}};
constexpr Note kGameMiss[] = {{1400, 280, 700}};
constexpr Note kGameOver[] = {{E7, 140}, {D7, 140}, {C7, 140}, {B6, 520, 900}};
constexpr Note kGameRecord[] = {
    {C7, 100}, {E7, 100}, {G7, 100}, {C8, 230}, {0, 60}, {G7, 100}, {C8, 320},
    {G7, 60},  {C8, 60},  {G7, 60},  {C8, 60},  {G7, 60}, {C8, 260},
};

// A falling three-note chime, twice: polite, but not ignorable.
constexpr Note kCo2Warn[] = {
    {F7, 160}, {D7, 160}, {B6, 340}, {0, 220}, {F7, 160}, {D7, 160}, {B6, 340},
};

constexpr Note kPupsBeep[] = {{A6, 120}};
constexpr Note kPupsGo[] = {{E7, 360}};
constexpr Note kPupsNothing[] = {{B6, 180}, {A6, 460, 1250}};
constexpr Note kPupsSmall[] = {{C7, 100}, {E7, 180}};
constexpr Note kPupsGood[] = {
    {A6, 120}, {C7, 120}, {E7, 120}, {F7, 240}, {0, 60}, {E7, 120}, {F7, 400},
};
constexpr Note kPupsBig[] = {
    {1200, 250, 3000}, {0, 50}, {1200, 250, 3000}, {0, 70},
    {A6, 110}, {C7, 110}, {E7, 110}, {G7, 260}, {0, 60}, {E7, 110}, {G7, 440},
};
constexpr Note kPupsRecord[] = {
    {2000, 180, 3200}, {3200, 180, 2000}, {2000, 180, 3200}, {3200, 180, 2000},
    {2000, 180, 3200}, {3200, 180, 2000}, {0, 60},
    {C7, 100}, {E7, 100}, {G7, 100}, {C8, 520},
};

// Dead on twelve o'clock: a quick sparkle up to the top and a ring off the
// end, so a bullseye sounds like nothing else in the game.
constexpr Note kGamePerfect[] = {
    {C7, 30}, {E7, 30}, {G7, 30}, {C8, 40}, {G7, 30}, {C8, 170, 4800},
};

// The kitchen timer: three pings and a high one, again until somebody comes.
constexpr Note kTimerDone[] = {
    {G7, 90}, {0, 60}, {G7, 90}, {0, 60}, {G7, 90}, {0, 60}, {C8, 280}, {0, 520},
};

// Gas: a fast two-way siren, unlike either the ISS or the alarm clock, then
// two short blasts.
constexpr Note kGasAlarm[] = {
    {1900, 220, 3000}, {3000, 220, 1900}, {1900, 220, 3000}, {3000, 220, 1900},
    {0, 120}, {E7, 120}, {0, 60}, {E7, 120}, {0, 420},
};

// The disco's next show: a zap.
constexpr Note kDiscoNext[] = {{4200, 130, 1200}};

// RECHNEN. Right is a quick climb to the top; wrong is a soft "uh-oh", well
// short of the game's miss, because a five-year-old who has counted wrong is
// still counting. The end of a round is a little fanfare.
constexpr Note kMathRight[] = {{C7, 70}, {E7, 70}, {G7, 70}, {C8, 240}};
constexpr Note kMathWrong[] = {{E7, 130}, {0, 50}, {B6, 260}};
constexpr Note kMathDone[] = {
    {C7, 120}, {0, 30}, {C7, 120}, {0, 30}, {C7, 120}, {0, 30}, {F7, 420},
    {0, 60},   {E7, 140}, {F7, 600},
};

// The drummer's answer to a joke: two thumps, sliding down where this buzzer
// is quiet, and a cymbal hiss up where it is thin.
constexpr Note kJokeDrum[] = {
    {1300, 70, 800}, {0, 110}, {1500, 70, 900}, {0, 150}, {5200, 520, 3800},
};

// --- the alarm clock's ringtones -------------------------------------------------
// The folk songs are old enough to belong to everybody. Pitches sit an octave
// above where they are usually sung, which is where this buzzer is loud.

// A little robot, chattering and whistling to itself.
constexpr Note kToneRobot[] = {
    {2400, 70, 3600}, {3600, 60, 2200}, {0, 40},
    {3000, 45}, {2200, 45}, {3000, 45}, {2200, 45}, {0, 90},
    {1800, 260, 3800}, {0, 70},
    {3200, 90, 2600}, {2600, 90, 3400}, {0, 120},
    {2800, 40}, {3400, 40}, {2800, 40}, {3400, 40}, {2800, 40}, {0, 110},
    {3900, 220, 1700}, {0, 60}, {2100, 60}, {2600, 60}, {0, 520},
};

// A submarine's dive klaxon, three times: aah-OO-gah.
constexpr Note kToneSubmarine[] = {
    {900, 110, 1900}, {1900, 420, 1750}, {1750, 130, 950}, {0, 260},
    {900, 110, 1900}, {1900, 420, 1750}, {1750, 130, 950}, {0, 260},
    {900, 110, 1900}, {1900, 420, 1750}, {1750, 130, 950}, {0, 900},
};

// "Alle meine Entchen".
constexpr uint16_t kDuckQ = 260;
constexpr Note kToneDucklings[] = {
    {C7, kDuckQ}, {D7, kDuckQ}, {E7, kDuckQ}, {F7, kDuckQ}, {G7, 2 * kDuckQ}, {G7, 2 * kDuckQ},
    {A7, kDuckQ}, {A7, kDuckQ}, {A7, kDuckQ}, {A7, kDuckQ}, {G7, 4 * kDuckQ},
    {A7, kDuckQ}, {A7, kDuckQ}, {A7, kDuckQ}, {A7, kDuckQ}, {G7, 4 * kDuckQ},
    {F7, kDuckQ}, {F7, kDuckQ}, {F7, kDuckQ}, {F7, kDuckQ}, {E7, 2 * kDuckQ}, {E7, 2 * kDuckQ},
    {D7, kDuckQ}, {D7, kDuckQ}, {D7, kDuckQ}, {D7, kDuckQ}, {C7, 4 * kDuckQ},
    {0, 2 * kDuckQ},
};

// Beethoven's "Ode an die Freude".
constexpr uint16_t kJoyQ = 300;
constexpr Note kToneJoy[] = {
    {E7, kJoyQ}, {E7, kJoyQ}, {F7, kJoyQ}, {G7, kJoyQ},
    {G7, kJoyQ}, {F7, kJoyQ}, {E7, kJoyQ}, {D7, kJoyQ},
    {C7, kJoyQ}, {C7, kJoyQ}, {D7, kJoyQ}, {E7, kJoyQ},
    {E7, kJoyQ * 3 / 2}, {D7, kJoyQ / 2}, {D7, 2 * kJoyQ},
    {E7, kJoyQ}, {E7, kJoyQ}, {F7, kJoyQ}, {G7, kJoyQ},
    {G7, kJoyQ}, {F7, kJoyQ}, {E7, kJoyQ}, {D7, kJoyQ},
    {C7, kJoyQ}, {C7, kJoyQ}, {D7, kJoyQ}, {E7, kJoyQ},
    {D7, kJoyQ * 3 / 2}, {C7, kJoyQ / 2}, {C7, 2 * kJoyQ},
    {0, 2 * kJoyQ},
};

// The opening of Grieg's "Morgenstimmung", which was written for a sunrise.
constexpr uint16_t kMornE = 200;
constexpr Note kToneMorning[] = {
    {G7, kMornE}, {E7, kMornE}, {D7, kMornE}, {C7, kMornE}, {D7, kMornE}, {E7, kMornE},
    {G7, kMornE}, {E7, kMornE}, {D7, kMornE}, {C7, kMornE}, {D7, kMornE}, {E7, kMornE},
    {G7, 5 * kMornE}, {0, 4 * kMornE},
};

// A cuckoo clock.
constexpr Note kToneCuckoo[] = {
    {G7, 220}, {E7, 380}, {0, 260}, {G7, 220}, {E7, 380}, {0, 260},
    {G7, 220}, {E7, 380}, {0, 900},
};

// Birds at dawn.
constexpr Note kToneBirds[] = {
    {3000, 50, 4000}, {0, 30}, {3200, 50, 4200}, {0, 220},
    {2600, 80, 3600}, {3600, 40, 2800}, {0, 160},
    {3400, 30}, {3800, 30}, {3400, 30}, {3800, 30}, {3400, 30}, {3800, 30}, {0, 300},
    {2800, 120, 4000}, {0, 90}, {4000, 60, 3000}, {0, 600},
};

// A countdown and a launch.
constexpr Note kToneRocket[] = {
    {C7, 120}, {0, 380}, {C7, 120}, {0, 380}, {C7, 120}, {0, 380},
    {G7, 120}, {0, 380}, {G7, 120}, {0, 380},
    {900, 1600, 4200}, {4200, 500, 3800}, {0, 120}, {3000, 80}, {0, 900},
};

// "Hänschen klein".
constexpr uint16_t kHansE = 220;
constexpr Note kToneHans[] = {
    {G7, kHansE}, {E7, kHansE}, {E7, 2 * kHansE}, {F7, kHansE}, {D7, kHansE}, {D7, 2 * kHansE},
    {C7, kHansE}, {D7, kHansE}, {E7, kHansE}, {F7, kHansE}, {G7, kHansE}, {G7, kHansE},
    {G7, 2 * kHansE},
    {G7, kHansE}, {E7, kHansE}, {E7, 2 * kHansE}, {F7, kHansE}, {D7, kHansE}, {D7, 2 * kHansE},
    {C7, kHansE}, {E7, kHansE}, {G7, kHansE}, {G7, kHansE}, {C7, 4 * kHansE},
    {0, 4 * kHansE},
};

// A dark march for a villain, in G minor at a slow stomp. Written for this
// box rather than borrowed: the film themes it brings to mind are still
// somebody's copyright.
constexpr uint16_t kLordQ = 420;
constexpr Note kToneDarkLord[] = {
    {G6, kLordQ}, {D7, kLordQ}, {As6, kLordQ / 2}, {A6, kLordQ / 2}, {G6, kLordQ},
    {Fs6, kLordQ}, {A6, kLordQ / 2}, {C7, kLordQ / 2}, {D7, 2 * kLordQ},
    {Ds7, kLordQ}, {D7, kLordQ / 2}, {C7, kLordQ / 2}, {As6, kLordQ}, {A6, kLordQ},
    {G6, kLordQ * 3 / 2}, {D6, kLordQ / 2}, {G6, 2 * kLordQ},
    {1400, 500, 800}, {0, kLordQ},
};

// "Bruder Jakob, schläfst du noch?" — made for waking somebody up.
constexpr uint16_t kJakobQ = 300;
constexpr Note kToneJakob[] = {
    {C7, kJakobQ}, {D7, kJakobQ}, {E7, kJakobQ}, {C7, kJakobQ},
    {C7, kJakobQ}, {D7, kJakobQ}, {E7, kJakobQ}, {C7, kJakobQ},
    {E7, kJakobQ}, {F7, kJakobQ}, {G7, 2 * kJakobQ},
    {E7, kJakobQ}, {F7, kJakobQ}, {G7, 2 * kJakobQ},
    {G7, kJakobQ / 2}, {A7, kJakobQ / 2}, {G7, kJakobQ / 2}, {F7, kJakobQ / 2}, {E7, kJakobQ}, {C7, kJakobQ},
    {G7, kJakobQ / 2}, {A7, kJakobQ / 2}, {G7, kJakobQ / 2}, {F7, kJakobQ / 2}, {E7, kJakobQ}, {C7, kJakobQ},
    {C7, kJakobQ}, {G6, kJakobQ}, {C7, 2 * kJakobQ},
    {C7, kJakobQ}, {G6, kJakobQ}, {C7, 2 * kJakobQ},
    {0, 2 * kJakobQ},
};

// "Happy Birthday", whose copyright ran out in 2016 in the US and in 2017 in
// Europe. This box is a birthday present.
constexpr uint16_t kBdayQ = 320;
constexpr Note kToneBirthday[] = {
    {G6, kBdayQ * 3 / 4}, {G6, kBdayQ / 4}, {A6, kBdayQ}, {G6, kBdayQ}, {C7, kBdayQ}, {B6, 2 * kBdayQ},
    {G6, kBdayQ * 3 / 4}, {G6, kBdayQ / 4}, {A6, kBdayQ}, {G6, kBdayQ}, {D7, kBdayQ}, {C7, 2 * kBdayQ},
    {G6, kBdayQ * 3 / 4}, {G6, kBdayQ / 4}, {G7, kBdayQ}, {E7, kBdayQ}, {C7, kBdayQ}, {B6, kBdayQ},
    {A6, 2 * kBdayQ},
    {F7, kBdayQ * 3 / 4}, {F7, kBdayQ / 4}, {E7, kBdayQ}, {C7, kBdayQ}, {D7, kBdayQ}, {C7, 2 * kBdayQ},
    {0, 2 * kBdayQ},
};

// Grieg's "In der Halle des Bergkönigs": creeping in, then once more faster.
constexpr uint16_t kHallE = 180, kHallF = 115;
constexpr Note kToneMountain[] = {
    {A6, kHallE}, {B6, kHallE}, {C7, kHallE}, {D7, kHallE}, {E7, kHallE}, {C7, kHallE}, {E7, 2 * kHallE},
    {Ds7, kHallE}, {B6, kHallE}, {Ds7, 2 * kHallE}, {D7, kHallE}, {As6, kHallE}, {D7, 2 * kHallE},
    {A6, kHallE}, {B6, kHallE}, {C7, kHallE}, {D7, kHallE}, {E7, kHallE}, {C7, kHallE}, {E7, kHallE},
    {A7, kHallE}, {G7, kHallE}, {E7, kHallE}, {C7, kHallE}, {E7, kHallE}, {G7, 4 * kHallE},
    {A6, kHallF}, {B6, kHallF}, {C7, kHallF}, {D7, kHallF}, {E7, kHallF}, {C7, kHallF}, {E7, 2 * kHallF},
    {Ds7, kHallF}, {B6, kHallF}, {Ds7, 2 * kHallF}, {D7, kHallF}, {As6, kHallF}, {D7, 2 * kHallF},
    {A6, kHallF}, {B6, kHallF}, {C7, kHallF}, {D7, kHallF}, {E7, kHallF}, {C7, kHallF}, {E7, kHallF},
    {A7, kHallF}, {G7, kHallF}, {E7, kHallF}, {C7, kHallF}, {E7, kHallF}, {G7, 4 * kHallF},
    {0, 4 * kHallE},
};

// Beethoven's "Für Elise", the part everybody knows.
constexpr uint16_t kEliseS = 150;
constexpr Note kToneElise[] = {
    {E7, kEliseS}, {Ds7, kEliseS}, {E7, kEliseS}, {Ds7, kEliseS}, {E7, kEliseS}, {B6, kEliseS},
    {D7, kEliseS}, {C7, kEliseS}, {A6, 2 * kEliseS}, {0, kEliseS},
    {C6, kEliseS}, {E6, kEliseS}, {A6, kEliseS}, {B6, 2 * kEliseS}, {0, kEliseS},
    {E6, kEliseS}, {Gs6, kEliseS}, {B6, kEliseS}, {C7, 2 * kEliseS}, {0, kEliseS},
    {E6, kEliseS}, {E7, kEliseS}, {Ds7, kEliseS}, {E7, kEliseS}, {Ds7, kEliseS}, {E7, kEliseS},
    {B6, kEliseS}, {D7, kEliseS}, {C7, kEliseS}, {A6, 2 * kEliseS}, {0, kEliseS},
    {C6, kEliseS}, {E6, kEliseS}, {A6, kEliseS}, {B6, 2 * kEliseS}, {0, kEliseS},
    {E6, kEliseS}, {C7, kEliseS}, {B6, kEliseS}, {A6, 4 * kEliseS},
    {0, 4 * kEliseS},
};

// "Funkel, funkel, kleiner Stern".
constexpr uint16_t kStarQ = 300;
constexpr Note kToneStar[] = {
    {C7, kStarQ}, {C7, kStarQ}, {G7, kStarQ}, {G7, kStarQ}, {A7, kStarQ}, {A7, kStarQ}, {G7, 2 * kStarQ},
    {F7, kStarQ}, {F7, kStarQ}, {E7, kStarQ}, {E7, kStarQ}, {D7, kStarQ}, {D7, kStarQ}, {C7, 2 * kStarQ},
    {G7, kStarQ}, {G7, kStarQ}, {F7, kStarQ}, {F7, kStarQ}, {E7, kStarQ}, {E7, kStarQ}, {D7, 2 * kStarQ},
    {G7, kStarQ}, {G7, kStarQ}, {F7, kStarQ}, {F7, kStarQ}, {E7, kStarQ}, {E7, kStarQ}, {D7, 2 * kStarQ},
    {C7, kStarQ}, {C7, kStarQ}, {G7, kStarQ}, {G7, kStarQ}, {A7, kStarQ}, {A7, kStarQ}, {G7, 2 * kStarQ},
    {F7, kStarQ}, {F7, kStarQ}, {E7, kStarQ}, {E7, kStarQ}, {D7, kStarQ}, {D7, kStarQ}, {C7, 2 * kStarQ},
    {0, 2 * kStarQ},
};

// "Korobeiniki", a Russian folk song from the 1860s — the tune of the
// falling-blocks game.
constexpr uint16_t kKoroE = 150;
constexpr Note kToneKorobeiniki[] = {
    {E7, 2 * kKoroE}, {B6, kKoroE}, {C7, kKoroE}, {D7, 2 * kKoroE}, {C7, kKoroE}, {B6, kKoroE},
    {A6, 2 * kKoroE}, {A6, kKoroE}, {C7, kKoroE}, {E7, 2 * kKoroE}, {D7, kKoroE}, {C7, kKoroE},
    {B6, 3 * kKoroE}, {C7, kKoroE}, {D7, 2 * kKoroE}, {E7, 2 * kKoroE},
    {C7, 2 * kKoroE}, {A6, 2 * kKoroE}, {A6, 4 * kKoroE},
    {D7, 3 * kKoroE}, {F7, kKoroE}, {A7, 2 * kKoroE}, {G7, kKoroE}, {F7, kKoroE},
    {E7, 3 * kKoroE}, {C7, kKoroE}, {E7, 2 * kKoroE}, {D7, kKoroE}, {C7, kKoroE},
    {B6, 2 * kKoroE}, {B6, kKoroE}, {C7, kKoroE}, {D7, 2 * kKoroE}, {E7, 2 * kKoroE},
    {C7, 2 * kKoroE}, {A6, 2 * kKoroE}, {A6, 4 * kKoroE},
    {0, 4 * kKoroE},
};

// Lift-off into space: a whoosh, a fanfare, and a beep from orbit.
constexpr Note kToneSpace[] = {
    {1000, 700, 3500}, {0, 120},
    {C7, 140}, {G7, 140}, {C8, 420}, {0, 80},
    {A7, 140}, {F7, 140}, {A7, 140}, {C8, 420}, {0, 80},
    {G7, 140}, {E7, 140}, {C7, 140}, {G7, 600}, {0, 100},
    {3800, 400, 1200}, {0, 600},
};

// A bright little tune for getting up to.
constexpr Note kToneMorningSong[] = {
    {C7, 150}, {E7, 150}, {G7, 150}, {C8, 300}, {G7, 150}, {C8, 450}, {0, 120},
    {A7, 150}, {F7, 150}, {A7, 150}, {C8, 300}, {A7, 150}, {G7, 450}, {0, 120},
    {F7, 150}, {E7, 150}, {D7, 150}, {G7, 300}, {B6, 150}, {C7, 600}, {0, 500},
};

// --- famous tunes, all old enough to be everybody's ---------------------------------
// Some sit a few notes higher than they were written, where this buzzer is
// loud; nobody whistling along will notice.

// The sunrise from Richard Strauss's "Also sprach Zarathustra" (1896), which
// a film took to space: three notes climbing out of nothing, the timpani
// answering, then the same again with the last two the other way round.
constexpr Note kToneZarathustra[] = {
    {C6, 700}, {G6, 700}, {C7, 1000}, {E7, 260}, {Ds7, 1400}, {0, 220},
    {C6, 110}, {0, 70}, {G5, 110}, {0, 70}, {C6, 110}, {0, 70}, {G5, 110}, {0, 70},
    {C6, 110}, {0, 70}, {G5, 110}, {0, 70}, {C6, 110}, {0, 70}, {G5, 110}, {0, 70},
    {C6, 260}, {0, 500},
    {C6, 700}, {G6, 700}, {C7, 1000}, {Ds7, 260}, {E7, 1400}, {0, 220},
    {C6, 110}, {0, 70}, {G5, 110}, {0, 70}, {C6, 110}, {0, 70}, {G5, 110}, {0, 70},
    {C6, 110}, {0, 70}, {G5, 110}, {0, 70}, {C6, 110}, {0, 70}, {G5, 110}, {0, 70},
    {C6, 260}, {0, 900},
};

// The opening of Bach's Toccata in d minor, the organ piece of every haunted
// house: a flourish, a run down, then both again an octave lower.
constexpr Note kToneToccata[] = {
    {A7, 90}, {G7, 90}, {A7, 900}, {0, 350},
    {G7, 110}, {F7, 110}, {E7, 110}, {D7, 110}, {Cs7, 300}, {D7, 1100}, {0, 450},
    {A6, 90}, {G6, 90}, {A6, 900}, {0, 350},
    {E6, 140}, {F6, 140}, {Cs6, 300}, {D6, 1200}, {0, 900},
};

// Beethoven's Fifth: fate knocking at the door, twice, and then climbing.
constexpr uint16_t kFateE = 130;
constexpr Note kToneFate[] = {
    {B6, kFateE}, {B6, kFateE}, {B6, kFateE}, {G6, 8 * kFateE}, {0, 3 * kFateE},
    {A6, kFateE}, {A6, kFateE}, {A6, kFateE}, {Fs6, 10 * kFateE}, {0, 4 * kFateE},
    {B6, kFateE}, {B6, kFateE}, {B6, kFateE}, {G6, 2 * kFateE}, {0, kFateE},
    {C7, kFateE}, {C7, kFateE}, {C7, kFateE}, {B6, 2 * kFateE}, {0, kFateE},
    {G7, kFateE}, {G7, kFateE}, {G7, kFateE}, {E7, 8 * kFateE}, {0, 6 * kFateE},
};

// Scott Joplin's ragtime "The Entertainer" (1902).
constexpr uint16_t kRagS = 120;
constexpr Note kToneEntertainer[] = {
    {G6, kRagS}, {Gs6, kRagS}, {A6, kRagS}, {F7, 2 * kRagS}, {A6, kRagS}, {F7, 2 * kRagS},
    {A6, kRagS}, {F7, 6 * kRagS},
    {F7, kRagS}, {G7, kRagS}, {Gs7, kRagS}, {A7, kRagS}, {F7, kRagS}, {G7, kRagS}, {A7, 2 * kRagS},
    {E7, kRagS}, {G7, 2 * kRagS}, {F7, 6 * kRagS}, {0, 2 * kRagS},
    {G6, kRagS}, {Gs6, kRagS}, {A6, kRagS}, {F7, 2 * kRagS}, {A6, kRagS}, {F7, 2 * kRagS},
    {A6, kRagS}, {F7, 6 * kRagS},
    {D7, kRagS}, {C7, kRagS}, {B6, kRagS}, {D7, kRagS}, {F7, kRagS}, {A7, 2 * kRagS}, {G7, kRagS},
    {F7, kRagS}, {D7, kRagS}, {G7, 6 * kRagS}, {0, 2 * kRagS},
    {G6, kRagS}, {Gs6, kRagS}, {A6, kRagS}, {F7, 2 * kRagS}, {A6, kRagS}, {F7, 2 * kRagS},
    {A6, kRagS}, {F7, 6 * kRagS},
    {F7, kRagS}, {G7, kRagS}, {Gs7, kRagS}, {A7, kRagS}, {F7, kRagS}, {G7, kRagS}, {A7, 2 * kRagS},
    {E7, kRagS}, {G7, 2 * kRagS}, {F7, 6 * kRagS}, {0, 6 * kRagS},
};

// Offenbach's galop from "Orpheus in der Unterwelt" (1858): the Can-Can.
constexpr uint16_t kCanE = 165;
constexpr Note kToneCanCan[] = {
    {G6, 4 * kCanE},
    {A6, kCanE}, {C7, kCanE}, {B6, kCanE}, {A6, kCanE}, {D7, 2 * kCanE}, {D7, 2 * kCanE},
    {D7, kCanE}, {E7, kCanE}, {B6, kCanE}, {C7, kCanE}, {A6, 2 * kCanE}, {A6, 2 * kCanE},
    {A6, kCanE}, {C7, kCanE}, {B6, kCanE}, {A6, kCanE}, {G6, kCanE}, {G7, kCanE}, {Fs7, kCanE},
    {E7, kCanE}, {D7, kCanE}, {C7, kCanE}, {B6, kCanE}, {A6, kCanE},
    {G6, 4 * kCanE},
    {A6, kCanE}, {C7, kCanE}, {B6, kCanE}, {A6, kCanE}, {D7, 2 * kCanE}, {D7, 2 * kCanE},
    {D7, kCanE}, {E7, kCanE}, {B6, kCanE}, {C7, kCanE}, {A6, 2 * kCanE}, {A6, 2 * kCanE},
    {A6, kCanE}, {D7, kCanE}, {A6, kCanE}, {B6, kCanE}, {G6, 4 * kCanE}, {0, 4 * kCanE},
};

// "La Cucaracha", the Mexican folk song.
constexpr uint16_t kCucaE = 160;
constexpr Note kToneCucaracha[] = {
    {G6, kCucaE}, {G6, kCucaE}, {G6, kCucaE}, {C7, 3 * kCucaE}, {E7, 4 * kCucaE}, {0, kCucaE},
    {G6, kCucaE}, {G6, kCucaE}, {G6, kCucaE}, {C7, 3 * kCucaE}, {E7, 4 * kCucaE}, {0, 2 * kCucaE},
    {C7, 2 * kCucaE}, {C7, kCucaE}, {B6, kCucaE}, {B6, kCucaE}, {A6, kCucaE}, {A6, kCucaE},
    {G6, 5 * kCucaE}, {0, kCucaE},
    {G6, kCucaE}, {G6, kCucaE}, {G6, kCucaE}, {B6, 3 * kCucaE}, {D7, 4 * kCucaE}, {0, kCucaE},
    {G6, kCucaE}, {G6, kCucaE}, {G6, kCucaE}, {B6, 3 * kCucaE}, {D7, 4 * kCucaE}, {0, 2 * kCucaE},
    {G7, 2 * kCucaE}, {A7, kCucaE}, {G7, kCucaE}, {F7, kCucaE}, {E7, kCucaE}, {D7, kCucaE},
    {C7, 5 * kCucaE}, {0, 4 * kCucaE},
};

// "Jingle Bells" (1857).
constexpr uint16_t kJingleQ = 230;
constexpr Note kToneJingle[] = {
    {E7, kJingleQ}, {E7, kJingleQ}, {E7, 2 * kJingleQ},
    {E7, kJingleQ}, {E7, kJingleQ}, {E7, 2 * kJingleQ},
    {E7, kJingleQ}, {G7, kJingleQ}, {C7, kJingleQ * 3 / 2}, {D7, kJingleQ / 2}, {E7, 4 * kJingleQ},
    {F7, kJingleQ}, {F7, kJingleQ}, {F7, kJingleQ * 3 / 2}, {F7, kJingleQ / 2},
    {F7, kJingleQ}, {E7, kJingleQ}, {E7, kJingleQ}, {E7, kJingleQ / 2}, {E7, kJingleQ / 2},
    {E7, kJingleQ}, {D7, kJingleQ}, {D7, kJingleQ}, {E7, kJingleQ},
    {D7, 2 * kJingleQ}, {G7, 2 * kJingleQ},
    {E7, kJingleQ}, {E7, kJingleQ}, {E7, 2 * kJingleQ},
    {E7, kJingleQ}, {E7, kJingleQ}, {E7, 2 * kJingleQ},
    {E7, kJingleQ}, {G7, kJingleQ}, {C7, kJingleQ * 3 / 2}, {D7, kJingleQ / 2}, {E7, 4 * kJingleQ},
    {F7, kJingleQ}, {F7, kJingleQ}, {F7, kJingleQ * 3 / 2}, {F7, kJingleQ / 2},
    {F7, kJingleQ}, {E7, kJingleQ}, {E7, kJingleQ}, {E7, kJingleQ / 2}, {E7, kJingleQ / 2},
    {G7, kJingleQ}, {G7, kJingleQ}, {F7, kJingleQ}, {D7, kJingleQ},
    {C7, 4 * kJingleQ}, {0, 2 * kJingleQ},
};

// --- this box's own ------------------------------------------------------------------
// A tune that is still somebody's copyright can go in src/private_tunes.h, for
// one box's own use: a copy for yourself is allowed, publishing it is not, so
// that file is gitignored and this repository has none. It is read here,
// inside this namespace, so it can use Note and the pitch names above; it
// defines its melodies and PRIVATE_RINGTONES, their rows for the table below.
#if __has_include("private_tunes.h")
#include "private_tunes.h"
#endif
#ifndef PRIVATE_RINGTONES
#define PRIVATE_RINGTONES
#endif

// One minute before a pass: time to fetch everybody from the other rooms, so
// a march that carries and lasts — and is over before the last ten seconds'
// beeps. This box's own (PRIVATE_ISS_MINUTE in private_tunes.h) if it has
// one, otherwise the dark march written for it.
#ifndef PRIVATE_ISS_MINUTE
#define PRIVATE_ISS_MINUTE kToneDarkLord
#endif

// A new set of colours: three quick steps up.
constexpr Note kColour[] = {{C7, 35}, {E7, 35}, {G7, 70}};

// Lights out, and on again. Both are short and are played quietly: the first
// is most often heard in a bedroom at bedtime, and the second may be somebody
// looking at the time in the middle of the night.
constexpr Note kNight[] = {{G7, 130}, {E7, 130}, {C7, 300, 1500}};
constexpr Note kWake[] = {{C7, 90}, {E7, 90}, {G7, 170}};

struct Entry {
    const Note *notes;
    uint8_t     count;
    uint8_t     priority;    // 1 interface, 2 results and news, 3 alarms
    uint8_t     level_pct;   // relative loudness
    uint8_t     min_volume;  // master setting it is raised to if lower
    const char *name;
};

#define MELODY(m) m, static_cast<uint8_t>(sizeof(m) / sizeof(m[0]))

// In the order of the Sound enum.
constexpr Entry kTable[] = {
    {MELODY(kStartup), 2, 80, 0, "startup"},
    {MELODY(kSelect), 1, 70, 0, "select"},
    {MELODY(kBack), 1, 70, 0, "back"},
    {MELODY(kError), 1, 80, 0, "error"},
    {MELODY(kMode), 1, 55, 0, "mode"},
    {MELODY(kSaved), 1, 75, 0, "saved"},
    {MELODY(kTime), 1, 80, 0, "time"},
    {MELODY(kWifiOk), 2, 80, 0, "wifi-ok"},
    {MELODY(kWifiFail), 2, 80, 0, "wifi-fail"},
    {MELODY(kIssSoon), 3, 100, 0, "iss-soon"},
    {MELODY(PRIVATE_ISS_MINUTE), 3, 100, 2, "iss-minute"},
    {MELODY(kIssBeep), 2, 90, 0, "iss-beep"},
    {MELODY(kIssBeepHigh), 2, 100, 0, "iss-beep-high"},
    {MELODY(kIssAlarm), 3, 100, 0, "iss-alarm"},
    {MELODY(kIssBye), 2, 90, 0, "iss-bye"},
    {MELODY(kAlarmClock), 3, 100, 2, "alarm-clock"},
    {MELODY(kAlarmOff), 3, 80, 0, "alarm-off"},
    {MELODY(kGameStart), 2, 85, 0, "game-start"},
    {MELODY(kGameMiss), 2, 90, 0, "game-miss"},
    {MELODY(kGameOver), 2, 90, 0, "game-over"},
    {MELODY(kGameRecord), 2, 100, 0, "game-record"},
    {MELODY(kCo2Warn), 3, 90, 0, "co2-warn"},
    {MELODY(kPupsBeep), 2, 85, 0, "pups-beep"},
    {MELODY(kPupsGo), 2, 95, 0, "pups-go"},
    {MELODY(kPupsNothing), 2, 85, 0, "pups-nothing"},
    {MELODY(kPupsSmall), 2, 85, 0, "pups-small"},
    {MELODY(kPupsGood), 2, 95, 0, "pups-good"},
    {MELODY(kPupsBig), 2, 100, 0, "pups-big"},
    {MELODY(kPupsRecord), 2, 100, 0, "pups-record"},
    {MELODY(kColour), 1, 70, 0, "colour"},
    {MELODY(kNight), 2, 40, 0, "night"},
    {MELODY(kWake), 2, 40, 0, "wake"},
    {MELODY(kGamePerfect), 2, 100, 0, "game-perfect"},
    {MELODY(kTimerDone), 3, 100, 2, "timer-done"},
    {MELODY(kGasAlarm), 3, 100, 2, "gas-alarm"},
    {MELODY(kDiscoNext), 1, 70, 0, "disco-next"},
    {MELODY(kMathRight), 2, 85, 0, "math-right"},
    {MELODY(kMathWrong), 2, 60, 0, "math-wrong"},
    {MELODY(kMathDone), 2, 95, 0, "math-done"},
    {MELODY(kJokeDrum), 2, 100, 0, "joke-drum"},
};

struct Ringtone {
    const Note *notes;
    uint8_t     count;
    const char *name;  // sixteen columns at most, plain letters and ä ö ü
};

// Index 0 is the alarm the box always had, so a box that never chose one
// keeps it.
constexpr Ringtone kRingtones[] = {
    {MELODY(kAlarmClock), "Piep"},
    {MELODY(kToneRobot), "Roboter"},
    {MELODY(kToneSubmarine), "U-Boot"},
    {MELODY(kToneDucklings), "Entchen"},
    {MELODY(kToneJoy), "Freude"},
    {MELODY(kToneMorning), "Morgenstimmung"},
    {MELODY(kToneCuckoo), "Kuckuck"},
    {MELODY(kToneBirds), "Vögel"},
    {MELODY(kToneRocket), "Rakete"},
    {MELODY(kToneHans), "Hänschen klein"},
    // New ones go on the end, so that a ringtone already chosen keeps its number.
    {MELODY(kToneDarkLord), "Dunkler Lord"},
    {MELODY(kToneJakob), "Bruder Jakob"},
    {MELODY(kToneBirthday), "Geburtstag"},
    {MELODY(kToneMountain), "Bergkönig"},
    {MELODY(kToneElise), "Für Elise"},
    {MELODY(kToneStar), "Kleiner Stern"},
    {MELODY(kToneKorobeiniki), "Korobeiniki"},
    {MELODY(kToneSpace), "Weltraum"},
    {MELODY(kToneMorningSong), "Guten Morgen"},
    {MELODY(kToneZarathustra), "Zarathustra"},
    {MELODY(kToneToccata), "Toccata"},
    {MELODY(kToneFate), "Beethoven 5"},
    {MELODY(kToneEntertainer), "Entertainer"},
    {MELODY(kToneCanCan), "Can-Can"},
    {MELODY(kToneCucaracha), "Cucaracha"},
    {MELODY(kToneJingle), "Jingle Bells"},
    // Last, so that everybody's keep their numbers with or without them.
    PRIVATE_RINGTONES
};
constexpr int kRingtoneCount = sizeof(kRingtones) / sizeof(kRingtones[0]);

static_assert(sizeof(kTable) / sizeof(kTable[0]) == static_cast<size_t>(Sound::kCount),
              "one table row per Sound");

}  // namespace

const char *Sounds::name(Sound sound) {
    const auto i = static_cast<size_t>(sound);
    return i < static_cast<size_t>(Sound::kCount) ? kTable[i].name : "?";
}

void Sounds::set_volume(uint8_t level) { volume_ = level > 3 ? 3 : level; }

void Sounds::update() {
    buzzer_.update();
    if (!buzzer_.is_playing()) priority_ = 0;
}

void Sounds::start(const Note *notes, size_t count, float level, uint8_t priority,
                   uint8_t min_volume) {
    if (buzzer_.is_playing() && priority < priority_) return;

    const uint8_t effective = volume_ < min_volume ? min_volume : volume_;
    if (effective == 0) return;

    buzzer_.set_master_volume(kMaster[effective]);
    buzzer_.play(notes, count, level);
    priority_ = priority;
}

void Sounds::play(Sound sound) {
    const auto i = static_cast<size_t>(sound);
    if (i >= static_cast<size_t>(Sound::kCount)) return;
    const Entry &e = kTable[i];
    start(e.notes, e.count, static_cast<float>(e.level_pct) / 100.0f, e.priority, e.min_volume);
}

void Sounds::tick(int direction) {
    if (buzzer_.is_playing() && priority_ > 0) return;
    scratch_[0] = {static_cast<uint16_t>(direction >= 0 ? 2600 : 1900), 10, 0};
    start(scratch_, 1, 0.45f, 0);
}

void Sounds::game_hit(int level, bool perfect) {
    if (level < 0) level = 0;
    if (level > 14) level = 14;
    const float base = static_cast<float>(G6) * powf(2.0f, static_cast<float>(level) / 12.0f);
    scratch_[0] = {static_cast<uint16_t>(base), 45, 0};
    scratch_[1] = {static_cast<uint16_t>(base * 1.4983f), 75, 0};  // a fifth above
    scratch_[2] = {static_cast<uint16_t>(base * 2.0f), 120, 0};    // and the octave
    start(scratch_, perfect ? 3 : 2, 0.9f, 2);
}

void Sounds::geiger(int score) {
    // scratch_ may be what is playing right now; leave it alone if so.
    if (buzzer_.is_playing() && priority_ > 0) return;
    if (score < 0) score = 0;
    if (score > 99) score = 99;
    scratch_[0] = {static_cast<uint16_t>(1500 + 14 * score), 14, 0};
    start(scratch_, 1, 0.55f, 0);
}

void Sounds::beat(uint16_t freq_hz, uint16_t ms, uint16_t glide_to_hz, float level) {
    if (buzzer_.is_playing() && priority_ > 0) return;
    beat_[0] = {freq_hz, ms, glide_to_hz};
    start(beat_, 1, level, 0);
}

int Sounds::ringtone_count() { return kRingtoneCount; }

int Sounds::birthday_ringtone() {
    for (int i = 0; i < kRingtoneCount; i++) {
        if (kRingtones[i].notes == kToneBirthday) return i;
    }
    return 0;
}

const char *Sounds::ringtone_name(int index) {
    return kRingtones[((index % kRingtoneCount) + kRingtoneCount) % kRingtoneCount].name;
}

void Sounds::play_ringtone(int index) {
    const Ringtone &r = kRingtones[((index % kRingtoneCount) + kRingtoneCount) % kRingtoneCount];
    start(r.notes, r.count, 1.0f, 3, 2);
}

void Sounds::stop() {
    buzzer_.stop();
    priority_ = 0;
}

}  // namespace app
