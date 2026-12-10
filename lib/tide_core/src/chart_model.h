// The chart's layout, ported from MMM-TideChartSVG lib/chartSvg.js. Instead of SVG markup it
// returns every element's position, so the screen (src/ui) only draws: the curves, shading and grid
// go to chart_raster, the text to LVGL labels. Pure, so it's unit-tested.
//
// Layout (width × height): a left gutter for the height scale and axis title, the plot to its right,
// and a row for the x-axis labels at the bottom. Plot coordinates: x is time (window start → 0, end →
// plotWidth); y is height (max → top, min → bottom), with label space above and below. The height
// range always includes 0 (and the mean sea level when set).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "noaa.h"
#include "tide_time.h"

namespace tide {

constexpr int64_t OBSERVED_SEARCH_MS = 90 * MINUTE_MS;   // look for the observed high/low this far either side
constexpr int64_t OBSERVED_SETTLE_MS = 30 * MINUTE_MS;   // ...and use it once the latest reading is this far past it
constexpr int64_t OBSERVED_FRESH_MS = 60 * MINUTE_MS;    // the current value is observed if this recent
constexpr int64_t OBSERVED_STALE_MS = 6 * 60 * MINUTE_MS;  // note when the latest reading is older than this

// Sizes in pixels. The defaults are MMM-TideChartSVG's (400 × 400 with 13 px labels); the screen
// passes its own (src/ui).
struct Geometry {
  float width = 400, height = 400;
  float gutter = 44;        // left: height numbers and the axis title
  float axisRow = 20;       // bottom: hour and day labels
  float labelSpace = 34;    // room for a two-line high/low label above or below the curve
  float labelEdge = 22;     // keep label centers this far from the plot's edges
  // High/low label baselines relative to the point: time line, height line (highs above, lows below)
  float highLine1 = -20, highLine2 = -6, lowLine1 = 16, lowLine2 = 30;
  float hourLabelDy = 14;   // hour and day label baseline below the axis
  float dayLabelDx = 4;     // day names start this far right of the day's start
  // Overlay label: this far right (or left, near the right edge) of now, this far above the dot
  float overlayDx = 11, overlayDy = -8, overlayNearRight = 70, overlayTopMin = 12, overlayBottomGap = 4;
};

enum class Units { English, Metric };

struct ChartOptions {
  TimeZone zone;
  Units units = Units::English;
  std::string datum = "MLLW";
  bool hasMeanSeaLevel = false;
  double meanSeaLevel = 0;
  double gridStep = 0;  // 0: 2 ft or 0.5 m
  bool hasExtremeRange = false;
  double extremeLow = 0, extremeHigh = 0;
};

// A high or low to label: the shown value (observed, ETSS or predicted), with NOAA's prediction kept
// when it differs
struct Extreme {
  Point shown;
  bool hasPredicted = false;
  Point predicted;
  bool etss = false;  // the shown value is the ETSS forecast's (labeled with "*")
};
using Extremes = std::vector<Extreme>;

struct ChartData {
  ChartWindow window;
  Points curve;
  Extremes hilo;
  Points observations;
  Points etss;  // the ETSS curve when shown, else empty
};

struct Scale {
  int64_t start = 0, end = 0;
  float gutter = 0, plotWidth = 0, width = 0, height = 0;
  float top = 0, bottom = 0, axis = 0;
  double min = 0, max = 1;
  float xOf(int64_t t) const;
  float yOf(double v) const;
};

enum class ExtremeKind { None, High, Low };

struct GridLevel {
  double v;
  float y;
  std::string label;  // "4", "0.5"
};

struct Tick {
  int64_t t;
  float x;
  std::string label;  // "06"
};

struct PixelPoint {
  float x, y;
};
using Polyline = std::vector<PixelPoint>;

struct HiloView {
  int64_t t;          // the shown time (for past/future)
  bool high;
  ExtremeKind extreme;
  float x, y;         // the point
  bool connector;     // dotted line from the predicted point (px, py) to this one
  float px, py;
  float labelX;       // label center
  float line1, line2; // baselines of the time and height lines
  std::string time;   // "15:42"
  std::string height; // "7.2 ft" or "12.4* ft"
};

struct Chart {
  Scale scale;
  std::vector<GridLevel> levels;  // every grid step inside the range, 0 included
  std::vector<Tick> ticks;        // 06, 12 and 18 on both days
  float dividerX = 0;
  float labelRow = 0;             // baseline of the hour and day labels
  std::string day1, day2;
  float day1X = 0, day2X = 0;
  std::string axisTitle;          // "Height above MLLW (ft)"
  bool hasMsl = false;
  float mslY = 0;
  float zeroY = 0;
  Polyline curve, observed, etss; // plot coordinates
  std::vector<HiloView> hilo;
};

std::string unitLabel(Units units);
// "7.2 ft" (one decimal, never "-0.0"); with mark "*", "7.2* ft"
std::string formatHeight(double value, Units units, const char* mark = "");
double defaultGridStep(Units units);
ExtremeKind extremeKind(double value, const ChartOptions& options);

// The highs and lows to label: observed once clear in the readings (and the latest reading at least
// 30 minutes after it); otherwise, when the ETSS curve is shown, its high/low; otherwise the prediction.
Extremes shownExtremes(const Points& hilo, const Points& observations, const Points& etss);
// Whether to show the ETSS curve: at some predicted high or low still ahead, the ETSS curve's differs
// from the prediction by at least `threshold` (either way)
bool etssShown(const Points& hilo, const Points& etss, int64_t now, double threshold);

Scale makeScale(const ChartData& data, const ChartOptions& options, const Geometry& g);
std::vector<double> gridLevels(const Scale& scale, double step);
Chart buildChart(const ChartData& data, const ChartOptions& options, const Geometry& g);

// Width of the past part of the plot at `now` (0 before the window, full width after it)
float pastWidth(const Scale& scale, int64_t now);

struct Overlay {
  bool visible = false;
  float x = 0, y = 0;
  double value = 0;
  bool rising = false;
  std::string label;  // "↑ 7.2 ft"
  float labelX = 0, labelY = 0;  // baseline
  bool anchorEnd = false;        // label ends at labelX (near the right edge) rather than starting there
};
// Where the now-overlay goes. The height is the latest observation (`latest`, t = 0 for none) if
// under an hour old, else the predicted curve's; the arrow follows the curve.
Overlay overlayState(const Scale& scale, const Points& curve, int64_t now, Units units, const Point& latest,
                     const Geometry& g);

// A label's box (top < bottom)
struct Box {
  float left = 0, top = 0, right = 0, bottom = 0;
};
// The top for a label box spanning left…right, `height` tall: `top` if it overlaps none of
// `obstacles`, else the nearest top (above or below an obstacle, `gap` apart) that overlaps none and
// stays within minTop…maxTop. `top` if there is no such place. (The now label steps out of the way
// of a high or low's labels; MMM-TideChartSVG lets them overlap.)
float clearTop(float left, float right, float top, float height, const std::vector<Box>& obstacles, float gap,
               float minTop, float maxTop);

// "Observations not updated since Mon 08:12" when the latest reading is over 6 hours old, else ""
std::string observationNote(int64_t latest, int64_t now, const TimeZone& zone);

}  // namespace tide
