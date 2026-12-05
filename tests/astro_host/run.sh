#!/usr/bin/env bash
# Builds the firmware's orbit code for the Mac and checks it against reference
# implementations. Nothing here touches the Pico.
#
#   ./tests/astro_host/run.sh                 Bern, the next 14 days, the TLE below
#   ./tests/astro_host/run.sh 52.52 13.40 40  somewhere else: lat lon altitude_m
#
# The first run makes a Python venv next to this script and installs sgp4,
# skyfield and ephem into it. Point ASTRO_VENV at an existing one to skip that.

set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"

venv="${ASTRO_VENV:-$here/.venv}"
if [ ! -x "$venv/bin/python" ]; then
    python3 -m venv "$venv"
    "$venv/bin/pip" install --quiet sgp4 skyfield ephem
fi

bin="${TMPDIR:-/tmp}/iss_box_astro_check"
c++ -std=c++17 -O2 -Wall -Wextra -I"$root/src" -o "$bin" \
    "$here/astro_check.cpp" \
    "$root/src/astro/sgp4.cpp" "$root/src/astro/sky.cpp" "$root/src/astro/passes.cpp"

# Elements from CelesTrak, 15 November 2026. Any current set will do; set
# TLE1 and TLE2 to try another.
l1="${TLE1:-1 25544U 98067A   26318.94812294  .00009771  00000+0  18276-3 0  9999}"
l2="${TLE2:-2 25544  51.6323 274.0377 0007413  26.4902 333.6464 15.49382049595126}"

lat="${1:-46.948}"
lon="${2:-7.4474}"
alt="${3:-540}"
start="${START:-1794742991}"     # 2026-11-15 11:43 UTC
span="${SPAN:-1209600}"          # 14 days

"$venv/bin/python" "$here/compare.py" "$bin" "$l1" "$l2" "$lat" "$lon" "$alt" "$start" "$span"
