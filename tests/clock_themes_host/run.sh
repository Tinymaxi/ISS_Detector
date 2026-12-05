#!/usr/bin/env bash
# Builds the clock's colour themes for the Mac and checks what they would put
# on the pixels. Nothing here touches the Pico.
#
#   ./tests/clock_themes_host/run.sh

set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"

bin="${TMPDIR:-/tmp}/iss_box_clock_themes_check"
c++ -std=c++17 -O2 -Wall -Wextra -Werror -I"$root/src" -o "$bin" \
    "$here/check.cpp" "$root/src/app/clock_themes.cpp"

"$bin"
