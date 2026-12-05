#!/usr/bin/env bash
# Build / flash / monitor helper for the ISS-Box.
#
#   ./go.sh              build only
#   ./go.sh flash        build, then load onto the board
#   ./go.sh monitor      open the USB serial console
#   ./go.sh flash monitor
#
# A target name picks which binary, defaulting to the box firmware:
#
#   ./go.sh flash selftest     whole-board test, the one to use after soldering
#   ./go.sh flash digit_test   the RGBDigits and the clock only
#   ./go.sh flash ring_test    the NeoPixel ring only
#   ./go.sh flash encoder_test the rotary encoder, with the digits and ring as a dial
#
# A board name picks which Pico it is built for. The two are different chips
# and each refuses the other's firmware, so this has to match what is in the
# sockets:
#
#   ./go.sh flash pico2_w      Pico 2 W (RP2350) — the default, in ./build
#   ./go.sh flash pico_w       Pico W / WH (RP2040), in ./build-rp2040
#
# First flash needs BOOTSEL held while plugging in USB. After that the firmware
# exposes a reset interface, so picotool can reboot the board itself.

set -euo pipefail
cd "$(dirname "$0")"

# These must stay in step with CMakeLists.txt and .vscode/settings.json, so that
# building from the shell and building from the VS Code button use one toolchain.
PICO_SDK_TOOLS="$HOME/.pico-sdk"
NINJA_VERSION="v1.13.2"
TOOLCHAIN_VERSION="15_2_Rel1"
PICOTOOL_VERSION="2.3.0"
CMAKE_VERSION="v4.3.4"

export PATH="$PICO_SDK_TOOLS/ninja/$NINJA_VERSION:$PICO_SDK_TOOLS/toolchain/$TOOLCHAIN_VERSION/bin:$PICO_SDK_TOOLS/cmake/$CMAKE_VERSION/bin:$PATH"
PICOTOOL="$PICO_SDK_TOOLS/picotool/$PICOTOOL_VERSION/picotool/picotool"

do_flash=false
do_monitor=false
target=iss_box
board=""            # empty: whatever CMakeLists.txt defaults to
build_dir=build
for arg in "$@"; do
    case "$arg" in
        flash)   do_flash=true ;;
        monitor) do_monitor=true ;;
        iss_box|selftest|digit_test|ring_test|encoder_test) target="$arg" ;;
        pico2_w|rp2350) board=pico2_w; build_dir=build ;;
        pico_w|rp2040)  board=pico_w;  build_dir=build-rp2040 ;;
        *) echo "unknown argument: $arg" >&2; exit 1 ;;
    esac
done

# --- build -----------------------------------------------------------------
cmake -S . -B "$build_dir" -G Ninja ${board:+-DPICO_BOARD=$board} > /dev/null
cmake --build "$build_dir" --target "$target"

echo
arm-none-eabi-size "$build_dir/$target.elf"

# --- flash -----------------------------------------------------------------
if $do_flash; then
    echo
    echo "Loading onto the board..."
    # -f asks a running board to reboot into BOOTSEL; -x runs it afterwards.
    # If this says the file is for a different chip, the board in the sockets
    # is the other kind of Pico: add pico_w or pico2_w to the command.
    "$PICOTOOL" load -x -f "$build_dir/$target.uf2"
fi

# --- monitor ---------------------------------------------------------------
if $do_monitor; then
    # The board re-enumerates after a reset, so wait for the port to reappear.
    port=""
    for _ in $(seq 1 40); do
        # Newest first: after a reset the board's port reappears, and a second
        # board (or a stale node) must not win just by sorting earlier.
        port=$(ls -t /dev/cu.usbmodem* 2>/dev/null | head -1 || true)
        [ -n "$port" ] && break
        sleep 0.25
    done

    if [ -z "$port" ]; then
        echo "No /dev/cu.usbmodem* appeared. Is the board plugged in?" >&2
        exit 1
    fi

    echo
    echo "Console on $port  —  quit with Ctrl-A then K.  Type 'help' for the test commands."
    exec screen "$port" 115200
fi
