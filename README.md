# Die ISS-Box

A birthday present for a five-year-old: one box, thirteen modes, driven by a big arcade button
and a knob.

| Mode | NeoPixel ring (24 px) | NeoPixel 7-segment | LCD |
|---|---|---|---|
| **UHR** | one of seven faces, chosen with the knob: the clock's hands, a sundial, the Moon, the air, warmth and humidity, where the ISS is, or nothing (*Ring aus*) | `HH:MM`, hours and minutes in different colours, a dot stepping to and fro, one dot a second | date, and underneath what the ring shows, with a timer or "Bitte lüften!" in between |
| **ISS** | idle orbit, then a ten-minute fuse, then a compass on the station | countdown to the next visible pass | when, how bright, how high, from where to where |
| **HIMMEL** | tonight's Moon as it looks, or a 24-hour dial of day and night | days to full moon, or sunrise and sunset | the phase, or sunrise and sunset |
| **LUFT** | CO₂ as an arc in one colour: green, yellow by 800 ppm, orange by 1000, red from 1400 | ppm (or °C, or % humidity) | CO₂, temperature, humidity |
| **PUPS** | countdown, then a bar graph | score 0–99 | verdict |
| **SPIEL** | a light to hit as it passes twelve o'clock, a little faster with every hit | score, lives as dots | points, record |
| **RECHNEN** | while working it out, the number turned up as lights in front of a light going round; once answered, the sum as dots in colours, gently breathing | the answer, turned up on the knob | the sum, and a star for each one right |
| **WITZE** | a smiley that laughs at the answer | `HAHA` | the joke, then the answer |
| **DISCO** | ten light shows, each until the button moves on; the last never repeats | the same shows | the show's name |
| **WECKER** | alarm and present hour on a 12-hour dial | alarm time | on/off, how long until it rings, the ringtone |
| **TIMER** | the time left, as an arc that shrinks back to twelve | `MM:SS` left, or gone for the stopwatch | running, paused, ready |
| **SCHLAFLICHT** | a warm light that fills and empties, to breathe along with | — | a word to start with, then nothing |
| **EINSTELLUNGEN** | — | — | WiFi, location, time zone, sound, night clock, button lamp, how bright the clock's ring is (hell, gedämpft, schwach), ring orientation, clock, birthday |

**The ring in UHR** is chosen by pressing the knob, and the choice is remembered. *Uhr*: hour,
minute and second hands, twelve o'clock the darker mark; the LCD takes turns with the next pass,
the air and sunrise and sunset. *Sonnenuhr*: a 24-hour dial with noon at the top, day a warm glow
and night deep blue, sunrise and sunset in orange and the sun going round; the LCD says sunrise and
sunset and how long it stays light or dark ("Hell noch 2h05", "Nacht noch 9h30"). *Mond*: tonight's Moon, as in HIMMEL, with its phase and
the days to full moon. *Luft*: the CO₂ arc from LUFT, with "Luft prima" (under 600 ppm), "Luft gut", "Bald
lüften" (from 800) or "Bitte lüften!" (from 1000, where the Umweltbundesamt and ASR A3.6 say a
room should be aired) and the ppm. *Wärme*: temperature clockwise from twelve, a pixel a degree from 15 °C so
that 21 °C reaches three o'clock, blue when cold, green when right, orange and red when warm; and
humidity anticlockwise, half the ring 100 %, sand when dry, blue when fine, violet when damp; the
LCD says "21.3°C angenehm" and "45% Feuchte gut". *ISS*: a compass, north at twelve, with the
station on it wherever it is in the world, deep blue below the horizon and whiter the higher it is;
the LCD says where it is flying over, how far away it is and when it can next be seen. *Ring aus*:
the ring stays dark, and the LCD says what it says under the clock's hands.

**Turn the knob** to move between modes. **Press it** to go into what a mode has underneath — the
list of passes, the alarm time, the settings menu, the next face of the clock's ring — and **hold it** to go back. The **big button**
does each mode's one obvious thing: start the game, measure the pups, switch the alarm on. In UHR
it changes the clock's colours — twenty-one sets, twelve still and nine that move, the last ten
from the seven-segment clock that came before this box, among them waves, lava, a light sweeping
to and fro and *Farbuhr*, whose colour goes round the colour wheel once an hour with the minute
hand — and the choice is remembered. Its lamp breathes slowly to say "press me";
*Einstellungen → Knopflicht* makes it glow
steadily, breathe only while the box is being used (*bei Benutzung*: it goes out five minutes after
the last turn or press and comes back with the next) or stay off instead, though the game and
anything ringing still light it.

**At night**, from 23:00 to 06:00 or whatever hours are set under *Einstellungen → Nachtuhr*
(21 to 9, say), the box goes to a night clock once nobody has touched it for a minute: only the time, in red on the digits at the LEDs' lowest step (1 out of 255), with the colon
blinking once a second, and everything else off. There is no step between that and off; letting the
segments take turns goes dimmer but flickers, so it is only on the console (`nightdim`). Times of day on
the digits show no leading zeros at all: 9: 5, not 09:05. Touching anything brings it back
for a minute. *Nachtuhr* switches it off, too.

**Hold the big button for five seconds** and the lights go out altogether: ring, digits, LCD and the
button's own lamp, and the box goes back to UHR. In the dark a short press shows the time in the
same faint red for four seconds, the four dots under the digits counting them down, one going out
each second from the right; while the button is held the dots stay lit and the ring fills up in the
faintest red over the five seconds it takes to come back; holding the button for five seconds again brings the box back, and
so do ten hours. In the dark the box keeps the time and the passes but announces nothing; only the
alarm clock, the timer and the gas alarm still ring, and they turn the lights on as they do.

**The rest of what it does:** the reaction game gets four per cent faster with each hit, about
thirty hits up to its top speed, and a hit dead on twelve o'clock has a sound of its own. In DISCO
each show runs until the big button moves on to the next, and pressing the knob switches a beat on
the buzzer on or off; the last show, *Zufall*, makes up its own pictures and beat as it goes and is
never the same twice. The alarm clock has twenty-six ringtones, chosen by ear
after the time: a robot, a submarine's klaxon, a villain's march, Happy Birthday, Grieg's Mountain
King, Für Elise, Zarathustra's sunrise, Bach's Toccata, Beethoven's Fifth, The Entertainer, the
Can-Can, folk songs, birds and more — all either made up for the box or old enough to be
everybody's. On the birthday set under *Einstellungen → Geburtstag*, the alarm plays Happy Birthday
whatever was chosen, and the lights have a party until it is switched off. TIMER is a kitchen timer that
keeps running in the other modes and rings wherever the box is; set to 0:00 it is a stopwatch.
HIMMEL shows tonight's Moon on the ring the way it looks — lit on the right while it grows, on the
left as it wanes — with the days until it is full, and sunrise and sunset on a 24-hour dial; all of
it worked out on the box, with no network. SCHLAFLICHT is a light to fall asleep by: the ring fills
from the bottom and empties again, four seconds in and five out, dimming all the while, and after
5 to 30 minutes it has gone out and the box stays dark until the big button is pressed.

**RECHNEN** is sums, ten to a round: the LCD writes one down — "4 + 3 = ?", "3 mal 4 = ?",
"12 : 3 = ?" — and the knob turns the answer up on the digits. The big button (or the knob) says
"that's it". The ring gives nothing away while the sum is being worked out: a light goes round,
and in front of it one light for each step the knob has turned, in a colour that changes with every
step, so the number turned up can be counted; right, and the dots show why, in strong colours (orange, purple, turquoise, raspberry,
lime, sky blue, gold, magenta) that start somewhere new with each sum: the two numbers of a sum in
two colours, the added part breathing gently; what is left of a take-away steady and what was taken
away glowing faintly; the groups of a times or a share-out each in a colour of its own, with a slow
ripple running across them. Right the first time is a star, and the stars are saved: the LCD says how
many have been collected so far. Wrong once, it says "Zu viel!" or "Zu wenig!"; wrong twice, the
box counts the answer out on the dots itself. Either way the answer stays up until a press, so
there is time to look at it, and the next sum comes when whoever is playing is ready. Pressing the knob before a round chooses
one of seven levels: *Plus bis 10*, *Minus bis 10*, *Plus bis 20*, *Minus bis 20*, *Mal bis 20*,
*Geteilt bis 20*, and *Profi bis 20*, which mixes all four. Every sum a level has is as likely as
any other, and none comes twice in a round.

**WITZE** tells jokes and riddles in German, forty-eight of them: schoolyard classics (*Was ist
grün und klopft an die Tür?*), a few about space, and some riddles. The big button shows a
question, then its answer to a drummer's ba-dum-tss with the smiley on the ring shaking with
laughter, then the next joke. They come shuffled, all of them once before any comes again. A long
one moves up a line every few seconds, or a turn of the knob moves it.

**WiFi once a day, or off.** *Einstellungen → WLAN-Funk* steps through *an*, *1x am Tag* and
*aus*. Once a day, the radio sleeps; a minute after switching on, and then every night at four, it
wakes, joins the network, fetches the time and the ISS orbit data, and goes back to sleep as soon as it
has them, or after four minutes of trying. The sync waits until nobody has touched the box for two
minutes, because waking the radio holds the box up for most of a second. A failed day is tried again every hour, and meanwhile the
clock's bottom line says "WLAN: kein Sync" and why: "Netz nicht da", "Passwort falsch?", "kein
Empfang", "Zeitserver weg" or "ISS-Daten fehlen". *Einstellungen* wakes the radio only to find
or join a network; *Uhr stellen → aus dem Internet* runs the day's sync there and then. *Aus* switches the radio off altogether: it leaves the network
and sends nothing at all. Bluetooth is never on in the first place; the firmware does not include
it. The box carries on with its own clock chip and the orbit data it already has, which keeps the
passes right for a couple of weeks; after that the ISS screen and the clock say the data is old, and
a few minutes with the WiFi on fetches new. The Moon, sunrise and sunset are worked out on the box
and need no network ever. With the WiFi on, the clock sets itself from the internet every six hours, and
*Einstellungen → Uhr stellen* asks for the time there and then, or sets it by hand.

**A WiFi chip that stops answering.** With a weak signal the chip can stop answering for a while,
mostly just after it has lost the link. Every call the box makes into it gets two seconds, all its
commands together; one that runs out has the chip switched off and, two seconds later, on again
from cold, and the network joined again — after a minute if it happens again straight away, then
after five. Meanwhile the box carries on, and the WiFi shows as "kein Empfang". Before, such a chip
held the box up until the watchdog restarted it — seven times in seven minutes once, in December
2026. The chip took each of a join's dozen commands slowly enough to stay inside the driver's own
time limits, so the driver never said a word. The limit on the whole call is in
[`src/net/cyw43_box_config.h`](src/net/cyw43_box_config.h); `wifilimit 1` on the console makes
every call run out, to watch it happen, and `wifilimit 0` puts it back.

**Gas.** The gas sensor's heater is on all the time. Besides the Pups-o-Meter, the box watches its
reading against a reference that rises only over hours, and sounds an alarm if the reading has stood
at twice that for two minutes. It ignores the first ten minutes after switching on, while the sensor
settles, and can be switched off under *Einstellungen → Gasalarm*. **It is not a gas detector and
must not be relied on as one:** this sensor cannot tell one gas from another, nor measure how much
there is.

The ring is the centrepiece: 24 pixels divide 360° into exactly 15° each, so with a north arrow
marked on the case, the lit pixel genuinely points at the ISS. Colour carries elevation — deep blue
when it's on the far side of the planet, blazing white when it's overhead. Which physical pixel is
"up" and which way the ring counts are set once, under *Einstellungen → Ring ausrichten*.

**The ISS.** The box works the passes out itself, from the station's orbital elements, rather than
asking a web service: it needs the network only to fetch two lines of text about twice a day, there
is no account or API key, and it keeps predicting for a couple of weeks with no WiFi at all. A pass
is listed only if it can actually be *seen* — the station at least 10° up and in sunlight while the
sky is dark — and is rated one to five stars by brightness. The countdown runs to the next one;
picking one from the list asks to be called for that pass in particular.

Whatever mode the box is in, it interrupts itself for a pass: a chime ten minutes before; as the
last minute starts, a march, loud and long enough to fetch people from the next room, and over
before the beeps of the last ten seconds; an alarm as the station appears, and the compass until it
has gone. The march is the box's own dark one, unless `src/private_tunes.h` gives it another
(`PRIVATE_ISS_MINUTE`). It plays at volume 2 or louder, as the alarm clock does. By default all
this happens for passes between 07:00 and 21:00 and for any pass that was picked by hand;
*Einstellungen → ISS-Alarm* changes it. It also interrupts for the alarm clock.

Stale air makes no sound at all. Once the room's CO₂ passes 1000 ppm, the clock's ring fills with
red from six o'clock up both sides to twelve and drains again, three times in fifteen seconds, then
gives the face back; it comes again every quarter of an hour until the air is back under 800, and
the LCD says "Bitte lüften!" in between. It never covers the ISS — not its face, and not any face
while a pass is up — and a ring switched off (*Ring aus*) stays off.

The orbit maths lives in [`src/astro/`](src/astro/) and has no Pico in it, so it also runs on the
Mac: `./tests/astro_host/run.sh` checks it against three independent reference implementations
(satellite position, where to look, and the list of visible passes). Sunrise, sunset and the
Moon are checked by `./tests/sky_host/run.sh`, against the solstices in Bern and four eclipses. The
clock's colours are checked the same way, by `./tests/clock_themes_host/run.sh`: hours and minutes never the same
colour, twelve o'clock always the dark mark, nothing too dim to see and nothing over the current
budget. And `./tests/kids_host/run.sh` checks RECHNEN's sums — right, in range, every one as likely,
and all of them on the ring — and that every joke fits the LCD in characters it can show
(`-v` prints them as the LCD will).

## Datasheets

[`datasheets/`](datasheets/) holds the manufacturer PDF for every part, committed rather
than linked, with an index in [`datasheets/README.md`](datasheets/README.md).
`./datasheets/fetch.sh` re-downloads the ones that have a public URL.

## Wiring sheet

[`docs/wiring.pdf`](docs/wiring.pdf) is the printable build reference — pin map, net list, module
tables, schematics for the gas divider, buzzer driver and power inlet, plus the solder order.
[`docs/wiring.html`](docs/wiring.html) is its source; open it in any browser and print, or run
`./docs/build-wiring.sh` to re-render the PDF after an edit.

## Fabricated PCB

[`docs/pcb-assembly.md`](docs/pcb-assembly.md) is the current plan: a fabricated board with the
three sensors as **bare SMD parts** — MiCS-5524, SCD41-D-R2 and DS3231SN# soldered straight down,
with the support circuitry the breakouts used to provide drawn explicitly. The schematic in Fusion
matches it. The build described above is still the build until this one is finished.

A detour in between looked at the opposite approach — a bare PCB, no assembly service,
hand-soldered, with the three sensors staying as breakout boards on headers — and is recorded in
[`docs/pcb-tht-breakouts.md`](docs/pcb-tht-breakouts.md). It is superseded, and kept for its
account of what those breakouts were quietly providing.
[`docs/cost-comparison.md`](docs/cost-comparison.md) has the money behind both calls; the
assembly vendor is still open.

## Hardware

Raspberry Pi Pico WH (RP2040), C++17 on the Pico SDK. The "H" means headers are pre-soldered,
including the three debug pins — so a spare plain Pico can act as an SWD probe when needed.

| Function | GPIO | Pin |
|---|---|---|
| NeoPixel ring data | GP2 | 4 |
| I2C SDA / SCL (LCD + SCD40 + DS3231) | GP4 / GP5 | 6 / 7 |
| NeoPixel digits data | GP7 | 10 |
| Buzzer (via 2N2222A) | GP9 | 12 |
| DS3231 RTC `SQW` — 1 Hz tick | GP11 | 15 |
| Rotary encoder SW / CLK / DT | GP13 / GP14 / GP15 | 17 / 19 / 20 |
| Arcade button / lamp | GP19 / GP20 | 25 / 26 |
| PIR `REL` / `OEN` — motion out / enable | GP21 / GP22 | 27 / 29 |
| MiCS-5524 `A0` / `EN` | GP26 / GP27 | 31 / 32 |

The arcade lamp **is switched from the 5 V rail by `Q3`**, not driven from a GPIO. It is an
LED 5 V DC part with its own series resistor sized for 5 V, and the LED is blue — forward voltage
around 3.0–3.2 V. From a 3.3 V pin there is almost nothing left across that resistor and the lamp
is dim. GP20 drives `Q3`'s base through `R15`, in the same arrangement as the buzzer.

The **buzzer** works the same way. It is a magnetic transducer, not a piezo: 5 V rated, 30 mA,
resonant at 2300 ± 400 Hz. 30 mA is over the RP2040's 12 mA per-pin rating, so `Q1` switches it —
buzzer between the 5 V rail and the collector,
1 kΩ from GP9 to the base, emitter to ground. No code change; PWM drives a base perfectly well,
and it runs the buzzer at 5 V, where the datasheet's 83 dBA is measured.

Melodies live in A6–F7 (1760–2794 Hz), straddling resonance. Off resonance a magnetic buzzer is
quiet *and* current-hungry — its impedance is mostly inductive reactance, which falls with
frequency, so low notes draw more current to make less noise.

The **DS3231 RTC** (Adafruit 3013, address 0x68) is what the box actually keeps time by. NTP
cannot answer until WiFi associates — seconds of blank display on every power-up, and nothing at
all if the router is down — which is the wrong clock for a toy specified as instant-on and
yank-proof. The DS3231 answers immediately and holds the time on a CR1220 with the power off.
NTP still runs, but to discipline the RTC rather than to be the clock. Being a TCXO it holds
±2 ppm, roughly two minutes a year, so it stays right even if WiFi never works again.

Its `SQW` pin gives a 1 Hz square wave on GP11 for a hardware-exact seconds tick. It is open-drain,
so it needs a pull-up — the RP2040's internal one, no resistor. Strictly optional, wired anyway
because adding a wire to a closed box is much harder than fitting one now.

The gas sensor runs at 5 V and its `A0` reaches the 3.3 V ADC through a divider: 10 k from `A0`,
15.64 k (10 k + 4.7 k + 470 + 470 in series) to ground. Sized for the Raspberry Pi adapter's
5.1 V rather than a round 5.0 V — 3.111 V at nominal, 3.270 V at the +5% worst case, 94% of the
ADC range. A 100 nF cap from GP26 to AGND settles the sampling.

The 470 Ω resistors on each NeoPixel data line belong **close to the pixels**, not close to the
Pico: their job is limiting current into the first pixel's input protection diodes, so they have to
sit at the input they protect.

Pins are spread deliberately: the final build is hand-soldered onto Adafruit Perma-Proto boards
(half-size plus quarter-size), so unrelated signals get a free pin between them. Pins from the same
module stay adjacent, since they arrive as one bundle.

Peripherals: SCD40 CO2+temp+humidity (0x62) and/or SHT3x temp+humidity (0x44), DS3231 precision RTC (0x68),
DFRobot Gravity LCD1602 RGB (DFR0464), 24-pixel NeoPixel ring,
32-pixel NeoPixel seven-segment (4 digits x 8 pixels, own data line), MiCS-5524 gas sensor, rotary encoder, arcade button, buzzer.

**On the breadboard**, power comes through the Pico's own USB connector — a USB-C Raspberry Pi
supply with a USB-C-to-micro-USB cable. `VBUS` (pin 40) then distributes 5 V to the pixels, the gas
sensor and the buzzer.

**In the finished box** an Adafruit 4090 USB-C breakout gives the case a proper panel port, and it
feeds **`VSYS` (pin 39)** — not pin 40. The 5 V rail hangs off that same net:

```
USB-C breakout VBUS ──┬──► VSYS (pin 39)
                      └──► 5 V rail (pixels, gas sensor, buzzer)
```

**`VSYS` is the entry point precisely because it is not `VBUS`.** Pin 40 is the same copper as the
Pico's own micro-USB 5 V, so feeding it from the panel would wire two supplies straight together
whenever a USB cable is also plugged in. `VSYS` accepts 1.8–5.5 V and the Pico's own `VBUS` reaches
it through an internal Schottky, so whichever source is higher wins and neither back-feeds the
other. **Pin 40 stays unconnected.**

**The 1N5817 that used to sit in this path is gone.** It was an external copy of the Schottky the
Pico already has between `VBUS` and `VSYS`; feeding `VSYS` directly gets the same isolation from
that internal diode for free. Reflashing a boxed unit happens over SWD with a Debug Probe, which
supplies no power of its own.

Pixel brightness is clamped in software against a current budget — 56 pixels at full white would
pull ~3.4 A. The ring is sent 1.4 times as bright as its pictures are drawn, before the gamma
curve: about two and a half times the light the faces first had, which looked dim in a room.
`ringlift 120` on the console tries another level until the next restart; the built-in one is
`Ring::kDefaultLift`.

## Building

```bash
./go.sh                # build
./go.sh flash          # build and load onto the board
./go.sh flash monitor  # ...and open the serial console
./go.sh flash monitor probe pico_w   # the same through the Debug Probe, for a closed box
```

The firmware is built for a Pico 2 W (RP2350) unless told otherwise. For a Pico W or WH (RP2040)
add `pico_w` — `./go.sh flash pico_w`. The two chips refuse each other's firmware, so a wrong
guess is reported rather than flashed.

First flash needs `BOOTSEL` held while plugging in USB. After that the firmware exposes a reset
interface and `picotool` reboots the board itself.

A watchdog is armed before anything else at start-up, so a start that stops — a sensor caught
mid-sentence by a pulled plug — is tried again eight seconds later rather than leaving the box
dark, and the next boot says on the console which stage the last one stopped at. See
[`src/app/boot_guard.hpp`](src/app/boot_guard.hpp). A second before the watchdog's time is up, a
timer interrupt notes exactly where the processor is stuck: the instruction and the calls that led
there. The next start prints them (`boot: it was stuck at ...`), and
`arm-none-eabi-addr2line -f -e build-rp2040/iss_box.elf` turns them into source lines. `hang` on
the console holds the main loop, to try it out.

To load firmware over USB the cable has to be in the **Pico's own micro-USB socket**. The USB-C
jack on the case is power only — its data pins are not connected — so nothing plugged in there can
flash the board or reach the console.

Once the box is closed that socket is out of reach, and a **Raspberry Pi Debug Probe** on the
Pico's three-pin debug header (SWCLK, GND, SWDIO) does both jobs over that one cable. With `probe`,
`./go.sh` loads through SWD with OpenOCD (about nine seconds), and the console comes over the same
wires as SEGGER RTT: the firmware writes it into a buffer in RAM as well as to USB, and OpenOCD
reads it out ([`tools/probe_console.py`](tools/probe_console.py)). The probe's UART leads (TX/RX)
are not needed. The box keeps its own power supply; the probe gives it none. Before loading,
`go.sh` switches the running firmware's watchdog off: it keeps counting while the probe runs its
flash-writing routine on the Pico, and once ran out during a load. It also refuses to start while
another OpenOCD holds the probe, because two of them garble each other. Don't leave anything with
the Pico halted: the watchdog and the clock both pause while the processor is held, so a box left
that way stays frozen until it is restarted — it happened for eight hours in December 2026.

## The serial console

`./go.sh monitor` opens it (`./go.sh monitor probe pico_w` through the Debug Probe); `help` lists the commands. It is there for trying things without waiting
for them: `demo` starts a pretend ISS pass in forty seconds, `alarm now` sets the alarm off,
`co2 1800` pretends the air is bad, `sound 13` plays one sound, `s` prints what the LCD, the digits
and the ring are showing, and `r`, `l`, `ok`, `hold` and `b` work the knob and the button.
`theme` lists the clock's colours and `theme 3` picks one; `dark` puts the lights out and back,
`blong` is the five-second hold, and `night` shows the night clock at any hour; `radio off`, `radio daily` and `radio on` work the WiFi switch, and `sync` starts the daily sync now. `timer 60` runs the kitchen timer for a minute, `tone`
lists the ringtones and `tone 2` plays one, and `gas 3` pretends the gas sensor reads three times
its reference (two minutes of that sets off the alarm; `gas now` does it at once, `gas 0` stops).
`status` says what the box knows — the time and where it came from, WiFi, how old the ISS data is.
`mode rechnen` jumps straight to a mode, and `stars 0` clears the stars RECHNEN has collected (`records clear` also the game's and the
Pups-o-Meter's best), for
after trying it out.

## Configuration

Everything is set on the box itself, under *Einstellungen*, and kept in the Pico's flash: the WiFi
network and password (typed with the knob), the home location (a list of towns, or coordinates),
the time zone, and the rest. A box that has never been given a network walks through that the
first time it is switched on.

`src/config.h` is optional. If it exists, its network, location and birthday become the starting
values on a board with nothing saved yet, which saves typing a password with a knob on every freshly
flashed board on the bench:

```bash
cp src/config.h.example src/config.h
```

It is gitignored and must stay that way. The password is kept in flash as typed — there is nowhere
on a Pico to hide a key from somebody holding the board — so whoever has the box has the password.

`src/private_tunes.h` is gitignored too: a ringtone that is still somebody's copyright can go there
for one box's own use (see `app/sounds.cpp`). A copy for yourself is allowed; publishing it is not.
