// Draws the chart's graphics (shading, grid, curves, points, the now-line and dot) into an RGB565
// pixel buffer, anti-aliased, as MMM-TideChartSVG's SVG and CSS draw them. Text is not drawn here:
// the screen puts LVGL labels on top.
//
// Plain C++ with no LVGL, so the board, the simulator and the tests share it. The whole chart is drawn
// when new data arrives; as time passes only a narrow strip around the old and new "now" needs drawing
// again (renderChart's column range), which keeps redraws small on the board.
#pragma once

#include <cstdint>

#include "chart_model.h"

namespace tide {

// Colors are 0xRRGGBB; widths in pixels. The defaults are MMM-TideChartSVG.css's at its own scale.
struct RasterStyle {
  float lineScale = 1;  // multiplies every line width, dot radius and dash length
  uint32_t background = 0x000000;
  uint32_t blue = 0x7fa7c9;
  uint32_t sand = 0xd8c8a0;
  uint32_t red = 0xff6b6b;
  uint32_t purple = 0xc77dff;
};

// An RGB565 frame (as LVGL's LV_COLOR_DEPTH 16 without byte swap)
struct PixelBuffer {
  uint16_t* pixels;
  int width, height;
};

uint16_t rgb565(uint32_t rgb);
uint32_t rgb888(uint16_t pixel);

// Draw the chart into `buffer`, which covers the chart's whole area (scale.width × scale.height),
// for the pixel columns [x0, x1) only. `now` sets the past/future split and the now-line and dot
// (`overlay`, if visible).
void renderChart(const Chart& chart, const Overlay& overlay, int64_t now, const RasterStyle& style, PixelBuffer& buffer,
                 int x0, int x1);

// The pixel columns that change when "now" moves from `before` to `after` (to redraw only those)
void changedColumns(const Chart& chart, const Overlay& before, const Overlay& after, const RasterStyle& style, int& x0,
                    int& x1);

}  // namespace tide
