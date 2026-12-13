// The WiFi driver's settings for this box: the SDK's own, with its two waits
// for the chip changed. Used through CYW43_CONFIG_FILE, set in CMakeLists.txt.
//
// The driver waits for the chip in two places: for it to take a command (it
// hands out credit for each one), and for its answer. The answer has a time
// limit of its own (CYW43_IOCTL_TIMEOUT_US, in CMakeLists.txt); taking the
// command, a second. But a join is a dozen commands, and a chip that has just
// lost its link, with a weak signal, takes each of them slowly enough to stay
// inside those limits and still, all together, hold the main loop past the
// watchdog's eight seconds. It did, on the box, without the driver printing a
// word (December 2026).
//
// So both waits also stop once the call into the chip that sent the command
// has used up the time the box gives it — see in_chip() in wifi.cpp — and
// take the driver's own way out for a chip that did not answer. The box then
// switches the chip off and on again.
#pragma once

#include <stdbool.h>

#include <cyw43_configport.h>

#ifdef __cplusplus
extern "C" {
#endif
// True once the call into the chip that is running now has had its time.
bool iss_box_chip_time_is_up(void);
#ifdef __cplusplus
}
#endif

// Statements inside the driver's waiting loops, not stand-alone macros, so no
// do-while around them: "break" has to leave the loop that waits for an
// answer, on to the driver's report of a command that timed out. Waiting to
// send returns the error the driver returns when it gives up by itself.
#undef CYW43_DO_IOCTL_WAIT
#define CYW43_DO_IOCTL_WAIT               \
    if (iss_box_chip_time_is_up()) break; \
    cyw43_await_background_or_timeout_us(1000)

#undef CYW43_SDPCM_SEND_COMMON_WAIT
#define CYW43_SDPCM_SEND_COMMON_WAIT                        \
    if (iss_box_chip_time_is_up()) return -CYW43_ETIMEDOUT; \
    cyw43_await_background_or_timeout_us(1000)
