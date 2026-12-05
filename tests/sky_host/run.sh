#!/usr/bin/env bash
# Builds the sunrise, sunset and Moon sums for the Mac and checks them.
# Nothing here touches the Pico.
#
#   ./tests/sky_host/run.sh

set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"

bin="${TMPDIR:-/tmp}/iss_box_sky_check"
c++ -std=c++17 -O2 -Wall -Wextra -Werror -I"$root/src" -o "$bin" \
    "$here/check.cpp" \
    "$root/src/astro/sgp4.cpp" "$root/src/astro/sky.cpp" \
    "$root/src/astro/moon.cpp" "$root/src/astro/sun_times.cpp"

"$bin"
