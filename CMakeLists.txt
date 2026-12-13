cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.0)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.0)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================

# The box carries a Raspberry Pi Pico 2 W (RP2350) in its sockets as of
# 17 October 2026. Early bring-up ran on a Pico WH instead — a Pico W (RP2040)
# with the headers and the debug header already soldered on; the SDK has no
# separate pico_wh board because electrically it is a pico_w.
#
# The two are different silicon, so the binaries are not interchangeable. To
# build for the old RP2040 board again:
#
#   cmake -S . -B build-rp2040 -G Ninja -DPICO_BOARD=pico_w
#
# The GPIO numbering is the same on both modules, so board_config.hpp is
# unaffected either way.
if(NOT DEFINED PICO_BOARD)
    set(PICO_BOARD pico2_w CACHE STRING "Board type")
endif()

include(pico_sdk_import.cmake)

project(iss_box C CXX ASM)

pico_sdk_init()

# The box's firmware. src/main.cpp builds the hardware, src/app is what the box
# does, src/net is the WiFi and the two small protocols it speaks, and
# src/astro is the orbit maths — which also compiles on the Mac, where
# tests/astro_host checks it against reference implementations.
add_executable(iss_box
    src/main.cpp

    src/app/app.cpp
    src/app/boot_guard.cpp
    src/app/clock_themes.cpp
    src/app/console.cpp
    src/app/digits.cpp
    src/app/input.cpp
    src/app/iss_tracker.cpp
    src/app/jokes.cpp
    src/app/math_problems.cpp
    src/app/net_tasks.cpp
    src/app/ring.cpp
    src/app/screen.cpp
    src/app/settings.cpp
    src/app/sky_info.cpp
    src/app/sounds.cpp
    src/app/timekeeper.cpp
    src/app/widgets.cpp
    src/app/modes/air_mode.cpp
    src/app/modes/alarm_mode.cpp
    src/app/modes/clock_mode.cpp
    src/app/modes/disco_mode.cpp
    src/app/modes/game_mode.cpp
    src/app/modes/iss_mode.cpp
    src/app/modes/joke_mode.cpp
    src/app/modes/math_mode.cpp
    src/app/modes/pups_mode.cpp
    src/app/modes/ring_faces.cpp
    src/app/modes/setup_mode.cpp
    src/app/modes/sky_mode.cpp
    src/app/modes/sleep_mode.cpp
    src/app/modes/timer_mode.cpp

    src/astro/moon.cpp
    src/astro/passes.cpp
    src/astro/sgp4.cpp
    src/astro/sky.cpp
    src/astro/sun_times.cpp

    src/net/http_get.cpp
    src/net/ntp.cpp
    src/net/wifi.cpp

    src/effects/ring_orbit.cpp

    src/drivers/soft_i2c.cpp
    src/drivers/i2c_bus.cpp
    src/drivers/lcd1602_rgb.cpp
    src/drivers/neopixels.cpp
    src/drivers/ds3231.cpp
    src/drivers/sensirion.cpp
    src/drivers/scd4x.cpp
    src/drivers/rotary_encoder.cpp
    src/drivers/buzzer.cpp
    src/drivers/button.cpp
    src/drivers/gas_sensor.cpp
)

pico_generate_pio_header(iss_box ${CMAKE_CURRENT_LIST_DIR}/src/drivers/ws2812.pio)
pico_generate_pio_header(iss_box ${CMAKE_CURRENT_LIST_DIR}/src/drivers/quadrature_encoder.pio)

pico_set_program_name(iss_box "iss_box")
pico_set_program_version(iss_box "1.0")

# The console, two ways at once: over USB (`./go.sh monitor`), and over the
# Debug Probe's SWD cable alone, as SEGGER RTT (`./go.sh monitor probe`), for
# once the box is closed and its USB socket is out of reach. Type "help".
pico_enable_stdio_uart(iss_box 0)
pico_enable_stdio_usb(iss_box 1)
pico_enable_stdio_rtt(iss_box 1)

target_compile_definitions(iss_box PRIVATE
    # RTT's buffers, in RAM on the box. The probe empties the outgoing one
    # every few milliseconds; "status" prints more than its default 1 KB at
    # once, and whatever does not fit is dropped. Typed lines come in through
    # the other, 16 bytes by default — shorter than some commands.
    BUFFER_SIZE_UP=8192
    BUFFER_SIZE_DOWN=256

    # How long the WiFi chip gets to answer each command. The driver's one
    # second meant a chip that had stopped answering cost a second a command,
    # and a join is a dozen commands: past the watchdog's eight. Its answers
    # take a few milliseconds when it is well.
    CYW43_IOCTL_TIMEOUT_US=200000

    # The driver's settings, with a time limit on each call into the chip as
    # a whole: see the header.
    CYW43_CONFIG_FILE="net/cyw43_box_config.h"

    # Settings are written to flash from core 0 with interrupts off. Core 1 is
    # never started, so there is nobody else to keep out of the way — but the
    # SDK cannot know that unless told.
    PICO_FLASH_ASSUME_CORE1_SAFE=1

    # What the box calls itself when it asks the router for an address.
    CYW43_HOST_NAME="iss-box"
)

target_link_libraries(iss_box
    pico_stdlib
    # WiFi with lwIP in poll mode: the network stack runs only when the main
    # loop calls it, never from an interrupt. See src/lwipopts.h for why that
    # matters on a board that also bit-bangs I2C and feeds two pixel chains.
    pico_cyw43_arch_lwip_poll
    pico_flash
    hardware_flash
    hardware_watchdog
    hardware_pio
    hardware_dma
    hardware_pwm
    hardware_adc
)

target_include_directories(iss_box PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src
)

pico_add_extra_outputs(iss_box)

# Ring-only bring-up sketch. Breadboard: Pico, 24-pixel ring on GP2, nothing
# else. Kept as its own binary so main.cpp stays the box's firmware.
add_executable(ring_test
    src/ring_test.cpp
    src/drivers/neopixels.cpp
)

pico_generate_pio_header(ring_test ${CMAKE_CURRENT_LIST_DIR}/src/drivers/ws2812.pio)

pico_set_program_name(ring_test "ring_test")
pico_enable_stdio_uart(ring_test 0)
pico_enable_stdio_usb(ring_test 1)

target_link_libraries(ring_test
    pico_stdlib
    hardware_pio
    hardware_dma
)

target_include_directories(ring_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src
)

pico_add_extra_outputs(ring_test)

# Digit + clock bring-up sketch. Lights the four RGBDigit modules with a test
# pattern while printing the DS3231's time once a second — so a module can be
# checked on flying leads before it is soldered down, and the coin cell's
# time-keeping can be confirmed in the same session.
add_executable(digit_test
    src/digit_test.cpp
    src/drivers/ds3231.cpp
    src/drivers/neopixels.cpp
    src/drivers/seven_segment.cpp
    src/drivers/soft_i2c.cpp
    src/drivers/i2c_bus.cpp
)

pico_generate_pio_header(digit_test ${CMAKE_CURRENT_LIST_DIR}/src/drivers/ws2812.pio)

pico_set_program_name(digit_test "digit_test")
pico_enable_stdio_uart(digit_test 0)
pico_enable_stdio_usb(digit_test 1)

target_link_libraries(digit_test
    pico_stdlib
    hardware_pio
    hardware_dma
)

target_include_directories(digit_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src
)

pico_add_extra_outputs(digit_test)

# Whole-board self-test. Every peripheral at once, with a PASS/FAIL table for
# the parts that can answer for themselves and a running demo for the parts
# only an eye or a finger can judge. This is the binary to flash after any
# soldering.
add_executable(selftest
    src/selftest.cpp
    src/effects/ring_orbit.cpp
    src/drivers/button.cpp
    src/drivers/buzzer.cpp
    src/drivers/ds3231.cpp
    src/drivers/gas_sensor.cpp
    src/drivers/i2c_bus.cpp
    src/drivers/lcd1602_rgb.cpp
    src/drivers/neopixels.cpp
    src/drivers/rotary_encoder.cpp
    src/drivers/scd4x.cpp
    src/drivers/sensirion.cpp
    src/drivers/seven_segment.cpp
    src/drivers/soft_i2c.cpp
)

pico_generate_pio_header(selftest ${CMAKE_CURRENT_LIST_DIR}/src/drivers/ws2812.pio)
pico_generate_pio_header(selftest ${CMAKE_CURRENT_LIST_DIR}/src/drivers/quadrature_encoder.pio)

pico_set_program_name(selftest "selftest")
pico_enable_stdio_uart(selftest 0)
pico_enable_stdio_usb(selftest 1)

target_link_libraries(selftest
    pico_stdlib
    pico_cyw43_arch_none      # the onboard LED lives on the wireless chip
    pico_unique_id
    hardware_pio
    hardware_dma
    hardware_pwm
    hardware_adc
)

target_include_directories(selftest PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src
)

pico_add_extra_outputs(selftest)

# Hardware I2C against the bit-banged bus, on the same pins and the same board.
# Answers the question stage 2 left open: whether the RP2040's refusal to talk
# over its own I2C block follows us onto the RP2350.
add_executable(hw_i2c_test
    src/hw_i2c_test.cpp
    src/drivers/i2c_bus.cpp
    src/drivers/soft_i2c.cpp
)

pico_set_program_name(hw_i2c_test "hw_i2c_test")
pico_enable_stdio_uart(hw_i2c_test 0)
pico_enable_stdio_usb(hw_i2c_test 1)

target_link_libraries(hw_i2c_test
    pico_stdlib
    hardware_i2c
)

target_include_directories(hw_i2c_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src
)

pico_add_extra_outputs(hw_i2c_test)

# What SDA and SCL are physically doing, measured by the chip: drive each line,
# read it back, release it, time the rise. Tells a short apart from a missing
# pull-up without a meter.
add_executable(i2c_lines src/i2c_lines.cpp)
pico_set_program_name(i2c_lines "i2c_lines")
pico_enable_stdio_uart(i2c_lines 0)
pico_enable_stdio_usb(i2c_lines 1)
target_link_libraries(i2c_lines pico_stdlib)
target_include_directories(i2c_lines PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src)
pico_add_extra_outputs(i2c_lines)

# Hunts for an I2C bus on every unassigned pin pair. Used to locate the LCD's
# own bus, which the firmware had never been told about.
add_executable(find_i2c
    src/find_i2c.cpp
    src/drivers/soft_i2c.cpp
)
pico_set_program_name(find_i2c "find_i2c")
pico_enable_stdio_uart(find_i2c 0)
pico_enable_stdio_usb(find_i2c 1)
target_link_libraries(find_i2c pico_stdlib)
target_include_directories(find_i2c PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src)
pico_add_extra_outputs(find_i2c)

# Encoder bring-up: position on the digits, a dial on the ring, a tick per click,
# and the raw counts per click on serial to check the driver's 4-per-detent.
add_executable(encoder_test
    src/encoder_test.cpp
    src/drivers/buzzer.cpp
    src/drivers/i2c_bus.cpp
    src/drivers/lcd1602_rgb.cpp
    src/drivers/neopixels.cpp
    src/drivers/rotary_encoder.cpp
    src/drivers/seven_segment.cpp
    src/drivers/soft_i2c.cpp
)
pico_generate_pio_header(encoder_test ${CMAKE_CURRENT_LIST_DIR}/src/drivers/ws2812.pio)
pico_generate_pio_header(encoder_test ${CMAKE_CURRENT_LIST_DIR}/src/drivers/quadrature_encoder.pio)
pico_set_program_name(encoder_test "encoder_test")
pico_enable_stdio_uart(encoder_test 0)
pico_enable_stdio_usb(encoder_test 1)
target_link_libraries(encoder_test pico_stdlib hardware_pio hardware_dma hardware_pwm)
target_include_directories(encoder_test PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src)
pico_add_extra_outputs(encoder_test)
