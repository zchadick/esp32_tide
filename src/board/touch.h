// The GT911 touch controller on the ESP32-S3-Touch-LCD-7 (I2C, shared with the CH422G).
// Only reads the first touch point; used for the double tap that refreshes the data.
// On the no-touch ESP32-S3-LCD-7, touchInit() finds nothing and touchRead() always reports no touch.
#pragma once

namespace board {

// Find the controller (after displayInit(), which starts I2C and takes touch out of reset).
// Logs to Serial. Returns false if there's no touch controller.
bool touchInit();

// Poll the controller. Returns whether a finger is down, and where (screen pixels). Call from the
// UI task only (the I2C bus isn't locked).
bool touchRead(int& x, int& y);

}  // namespace board
