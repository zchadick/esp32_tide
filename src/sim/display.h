// Headless LVGL display: draws into an 800x480 RGB565 frame in memory, like the board's panel
#pragma once

#include <string>

namespace sim {

constexpr int SCREEN_WIDTH = 800;
constexpr int SCREEN_HEIGHT = 480;

// Start LVGL with the in-memory display
void displayInit();

// Redraw the whole screen now and save it as a PNG
bool saveFrame(const std::string& path);

}  // namespace sim
