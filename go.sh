#!/usr/bin/env bash
# Build / flash / monitor helper for the ISS-Box.
#
#   ./go.sh              build only
#   ./go.sh flash        build, then load onto the board
#   ./go.sh monitor      open the USB serial console
#   ./go.sh flash monitor
#
# With `probe`, both go through a Raspberry Pi Debug Probe on the Pico's
# three-pin debug header instead of USB — for once the box is closed and the
# micro-USB socket is out of reach. The probe's debug cable is all it needs:
# loading is over SWD, and the console comes over the same wires as RTT.
#
#   ./go.sh flash monitor probe pico_w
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
OPENOCD_DIR="$PICO_SDK_TOOLS/openocd/0.12.0+dev"

do_flash=false
do_monitor=false
via=usb
target=iss_box
board=""            # empty: whatever CMakeLists.txt defaults to
build_dir=build
for arg in "$@"; do
    case "$arg" in
        flash)   do_flash=true ;;
        monitor) do_monitor=true ;;
        probe)   via=probe ;;
        iss_box|selftest|digit_test|ring_test|encoder_test) target="$arg" ;;
        pico2_w|rp2350) board=pico2_w; build_dir=build ;;
        pico_w|rp2040)  board=pico_w;  build_dir=build-rp2040 ;;
        *) echo "unknown argument: $arg" >&2; exit 1 ;;
    esac
done

# What OpenOCD calls the chip, for the Debug Probe, and where its watchdog is.
ocd_target=rp2350
watchdog=0x400d8000
if [ "$build_dir" = build-rp2040 ]; then
    ocd_target=rp2040
    watchdog=0x40058000
fi

# Only one program at a time can drive the probe: a second one garbles both.
if [ "$via" = probe ] && { $do_flash || $do_monitor; } && pgrep -x openocd > /dev/null; then
    echo "The Debug Probe is in use by another OpenOCD; close that first." >&2
    exit 1
fi

# --- build -----------------------------------------------------------------
cmake -S . -B "$build_dir" -G Ninja ${board:+-DPICO_BOARD=$board} > /dev/null
cmake --build "$build_dir" --target "$target"

echo
arm-none-eabi-size "$build_dir/$target.elf"

# --- flash -----------------------------------------------------------------
if $do_flash; then
    echo
    if [ "$via" = probe ]; then
        echo "Loading through the Debug Probe..."
        # The running firmware's watchdog goes off first. It is paused while
        # the probe holds the processor still, but not while the processor
        # runs the probe's flash-writing routine — so it ran out during a
        # load, and the new firmware started up believing it had hung. With
        # the SDK's mark in scratch register 4 cleared too, the start is
        # reported as the restart it is.
        "$OPENOCD_DIR/openocd" -s "$OPENOCD_DIR/scripts" -f interface/cmsis-dap.cfg \
            -f "target/$ocd_target.cfg" -c "adapter speed 5000" \
            -c "init" -c "mww $watchdog 0" -c "mww $((watchdog + 0x1c)) 0" \
            -c "program {$build_dir/$target.elf} verify reset exit"
    else
        echo "Loading onto the board..."
        # -f asks a running board to reboot into BOOTSEL; -x runs it afterwards.
        # If this says the file is for a different chip, the board in the sockets
        # is the other kind of Pico: add pico_w or pico2_w to the command.
        "$PICOTOOL" load -x -f "$build_dir/$target.uf2"
    fi
fi

# --- monitor ---------------------------------------------------------------
if $do_monitor && [ "$via" = probe ]; then
    exec python3 tools/probe_console.py "$OPENOCD_DIR" "$ocd_target"
fi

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
