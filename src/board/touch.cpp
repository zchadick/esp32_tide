#include "touch.h"

#include <Arduino.h>
#include <Wire.h>

namespace board {

namespace {

// The GT911 answers at 0x5D or 0x14, depending on its INT pin at reset; try both
constexpr uint8_t kAddresses[] = {0x5D, 0x14};
constexpr uint16_t kRegProductId = 0x8140;  // 4 ASCII characters, "911\0"
constexpr uint16_t kRegStatus = 0x814E;     // bit 7: new data ready; bits 0-3: number of touch points
constexpr uint16_t kRegPoint1 = 0x8150;     // x (2 bytes, little-endian), y (2 bytes), size...

uint8_t g_address = 0;
bool g_touched = false;
int g_x = 0, g_y = 0;

bool readRegister(uint16_t reg, uint8_t* data, size_t length) {
    Wire.beginTransmission(g_address);
    Wire.write(reg >> 8);
    Wire.write(reg & 0xFF);
    if (Wire.endTransmission() != 0) return false;
    if (Wire.requestFrom(g_address, static_cast<uint8_t>(length)) != length) return false;
    for (size_t i = 0; i < length; ++i) data[i] = Wire.read();
    return true;
}

bool writeRegister(uint16_t reg, uint8_t value) {
    Wire.beginTransmission(g_address);
    Wire.write(reg >> 8);
    Wire.write(reg & 0xFF);
    Wire.write(value);
    return Wire.endTransmission() == 0;
}

}  // namespace

bool touchInit() {
    Serial.println("Touch: GT911");
    for (uint8_t address : kAddresses) {
        g_address = address;
        uint8_t id[4] = {};
        if (readRegister(kRegProductId, id, sizeof id)) {
            Serial.printf("  found at 0x%02X, product id %.4s\n", address, reinterpret_cast<const char*>(id));
            return true;
        }
    }
    g_address = 0;
    Serial.println("  not found (no touch; double tap to refresh is off)");
    return false;
}

bool touchRead(int& x, int& y) {
    if (g_address == 0) return false;
    uint8_t status = 0;
    if (readRegister(kRegStatus, &status, 1) && (status & 0x80)) {
        const int points = status & 0x0F;
        uint8_t p[4];
        if (points > 0 && readRegister(kRegPoint1, p, sizeof p)) {
            g_touched = true;
            g_x = p[0] | (p[1] << 8);
            g_y = p[2] | (p[3] << 8);
        } else {
            g_touched = false;
        }
        writeRegister(kRegStatus, 0);  // tell the controller this report was read
    }
    // No new report: the finger is where it was
    x = g_x;
    y = g_y;
    return g_touched;
}

}  // namespace board
