// The chart's pixels: colors where MMM-TideChartSVG's CSS puts them, and redrawing only the strip
// around "now" giving the same picture as a full redraw.
#include <unity.h>

#include <cstdlib>
#include <vector>

#include "../fake_noaa.h"
#include "chart_raster.h"

using namespace tide;

void setUp() {}
void tearDown() {}

static const Geometry G;
static const RasterStyle STYLE;

struct Fixture {
  ChartData data;
  ChartOptions options;
  Chart chart;
  std::vector<uint16_t> pixels;
  PixelBuffer buffer;

  explicit Fixture(bool msl = false) {
    std::string error;
    options.zone.parse("PST8PDT,M3.2.0,M11.1.0", error);
    options.hasMeanSeaLevel = msl;
    options.meanSeaLevel = 6.78;
    data.window = ChartWindow{utcMs(2026, 11, 9, 8, 0), utcMs(2026, 11, 10, 8, 0), utcMs(2026, 11, 11, 8, 0)};
    parsePredictions(fixture("curve-9445958.json"), data.curve, error);
    Points hilo;
    parsePredictions(fixture("hilo-9445958.json"), hilo, error);
    data.hilo = shownExtremes(hilo, {}, {});
    chart = buildChart(data, options, G);
    pixels.assign(static_cast<size_t>(G.width * G.height), 0);
    buffer = PixelBuffer{pixels.data(), static_cast<int>(G.width), static_cast<int>(G.height)};
  }

  Overlay overlay(int64_t now) const { return overlayState(chart.scale, data.curve, now, Units::English, Point{}, G); }
  void render(int64_t now, int x0 = 0, int x1 = 400) { renderChart(chart, overlay(now), now, STYLE, buffer, x0, x1); }
  uint32_t at(float plotX, float y) const {
    return rgb888(pixels[static_cast<int>(y) * buffer.width + static_cast<int>(plotX + chart.scale.gutter)]);
  }
};

static int channel(uint32_t c, int shift) { return (c >> shift) & 0xff; }

static void test_rgb565_round_trip() {
  TEST_ASSERT_EQUAL_HEX32(0xffffff, rgb888(rgb565(0xffffff)));
  TEST_ASSERT_EQUAL_HEX32(0x000000, rgb888(rgb565(0x000000)));
  TEST_ASSERT_EQUAL_HEX16(0xf800, rgb565(0xff0000));
}

// Monday 13:44 UTC high (11.557 ft): the curve's top on day one
static void test_curve_is_grey_in_the_past_and_blue_ahead() {
  Fixture f;
  const int64_t high = utcMs(2026, 11, 9, 13, 44);
  const float x = f.chart.scale.xOf(high);
  const float y = f.chart.scale.yOf(11.557);
  f.render(high + 6 * HOUR_MS);  // the high is past
  uint32_t past = f.at(x, y);
  TEST_ASSERT_TRUE(channel(past, 16) > 0x30 && std::abs(channel(past, 16) - channel(past, 0)) < 8);  // grey
  f.render(high - 6 * HOUR_MS);  // still ahead
  uint32_t ahead = f.at(x, y);
  TEST_ASSERT_TRUE(channel(ahead, 0) > channel(ahead, 16) + 0x20);  // blue
}

static void test_background_above_the_curve_and_shading_below() {
  Fixture f;
  const int64_t now = f.data.window.start;
  f.render(now);
  const float x = f.chart.scale.xOf(utcMs(2026, 11, 9, 13, 44));
  TEST_ASSERT_EQUAL_HEX32(0x000000, f.at(x, 2));
  const uint32_t shade = f.at(x, f.chart.scale.yOf(9));
  TEST_ASSERT_TRUE(channel(shade, 0) > 0x30);
  // Fading toward the bottom
  const uint32_t lower = f.at(x, f.chart.scale.yOf(2.5));
  TEST_ASSERT_TRUE(channel(lower, 0) < channel(shade, 0));
}

static void test_past_shading_is_fainter() {
  Fixture f;
  const float x = f.chart.scale.xOf(utcMs(2026, 11, 9, 13, 44));
  const float y = f.chart.scale.yOf(9);
  f.render(f.data.window.start);
  const int ahead = channel(f.at(x, y), 0);
  f.render(f.data.window.end - HOUR_MS);
  const int past = channel(f.at(x, y), 0);
  TEST_ASSERT_TRUE(past < ahead);
  TEST_ASSERT_TRUE(past > 0);
}

static void test_with_msl_sand_below_and_blue_above() {
  Fixture f(true);
  f.render(f.data.window.start);
  // Tuesday 07:03 UTC (Mon 23:03 PST) low: -1.494 ft, well below MSL
  const float lowX = f.chart.scale.xOf(utcMs(2026, 11, 10, 7, 3));
  const uint32_t sand = f.at(lowX, f.chart.scale.yOf(1));
  TEST_ASSERT_TRUE(channel(sand, 16) > channel(sand, 0));
  const float highX = f.chart.scale.xOf(utcMs(2026, 11, 9, 13, 44));
  const uint32_t blue = f.at(highX, f.chart.scale.yOf(10));
  TEST_ASSERT_TRUE(channel(blue, 0) > channel(blue, 16));
  // Nothing between the high and MSL's far side: below MSL under a high stays black
  TEST_ASSERT_EQUAL_HEX32(0x000000, f.at(highX, f.chart.scale.yOf(3)) & 0xf0f0f0);
}

static void test_zero_line() {
  Fixture f;
  f.render(f.data.window.start);
  const uint32_t zero = f.at(5, f.chart.zeroY);
  TEST_ASSERT_TRUE(channel(zero, 16) > 0x60);
}

static void test_strip_redraw_matches_full_redraw() {
  Fixture f(true);
  const int64_t before = utcMs(2026, 11, 9, 20, 0);
  const int64_t after = before + 10 * MINUTE_MS;
  f.render(before);
  int x0 = 0, x1 = 0;
  changedColumns(f.chart, f.overlay(before), f.overlay(after), STYLE, x0, x1);
  TEST_ASSERT_TRUE(x1 > x0);
  TEST_ASSERT_TRUE(x1 - x0 < 40);
  f.render(after, x0, x1);
  const std::vector<uint16_t> strip = f.pixels;
  f.render(after);
  TEST_ASSERT_EQUAL_HEX16_ARRAY(f.pixels.data(), strip.data(), f.pixels.size());
}

static void test_etss_line_is_dashed() {
  Fixture f;
  for (const Point& p : f.data.curve) f.data.etss.push_back({p.t, p.v + 1.5, 0});
  f.chart = buildChart(f.data, f.options, G);
  f.render(f.data.window.start);
  // Along a stretch of the dashed line, some pixels are red and some aren't
  int red = 0, other = 0;
  for (int i = 0; i < 40; i++) {
    const PixelPoint& p = f.chart.etss[200 + i];
    const uint32_t c = f.at(p.x, p.y);
    (channel(c, 16) > channel(c, 0) + 0x20 ? red : other)++;
  }
  TEST_ASSERT_TRUE(red > 5);
  TEST_ASSERT_TRUE(other > 5);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_rgb565_round_trip);
  RUN_TEST(test_curve_is_grey_in_the_past_and_blue_ahead);
  RUN_TEST(test_background_above_the_curve_and_shading_below);
  RUN_TEST(test_past_shading_is_fainter);
  RUN_TEST(test_with_msl_sand_below_and_blue_above);
  RUN_TEST(test_zero_line);
  RUN_TEST(test_strip_redraw_matches_full_redraw);
  RUN_TEST(test_etss_line_is_dashed);
  return UNITY_END();
}
