// The screen: station name, the oyster warning (optional) and the clock at the top, the two-day tide
// chart below (800x480).
// Shared by the board and the simulator; it only uses LVGL and the tide state.
#pragma once

#include <cstdint>
#include <string>

#include "chart_model.h"
#include "tide_service.h"

namespace ui {

// Build the screen's widgets (once, after LVGL and the display are set up). `stationName` is the
// name setting ("" for NOAA's), `stationID` is shown until NOAA's name is known. `oysterWarning`: show
// the oyster warning between the name and the date (the DOH settings are set).
void create(const tide::ChartOptions& options, const std::string& stationName, const std::string& stationID,
            bool oysterWarning);

// Show new data (redraws the whole chart and updates the oyster warning). `now` is UTC ms.
void show(const tide::TideState& state, int64_t now);

// Keep the clock, the now-line and the oyster warning (its 24-hour expiry, the Vibrio season)
// current: call often. Redraws only when the minute changes.
void tick(int64_t now);

// The station name turns blue while new data is loading
void setLoading(bool loading);

// A message in place of the chart (e.g. "Connecting to Wi-Fi…"), before the first data arrives
void showStatus(const std::string& text);

// A line at the bottom right (the board's MAC address while Wi-Fi has a problem). "" hides it.
void showWifiNotice(const std::string& text);

// Cover the whole screen with one color (0xRRGGBB), or remove the cover with a negative value.
// Used for black while the screen is off at night and for the flash before the daily reboot.
void showCover(int64_t color);

// EASTER EGG (read lib/tide_core/src/easter_egg.h first; deliberately not documented elsewhere): the
// "O-BEE" poster over the whole screen, glitching on purpose, for `durationMs`. `nowMs` is a steady
// clock (millis()); `seed` varies the glitches. Does nothing if PSRAM can't spare its two buffers.
void eggStart(uint32_t nowMs, uint32_t durationMs, uint32_t seed);
// Call often while it shows: draws the next glitched frame when due. Returns false once it has ended.
bool eggTick(uint32_t nowMs);
// End it now (the chart is back as it was)
void eggStop();
bool eggShowing();

// Whether a chart is on screen (false while only a status message shows)
bool hasChart();

}  // namespace ui
