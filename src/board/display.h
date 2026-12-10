// The board's 800x480 RGB panel, the CH422G IO expander (backlight, resets) and LVGL's display driver.
// Pins and timings come from Waveshare's board file for the ESP32-S3-Touch-LCD-7
// (ESP32_Display_Panel, BOARD_WAVESHARE_ESP32_S3_TOUCH_LCD_7.h).
#pragma once

#include <cstdint>

namespace board {

// Set up the IO expander and panel, start LVGL and register the display. Logs to Serial.
// Returns false if any step fails (the screen then stays dark).
bool displayInit();

// Turn the backlight on (after the first screen has been drawn, so no garbage shows)
void backlightOn();
// Turn it off (at night). Call only from the UI task, which owns the I2C bus it shares with touch.
void backlightOff();

// Frames sent to the panel since start-up (counted at each vertical sync)
uint32_t frameCount();

}  // namespace board
