#!/usr/bin/env bash
# Builds the sums of RECHNEN and the jokes of WITZE for the Mac and checks
# them. Nothing here touches the Pico.
#
#   ./tests/kids_host/run.sh

set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"

bin="${TMPDIR:-/tmp}/iss_box_kids_check"
c++ -std=c++17 -O2 -Wall -Wextra -Werror -I"$root/src" -o "$bin" \
    "$here/check.cpp" "$root/src/app/math_problems.cpp" "$root/src/app/jokes.cpp"

"$bin" "$@"
