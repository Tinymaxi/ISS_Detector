// A few commands over the USB serial port, for trying things without waiting
// for them to happen and without wearing out the knob.
//
// Open the port (./go.sh monitor) and type "help". It can press the controls
// for you, print what the display is showing, set off the alarm, fake a CO2
// reading, start a pretend ISS pass, and set the WiFi and the location
// directly — which is the quick way to configure a board on the bench.
//
// Nothing here is needed for the box to work, and nothing here is reachable
// except through the USB socket.

#pragma once

#include <cstddef>

#include "app/app.hpp"

namespace app {

class Console {
public:
    explicit Console(App &app) : app_(app) {}

    // Call every time round the main loop.
    void poll();

private:
    void execute(char *line);
    void print_status();
    void print_passes();

    App   &app_;
    char   line_[128] = {};
    size_t length_ = 0;
};

}  // namespace app
