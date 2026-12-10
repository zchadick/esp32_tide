// Ported from MMM-TideChartSVG tests/chartSvg.test.js, with the module's geometry (400 × 400), so
// positions can be checked against the same numbers. SVG-only checks (markup, ids, element counts)
// have no counterpart here.
#include <unity.h>

#include <cmath>

#include "../fake_noaa.h"
#include "chart_model.h"

using namespace tide;

void setUp() {}
void tearDown() {}

static const int64_t MIN = MINUTE_MS;

static Points predictions(const char* name) {
  Points out;
  std::string error;
  parsePredictions(fixture(name), out, error);
  return out;
}

static Points observations() {
  Points out;
  std::string error;
  parseObservations(fixture("obs-9445958.json"), out, error);
  return out;
}

static Extremes asShown(const Points& hilo) { return shownExtremes(hilo, {}, {}); }

static ChartData DATA() {
  ChartData d;
  d.window = ChartWindow{utcMs(2026, 11, 9, 8, 0), utcMs(2026, 11, 10, 8, 0), utcMs(2026, 11, 11, 8, 0)};
  d.curve = predictions("curve-9445958.json");
  d.hilo = asShown(predictions("hilo-9445958.json"));
  return d;
}

static ChartOptions OPTS() {
  ChartOptions o;
  std::string error;
  o.zone.parse("PST8PDT,M3.2.0,M11.1.0", error);
  return o;
}

static const Geometry G;

static const HiloView* labelAt(const Chart& c, int64_t t) {
  for (const HiloView& h : c.hilo) if (h.t == t) return &h;
  return nullptr;
}

// --- Structure ---

static void test_curve_spans_the_plot_inside_the_gutter() {
  const Chart c = buildChart(DATA(), OPTS(), G);
  TEST_ASSERT_EQUAL_FLOAT(356, c.scale.plotWidth);
  TEST_ASSERT_EQUAL_FLOAT(44, c.scale.gutter);
  TEST_ASSERT_EQUAL_FLOAT(0, c.curve.front().x);
  TEST_ASSERT_EQUAL_FLOAT(356, c.curve.back().x);
  TEST_ASSERT_EQUAL(481, c.curve.size());
}

// --- Height axis ---

static void test_height_range_always_includes_0() {
  ChartData d = DATA();
  for (Point& p : d.curve) p.v += 5;
  for (Extreme& e : d.hilo) e.shown.v += 5;
  const Chart c = buildChart(d, OPTS(), G);
  TEST_ASSERT_EQUAL_DOUBLE(0, c.scale.min);
  TEST_ASSERT_FLOAT_WITHIN(0.1, c.scale.bottom, c.zeroY);
}

static void test_height_range_includes_mean_sea_level() {
  ChartOptions o = OPTS();
  o.hasMeanSeaLevel = true;
  o.meanSeaLevel = 20;
  TEST_ASSERT_EQUAL_DOUBLE(20, buildChart(DATA(), o, G).scale.max);
}

static void test_axis_title_names_datum_and_units() {
  TEST_ASSERT_EQUAL_STRING("Height above MLLW (ft)", buildChart(DATA(), OPTS(), G).axisTitle.c_str());
  ChartOptions o = OPTS();
  o.units = Units::Metric;
  o.datum = "MSL";
  TEST_ASSERT_EQUAL_STRING("Height above MSL (m)", buildChart(DATA(), o, G).axisTitle.c_str());
}

static std::string numbers(const Chart& c) {
  std::string out;
  for (const GridLevel& l : c.levels) out += (out.empty() ? "" : ",") + l.label;
  return out;
}

static void test_grid_step_default_or_configured() {
  TEST_ASSERT_EQUAL_DOUBLE(2, defaultGridStep(Units::English));
  TEST_ASSERT_EQUAL_DOUBLE(0.5, defaultGridStep(Units::Metric));
  TEST_ASSERT_EQUAL_STRING("0,2,4,6,8,10", numbers(buildChart(DATA(), OPTS(), G)).c_str());
  ChartOptions five = OPTS();
  five.gridStep = 5;
  TEST_ASSERT_EQUAL_STRING("0,5,10", numbers(buildChart(DATA(), five, G)).c_str());
  ChartData metric = DATA();
  for (Point& p : metric.curve) p.v *= 0.3048;
  for (Extreme& e : metric.hilo) e.shown.v *= 0.3048;
  ChartOptions m = OPTS();
  m.units = Units::Metric;
  TEST_ASSERT_EQUAL_STRING("0.0,0.5,1.0,1.5,2.0,2.5,3.0,3.5", numbers(buildChart(metric, m, G)).c_str());
}

static void test_grid_six_hour_ticks() {
  const Chart c = buildChart(DATA(), OPTS(), G);
  TEST_ASSERT_EQUAL(6, c.ticks.size());
  const char* hours[] = {"06", "12", "18", "06", "12", "18"};
  for (int i = 0; i < 6; i++) TEST_ASSERT_EQUAL_STRING(hours[i], c.ticks[i].label.c_str());
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 9, 14, 0), c.ticks[0].t);  // 06:00 PST
}

// --- MSL ---

static void test_mean_sea_level_line() {
  ChartOptions o = OPTS();
  TEST_ASSERT_FALSE(buildChart(DATA(), o, G).hasMsl);
  o.hasMeanSeaLevel = true;
  o.meanSeaLevel = 6.78;
  const Chart c = buildChart(DATA(), o, G);
  TEST_ASSERT_TRUE(c.hasMsl);
  TEST_ASSERT_FLOAT_WITHIN(0.01, c.scale.yOf(6.78), c.mslY);
}

// --- Highs, lows and extremes ---

static void test_high_and_low_labels() {
  const Chart c = buildChart(DATA(), OPTS(), G);
  int highs = 0, lows = 0;
  for (const HiloView& h : c.hilo) (h.high ? highs : lows)++;
  TEST_ASSERT_EQUAL(4, highs);
  TEST_ASSERT_EQUAL(4, lows);
  TEST_ASSERT_EQUAL_STRING("05:44", c.hilo[0].time.c_str());
  TEST_ASSERT_EQUAL_STRING("11.6 ft", c.hilo[0].height.c_str());
  TEST_ASSERT_NOT_NULL(labelAt(c, utcMs(2026, 11, 10, 7, 3)));
}

static void test_labels_stay_inside_the_plot() {
  for (const HiloView& h : buildChart(DATA(), OPTS(), G).hilo) {
    TEST_ASSERT_TRUE(h.labelX >= 22 && h.labelX <= 334);
  }
}

static void test_extremes_strictly_outside_the_range() {
  ChartOptions o = OPTS();
  o.hasExtremeRange = true;
  o.extremeLow = -3;
  o.extremeHigh = 13;
  TEST_ASSERT_TRUE(extremeKind(13.1, o) == ExtremeKind::High);
  TEST_ASSERT_TRUE(extremeKind(13.0, o) == ExtremeKind::None);
  TEST_ASSERT_TRUE(extremeKind(-3.0, o) == ExtremeKind::None);
  TEST_ASSERT_TRUE(extremeKind(-3.1, o) == ExtremeKind::Low);
  TEST_ASSERT_TRUE(extremeKind(-9, OPTS()) == ExtremeKind::None);

  o.extremeLow = -1.5;
  o.extremeHigh = 11.6;
  const Chart c = buildChart(DATA(), o, G);
  int high = 0, low = 0;
  for (const HiloView& h : c.hilo) {
    if (h.extreme == ExtremeKind::High) {
      high++;
      TEST_ASSERT_EQUAL_STRING("06:24", h.time.c_str());  // 11.895
    }
    if (h.extreme == ExtremeKind::Low) low++;  // -1.545; -1.494 isn't
  }
  TEST_ASSERT_EQUAL(1, high);
  TEST_ASSERT_EQUAL(1, low);
}

// --- X-axis ---

static void test_day_names_and_divider() {
  const Chart c = buildChart(DATA(), OPTS(), G);
  TEST_ASSERT_EQUAL_STRING("Mon", c.day1.c_str());
  TEST_ASSERT_EQUAL_STRING("Tue", c.day2.c_str());
  TEST_ASSERT_EQUAL_FLOAT(4, c.day1X);
  TEST_ASSERT_EQUAL_FLOAT(182, c.day2X);
  TEST_ASSERT_EQUAL_FLOAT(394, c.labelRow);
  TEST_ASSERT_EQUAL_FLOAT(178, c.dividerX);
}

// --- Overlay ---

static void test_heights_format_to_one_decimal() {
  TEST_ASSERT_EQUAL_STRING("7.2 ft", formatHeight(7.249, Units::English).c_str());
  TEST_ASSERT_EQUAL_STRING("0.0 ft", formatHeight(-0.04, Units::English).c_str());
  TEST_ASSERT_EQUAL_STRING("2.3 m", formatHeight(2.25, Units::Metric).c_str());
  TEST_ASSERT_EQUAL_STRING("0.0* m", formatHeight(-0.04, Units::Metric, "*").c_str());
}

static void test_overlay_interpolated_height_and_arrow() {
  const ChartData d = DATA();
  const Chart c = buildChart(d, OPTS(), G);
  const Overlay o = overlayState(c.scale, d.curve, utcMs(2026, 11, 9, 8, 3), Units::English, Point{}, G);
  TEST_ASSERT_TRUE(o.visible);
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, (0.286 + 0.479) / 2, o.value);
  TEST_ASSERT_TRUE(o.rising);
  TEST_ASSERT_EQUAL_STRING("\xE2\x86\x91 0.4 ft", o.label.c_str());
  TEST_ASSERT_EQUAL_FLOAT(o.x + 11, o.labelX);
  const Overlay falling = overlayState(c.scale, d.curve, utcMs(2026, 11, 9, 15, 0), Units::English, Point{}, G);
  TEST_ASSERT_FALSE(falling.rising);
  TEST_ASSERT_EQUAL(0, falling.label.find("\xE2\x86\x93 "));
}

static void test_overlay_hidden_outside_and_flips_near_the_right_edge() {
  const ChartData d = DATA();
  const Chart c = buildChart(d, OPTS(), G);
  TEST_ASSERT_FALSE(overlayState(c.scale, d.curve, d.window.start - 1, Units::English, Point{}, G).visible);
  TEST_ASSERT_FALSE(overlayState(c.scale, d.curve, d.window.end + 1, Units::English, Point{}, G).visible);
  TEST_ASSERT_TRUE(overlayState(c.scale, d.curve, d.window.end - MIN, Units::English, Point{}, G).anchorEnd);
}

static void test_past_width() {
  const ChartData d = DATA();
  const Chart c = buildChart(d, OPTS(), G);
  TEST_ASSERT_EQUAL_FLOAT(0, pastWidth(c.scale, d.window.start - 1000));
  TEST_ASSERT_EQUAL_FLOAT(178, pastWidth(c.scale, d.window.mid));
  TEST_ASSERT_EQUAL_FLOAT(356, pastWidth(c.scale, d.window.end + 1000));
}

// --- Observed water level ---

static void test_shown_extremes_observed_once_clear() {
  const ChartData d = DATA();
  const Points hilo = predictions("hilo-9445958.json");
  const Extremes shown = shownExtremes(hilo, observations(), {});
  TEST_ASSERT_EQUAL(8, shown.size());
  const int64_t times[] = {utcMs(2026, 11, 9, 13, 36), utcMs(2026, 11, 9, 18, 54), utcMs(2026, 11, 10, 0, 18)};
  const double values[] = {12.608, 7.651, 11.834};
  for (int i = 0; i < 3; i++) {
    TEST_ASSERT_EQUAL_INT64(times[i], shown[i].shown.t);
    TEST_ASSERT_DOUBLE_WITHIN(1e-6, values[i], shown[i].shown.v);
    TEST_ASSERT_EQUAL(hilo[i].type, shown[i].shown.type);
    TEST_ASSERT_TRUE(shown[i].hasPredicted);
  }
  TEST_ASSERT_EQUAL_INT64(hilo[0].t, shown[0].predicted.t);
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, hilo[0].v, shown[0].predicted.v);
  // 07:03 UTC low: the readings end at 07:00, still falling, so it stays predicted, as do later ones
  for (size_t i = 3; i < shown.size(); i++) {
    TEST_ASSERT_FALSE(shown[i].hasPredicted);
    TEST_ASSERT_EQUAL_INT64(hilo[i].t, shown[i].shown.t);
  }
  for (const Extreme& e : shownExtremes(hilo, {}, {})) TEST_ASSERT_FALSE(e.hasPredicted);
}

static void test_observed_high_needs_30_minutes_after_it() {
  const Points hilo = predictions("hilo-9445958.json");
  const Points high{hilo[0]};
  const Points obs = observations();
  const int64_t peak = utcMs(2026, 11, 9, 13, 36);
  auto upTo = [&](int64_t end) {
    Points out;
    for (const Point& p : obs) if (p.t <= end) out.push_back(p);
    return out;
  };
  TEST_ASSERT_FALSE(shownExtremes(high, upTo(peak + 24 * MIN), {})[0].hasPredicted);
  TEST_ASSERT_EQUAL_INT64(peak, shownExtremes(high, upTo(peak + 30 * MIN), {})[0].shown.t);
}

static void test_no_observed_value_without_a_turn() {
  const Point high = predictions("hilo-9445958.json")[0];
  Points rising;
  for (int64_t t = high.t - 90 * MIN; t <= high.t + 90 * MIN; t += 6 * MIN) rising.push_back({t, static_cast<double>((t - high.t) / MIN), 0});
  TEST_ASSERT_FALSE(shownExtremes({high}, rising, {})[0].hasPredicted);
}

static void test_observed_line_and_range() {
  ChartData d = DATA();
  d.observations = observations();
  TEST_ASSERT_EQUAL(d.observations.size(), buildChart(d, OPTS(), G).observed.size());
  TEST_ASSERT_EQUAL(0, buildChart(DATA(), OPTS(), G).observed.size());
  double top = 0;
  for (Point& p : d.observations) top = std::max(top, p.v += 10);
  TEST_ASSERT_EQUAL_DOUBLE(top, buildChart(d, OPTS(), G).scale.max);
}

static void test_observed_connector_and_outer_labels() {
  ChartData d = DATA();
  d.observations = observations();
  d.hilo = shownExtremes(predictions("hilo-9445958.json"), d.observations, {});
  const Chart c = buildChart(d, OPTS(), G);
  int connectors = 0;
  for (const HiloView& h : c.hilo) connectors += h.connector;
  TEST_ASSERT_EQUAL(3, connectors);
  const Scale& s = c.scale;
  // 13:36 high, observed 12.6 above predicted 11.6: label above the observed point
  TEST_ASSERT_FLOAT_WITHIN(0.1, s.yOf(12.608) - 6, c.hilo[0].line2);
  TEST_ASSERT_EQUAL_STRING("12.6 ft", c.hilo[0].height.c_str());
  // 18:54 low, observed 7.7 above predicted 7.0: label below the predicted (lower) point
  TEST_ASSERT_FLOAT_WITHIN(0.1, s.yOf(7.015) + 30, c.hilo[1].line2);
  TEST_ASSERT_FLOAT_WITHIN(0.1, s.xOf(utcMs(2026, 11, 9, 13, 44)), c.hilo[0].px);
  TEST_ASSERT_FLOAT_WITHIN(0.1, s.yOf(11.557), c.hilo[0].py);
  TEST_ASSERT_FLOAT_WITHIN(0.1, s.yOf(12.608), c.hilo[0].y);
}

static void test_high_observed_below_prediction_labeled_above_predicted() {
  ChartData d = DATA();
  Extreme high = d.hilo[0];
  high.shown.v = 10;
  high.hasPredicted = true;
  high.predicted = Point{high.shown.t, 11.557, 0};
  d.hilo = {high};
  const Chart c = buildChart(d, OPTS(), G);
  TEST_ASSERT_FLOAT_WITHIN(0.1, c.scale.yOf(11.557) - 6, c.hilo[0].line2);
}

static void test_badges_follow_the_shown_value() {
  ChartData d = DATA();
  d.hilo = shownExtremes(predictions("hilo-9445958.json"), observations(), {});
  ChartOptions o = OPTS();
  o.hasExtremeRange = true;
  o.extremeLow = -3;
  o.extremeHigh = 12;
  TEST_ASSERT_TRUE(buildChart(d, o, G).hilo[0].extreme == ExtremeKind::High);
}

static void test_overlay_current_value_observed_if_fresh() {
  const ChartData d = DATA();
  const Chart c = buildChart(d, OPTS(), G);
  const int64_t now = utcMs(2026, 11, 9, 15, 0);
  const Overlay predicted = overlayState(c.scale, d.curve, now, Units::English, Point{}, G);
  const Overlay fresh = overlayState(c.scale, d.curve, now, Units::English, Point{now - 20 * MIN, 12.34, 0}, G);
  TEST_ASSERT_EQUAL_DOUBLE(12.34, fresh.value);
  TEST_ASSERT_EQUAL_STRING("\xE2\x86\x93 12.3 ft", fresh.label.c_str());
  TEST_ASSERT_FLOAT_WITHIN(1e-3, c.scale.yOf(12.34), fresh.y);
  const Overlay old = overlayState(c.scale, d.curve, now, Units::English, Point{now - 61 * MIN, 12.34, 0}, G);
  TEST_ASSERT_EQUAL_DOUBLE(predicted.value, old.value);
}

static void test_note_when_observations_are_over_6_hours_old() {
  const TimeZone zone = OPTS().zone;
  const int64_t latest = utcMs(2026, 11, 9, 16, 12);
  TEST_ASSERT_EQUAL_STRING("", observationNote(latest, latest + 6 * 60 * MIN, zone).c_str());
  TEST_ASSERT_EQUAL_STRING("Observations not updated since Mon 08:12", observationNote(latest, latest + 6 * 60 * MIN + 1, zone).c_str());
  TEST_ASSERT_EQUAL_STRING("", observationNote(0, latest, zone).c_str());
}

// --- ETSS ---

static Points etssCurve(double offset) {
  Points out;
  for (const Point& p : predictions("curve-9445958.json")) out.push_back({p.t, p.v + offset, 0});
  return out;
}

static void test_shown_extremes_etss_where_nothing_is_observed() {
  const Points hilo = predictions("hilo-9445958.json");
  const Points etss = etssCurve(1.5);
  const Extremes only = shownExtremes(hilo, {}, etss);
  for (size_t i = 0; i < only.size(); i++) {
    TEST_ASSERT_TRUE(only[i].etss);
    TEST_ASSERT_EQUAL_DOUBLE(hilo[i].v, only[i].predicted.v);
    TEST_ASSERT_DOUBLE_WITHIN(0.05, hilo[i].v + 1.5, only[i].shown.v);
  }
  const Extremes both = shownExtremes(hilo, observations(), etss);
  int marked = 0;
  for (const Extreme& e : both) marked += e.etss;
  TEST_ASSERT_EQUAL(5, marked);
  TEST_ASSERT_FALSE(both[0].etss);
}

static void test_etss_labels_star_connector_and_badges() {
  ChartData d = DATA();
  d.etss = etssCurve(1.5);
  d.hilo = shownExtremes(predictions("hilo-9445958.json"), {}, d.etss);
  ChartOptions o = OPTS();
  o.hasExtremeRange = true;
  o.extremeLow = -3;
  o.extremeHigh = 13;
  const Chart c = buildChart(d, o, G);
  TEST_ASSERT_EQUAL_STRING("13.1* ft", c.hilo[0].height.c_str());
  int stars = 0, connectors = 0, badges = 0;
  for (const HiloView& h : c.hilo) {
    stars += h.height.find("* ft") != std::string::npos;
    connectors += h.connector;
    badges += h.extreme == ExtremeKind::High;
  }
  TEST_ASSERT_EQUAL(8, stars);
  TEST_ASSERT_EQUAL(8, connectors);
  TEST_ASSERT_EQUAL(2, badges);
  TEST_ASSERT_EQUAL(d.etss.size(), c.etss.size());
  double top = 0;
  for (const Point& p : d.etss) top = std::max(top, p.v);
  TEST_ASSERT_EQUAL_DOUBLE(top, c.scale.max);
}

static void test_etss_shown_by_threshold() {
  const Points hilo = predictions("hilo-9445958.json");
  const int64_t start = utcMs(2026, 11, 9, 8, 0);
  TEST_ASSERT_TRUE(etssShown(hilo, etssCurve(1.5), start, 1.5));
  TEST_ASSERT_FALSE(etssShown(hilo, etssCurve(1.5), start, 1.6));
  TEST_ASSERT_TRUE(etssShown(hilo, etssCurve(-1.5), start, 1.5));
  TEST_ASSERT_FALSE(etssShown(hilo, etssCurve(1.5), hilo.back().t + 1, 1));
  const Point last = hilo.back();
  TEST_ASSERT_EQUAL('L', last.type);
  Points lowOnly;
  for (const Point& p : predictions("curve-9445958.json")) lowOnly.push_back({p.t, p.v + (std::llabs(p.t - last.t) <= 3 * 60 * MIN ? 2 : 0), 0});
  TEST_ASSERT_TRUE(etssShown(hilo, lowOnly, start, 1.9));
  TEST_ASSERT_FALSE(etssShown(hilo, etssCurve(1.5), start, 0));
  TEST_ASSERT_FALSE(etssShown(hilo, {}, start, 1));
}

static void test_now_label_steps_out_of_the_way_of_hilo_labels() {
  const std::vector<Box> labels = {{100, 40, 160, 60}, {100, 62, 160, 82}};  // a high's time and height
  // Clear of them: stays
  TEST_ASSERT_EQUAL_FLOAT(50, clearTop(170, 230, 50, 20, labels, 2, 0, 300));
  // Overlapping: the nearest clear place, here just below the height
  TEST_ASSERT_EQUAL_FLOAT(84, clearTop(150, 210, 70, 20, labels, 2, 0, 300));
  // Overlapping near the bottom of the room: above the time instead
  TEST_ASSERT_EQUAL_FLOAT(18, clearTop(150, 210, 70, 20, labels, 2, 0, 80));
  // No room either way: stays
  TEST_ASSERT_EQUAL_FLOAT(70, clearTop(150, 210, 70, 20, labels, 2, 30, 80));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_curve_spans_the_plot_inside_the_gutter);
  RUN_TEST(test_height_range_always_includes_0);
  RUN_TEST(test_height_range_includes_mean_sea_level);
  RUN_TEST(test_axis_title_names_datum_and_units);
  RUN_TEST(test_grid_step_default_or_configured);
  RUN_TEST(test_grid_six_hour_ticks);
  RUN_TEST(test_mean_sea_level_line);
  RUN_TEST(test_high_and_low_labels);
  RUN_TEST(test_labels_stay_inside_the_plot);
  RUN_TEST(test_extremes_strictly_outside_the_range);
  RUN_TEST(test_day_names_and_divider);
  RUN_TEST(test_heights_format_to_one_decimal);
  RUN_TEST(test_overlay_interpolated_height_and_arrow);
  RUN_TEST(test_overlay_hidden_outside_and_flips_near_the_right_edge);
  RUN_TEST(test_past_width);
  RUN_TEST(test_shown_extremes_observed_once_clear);
  RUN_TEST(test_observed_high_needs_30_minutes_after_it);
  RUN_TEST(test_no_observed_value_without_a_turn);
  RUN_TEST(test_observed_line_and_range);
  RUN_TEST(test_observed_connector_and_outer_labels);
  RUN_TEST(test_high_observed_below_prediction_labeled_above_predicted);
  RUN_TEST(test_badges_follow_the_shown_value);
  RUN_TEST(test_overlay_current_value_observed_if_fresh);
  RUN_TEST(test_note_when_observations_are_over_6_hours_old);
  RUN_TEST(test_shown_extremes_etss_where_nothing_is_observed);
  RUN_TEST(test_etss_labels_star_connector_and_badges);
  RUN_TEST(test_etss_shown_by_threshold);
  RUN_TEST(test_now_label_steps_out_of_the_way_of_hilo_labels);
  return UNITY_END();
}
