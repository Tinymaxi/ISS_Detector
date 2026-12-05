#!/usr/bin/env python3
"""Checks the firmware's orbit code against two independent implementations.

The firmware's src/astro is compiled for the Mac by run.sh into ./astro_check.
This script runs it and compares four things, each against a reference that
shares no code with ours:

  1. Raw SGP4 positions        vs  python-sgp4 (Vallado's own C++, wrapped)
  2. Compass bearing / height  vs  Skyfield (full precession/nutation frames)
  3. Sun height, shadow flag   vs  PyEphem (libastro, a separate SGP4 port)
  4. The list of visible passes vs a brute-force second-by-second search made
     from PyEphem alone — so a pass we invent, miss, or time wrongly shows up.

Run it through run.sh, which builds the binary and sets up the Python side.
"""

import datetime as dt
import math
import subprocess
import sys

import ephem
from sgp4.api import Satrec, jday
from skyfield.api import EarthSatellite, load, wgs84

MIN_EL = 10.0
MAX_SUN = -6.0


def utc(t):
    return dt.datetime.fromtimestamp(t, dt.timezone.utc)


def run_firmware_code(binary, l1, l2, lat, lon, alt, start, span):
    out = subprocess.run(
        [binary, l1, l2, str(lat), str(lon), str(alt), str(start), str(span)],
        check=True, capture_output=True, text=True).stdout
    pos, look, passes, stat = [], [], [], None
    for line in out.splitlines():
        f = line.split()
        if f[0] == "POS":
            pos.append((int(f[1]), float(f[2]), float(f[3]), float(f[4])))
        elif f[0] == "LOOK":
            look.append((int(f[1]), float(f[2]), float(f[3]), float(f[4]), int(f[5]),
                         float(f[6]), float(f[7])))
        elif f[0] == "PASS":
            passes.append([int(f[1]), int(f[2]), int(f[3])] + [float(x) for x in f[4:11]] + [int(f[11])])
        elif f[0] == "STAT":
            stat = int(f[1])
    return pos, look, passes, stat


class EphemView:
    """PyEphem's view of the station from one place, refraction switched off."""

    def __init__(self, l1, l2, lat, lon, alt):
        self.sat = ephem.readtle("ISS", l1, l2)
        self.sun = ephem.Sun()
        self.obs = ephem.Observer()
        self.obs.lat, self.obs.lon = str(lat), str(lon)
        self.obs.elevation = alt
        self.obs.pressure = 0

    def at(self, t):
        self.obs.date = ephem.Date(utc(t).replace(tzinfo=None))
        self.sat.compute(self.obs)
        self.sun.compute(self.obs)
        return (math.degrees(self.sat.az), math.degrees(self.sat.alt),
                not self.sat.eclipsed, math.degrees(self.sun.alt))

    def visible(self, t):
        _, el, lit, sun = self.at(t)
        return el >= MIN_EL and lit and sun <= MAX_SUN


def reference_passes(view, start, span):
    """Every visible window in the span, found the slow, obvious way."""
    found, t, end = [], start, start + span
    while t < end:
        if not view.visible(t):
            t += 10
            continue
        # Walk back to the first visible second, forward to the last.
        a = t
        while a > start and view.visible(a - 1):
            a -= 1
        b = t
        while view.visible(b + 1):
            b += 1
        peak_t, peak_el = a, -90.0
        for s in range(a, b + 1):
            el = view.at(s)[1]
            if el > peak_el:
                peak_t, peak_el = s, el
        found.append((a, peak_t, b, peak_el))
        t = b + 60
    return found


def main():
    binary, l1, l2 = sys.argv[1], sys.argv[2], sys.argv[3]
    lat, lon, alt = float(sys.argv[4]), float(sys.argv[5]), float(sys.argv[6])
    start, span = int(sys.argv[7]), int(sys.argv[8])
    failures = 0

    pos, look, passes, evals = run_firmware_code(binary, l1, l2, lat, lon, alt, start, span)
    print(f"place {lat:.4f}N {lon:.4f}E {alt:.0f} m, {span / 86400:.0f} days from {utc(start):%Y-%m-%d %H:%M} UTC")
    print(f"firmware code used {evals} orbit evaluations for the search\n")

    # 1. positions -------------------------------------------------------------
    ref = Satrec.twoline2rv(l1, l2)
    worst = 0.0
    for t, x, y, z in pos:
        d = utc(t)
        jd, fr = jday(d.year, d.month, d.day, d.hour, d.minute, d.second)
        err, r, _ = ref.sgp4(jd, fr)
        assert err == 0
        worst = max(worst, math.dist((x, y, z), r))
    ok = worst < 1e-3
    failures += not ok
    print(f"[{'ok' if ok else 'FAIL'}] SGP4 position vs python-sgp4: worst {worst * 1000:.4f} m over {len(pos)} samples")

    # 2. look angles -------------------------------------------------------------
    ts = load.timescale()
    sky_sat = EarthSatellite(l1, l2, "ISS", ts)
    place = wgs84.latlon(lat, lon, elevation_m=alt)
    times = ts.from_datetimes([utc(row[0]) for row in look])
    el_ref, az_ref, _ = (sky_sat - place).at(times).altaz()
    worst_el = worst_az = 0.0
    for row, e, a in zip(look, el_ref.degrees, az_ref.degrees):
        worst_el = max(worst_el, abs(row[2] - e))
        if row[2] > 5.0:  # bearing only matters, and is only stable, above the horizon
            worst_az = max(worst_az, abs((row[1] - a + 180) % 360 - 180))
    ok = worst_el < 0.05 and worst_az < 0.1
    failures += not ok
    print(f"[{'ok' if ok else 'FAIL'}] bearing/height vs Skyfield: worst {worst_el:.4f} deg height, {worst_az:.4f} deg bearing")

    # 3. sun and shadow ----------------------------------------------------------
    view = EphemView(l1, l2, lat, lon, alt)
    worst_sun, shadow_diff = 0.0, 0
    for row in look:
        _, _, lit, sun = view.at(row[0])
        worst_sun = max(worst_sun, abs(row[5] - sun))
        shadow_diff += (bool(row[4]) != lit)
    ok = worst_sun < 0.1 and shadow_diff <= len(look) * 0.01
    failures += not ok
    print(f"[{'ok' if ok else 'FAIL'}] sun height vs PyEphem: worst {worst_sun:.4f} deg; "
          f"shadow flag differs in {shadow_diff} of {len(look)} one-minute samples")

    # 4. the pass list -----------------------------------------------------------
    print("\nvisible passes (local time is UTC+1):")
    truth = reference_passes(view, start, span)
    matched = set()
    worst_start = worst_end = worst_peak = 0.0
    for p in passes:
        s, pk, e = p[0], p[1], p[2]
        hit = next((i for i, r in enumerate(truth) if abs(r[0] - s) < 120), None)
        local = utc(s) + dt.timedelta(hours=1)
        line = (f"  {local:%a %d.%m. %H:%M:%S}  {'*' * p[10]:<5}  top {p[6]:4.1f} deg "
                f"mag {p[9]:+.1f}  {e - s:4d} s")
        if hit is None:
            failures += 1
            print(line + "   <-- NOT in the reference list")
            continue
        matched.add(hit)
        r = truth[hit]
        ds, de = s - r[0], e - r[2]
        # The highest the reference sees the station inside *our* window, so
        # that a difference in where the window ends is not counted twice.
        ref_top = max(view.at(x)[1] for x in range(s, e + 1))
        dpk = p[6] - ref_top
        worst_start = max(worst_start, abs(ds))
        worst_end = max(worst_end, abs(de))
        worst_peak = max(worst_peak, abs(dpk))
        print(line + f"   start {ds:+d} s, end {de:+d} s, top {dpk:+.2f} deg vs reference")

    last = passes[-1][0] if passes else start + span
    full = len(passes) >= 16  # the firmware list is capped; do not count what lies beyond it
    for i, r in enumerate(truth):
        if i in matched or r[2] - r[0] < 30:
            continue
        if full and r[0] > last:
            continue
        failures += 1
        local = utc(r[0]) + dt.timedelta(hours=1)
        print(f"  {local:%a %d.%m. %H:%M:%S}  MISSED by the firmware code ({r[2] - r[0]} s, top {r[3]:.1f} deg)")

    # Edges that are the ten-degree line or the twilight line should agree to
    # a second or two. An edge that is the Earth's shadow is allowed more: the
    # station takes about twelve seconds to fade through the penumbra, PyEphem
    # reports the first moment of that and our cylindrical shadow the middle,
    # so the two differ by five to seven seconds by construction.
    ok = worst_start <= 10 and worst_end <= 10 and worst_peak <= 0.1
    failures += not ok
    print(f"\n[{'ok' if ok else 'FAIL'}] pass list vs brute force: worst start {worst_start:.0f} s, "
          f"end {worst_end:.0f} s, top {worst_peak:.2f} deg")

    print("\nALL CHECKS PASSED" if failures == 0 else f"\n{failures} CHECK(S) FAILED")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
