// Ported from MMM-TideChartSVG tests/noaa.test.js (URLs and parsing) and tests/subordinate.test.js.
// The fetch flows are in test_service.
#include <unity.h>

#include <cmath>

#include "../fake_noaa.h"
#include "noaa.h"
#include "recording.h"
#include "subordinate.h"
#include "tide_time.h"

using namespace tide;

void setUp() {}
void tearDown() {}

static StationQuery bremerton() {
  StationQuery q;
  q.stationID = "9445958";
  return q;
}

static Points parse(const std::string& name) {
  Points out;
  std::string error;
  TEST_ASSERT_TRUE_MESSAGE(parsePredictions(fixture(name), out, error), error.c_str());
  return out;
}

// --- URLs and parsing ---

static void test_urls_ask_for_utc_predictions_over_the_window() {
  const std::string curve = curveUrl(bremerton(), utcMs(2026, 11, 9, 8, 0), utcMs(2026, 11, 11, 8, 0));
  TEST_ASSERT_EQUAL(0, curve.find(std::string(API_BASE) + "?"));
  TEST_ASSERT_EQUAL_STRING("20261109%2008%3A00", sim::queryParam(curve, "begin_date").c_str());
  TEST_ASSERT_EQUAL_STRING("20261111%2008%3A00", sim::queryParam(curve, "end_date").c_str());
  TEST_ASSERT_EQUAL_STRING("9445958", sim::queryParam(curve, "station").c_str());
  TEST_ASSERT_EQUAL_STRING("predictions", sim::queryParam(curve, "product").c_str());
  TEST_ASSERT_EQUAL_STRING("MLLW", sim::queryParam(curve, "datum").c_str());
  TEST_ASSERT_EQUAL_STRING("gmt", sim::queryParam(curve, "time_zone").c_str());
  TEST_ASSERT_EQUAL_STRING("english", sim::queryParam(curve, "units").c_str());
  TEST_ASSERT_EQUAL_STRING("json", sim::queryParam(curve, "format").c_str());
  TEST_ASSERT_EQUAL_STRING("", sim::queryParam(curve, "interval").c_str());
  const std::string hilo = hiloUrl(bremerton(), utcMs(2026, 11, 9, 8, 0), utcMs(2026, 11, 11, 8, 0));
  TEST_ASSERT_EQUAL_STRING("hilo", sim::queryParam(hilo, "interval").c_str());
}

static void test_parses_the_6_minute_curve() {
  const Points curve = parse("curve-9445958.json");
  TEST_ASSERT_EQUAL(481, curve.size());
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 9, 8, 0), curve[0].t);
  TEST_ASSERT_EQUAL_DOUBLE(0.286, curve[0].v);
  TEST_ASSERT_EQUAL(0, curve[0].type);
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 11, 8, 0), curve[480].t);
}

static void test_parses_highs_and_lows_with_their_type() {
  const Points hilo = parse("hilo-9445958.json");
  TEST_ASSERT_EQUAL(8, hilo.size());
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 9, 13, 44), hilo[0].t);
  TEST_ASSERT_EQUAL_DOUBLE(11.557, hilo[0].v);
  TEST_ASSERT_EQUAL('H', hilo[0].type);
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 10, 7, 3), hilo[3].t);
  TEST_ASSERT_EQUAL_DOUBLE(-1.494, hilo[3].v);
  TEST_ASSERT_EQUAL('L', hilo[3].type);
}

static void test_noaa_error_responses_become_errors() {
  Points out;
  std::string error;
  TEST_ASSERT_FALSE(parsePredictions(fixture("error.json"), out, error));
  TEST_ASSERT_EQUAL_STRING("NOAA: The station is not a valid station or there is system error.", error.c_str());
  TEST_ASSERT_FALSE(parsePredictions("{}", out, error));
  TEST_ASSERT_EQUAL_STRING("NOAA: response has no predictions", error.c_str());
  TEST_ASSERT_FALSE(parsePredictions("<html>", out, error));
}

static void test_station_name_from_metadata() {
  TEST_ASSERT_EQUAL_STRING("https://api.tidesandcurrents.noaa.gov/mdapi/prod/webapi/stations/9445958.json",
                           stationUrl("9445958").c_str());
  TEST_ASSERT_EQUAL_STRING("Bremerton, WA", parseStationName(fixture("station-9445958.json")).c_str());
  TEST_ASSERT_EQUAL_STRING("Somewhere", parseStationName(R"({"stations":[{"name":"Somewhere"}]})").c_str());
  TEST_ASSERT_EQUAL_STRING("", parseStationName("{}").c_str());
}

static void test_offsets_say_whether_a_station_is_subordinate() {
  TEST_ASSERT_EQUAL_STRING("https://api.tidesandcurrents.noaa.gov/mdapi/prod/webapi/stations/9445882/tidepredoffsets.json",
                           offsetsUrl("9445882").c_str());
  bool sub = false;
  Offsets o;
  std::string error;
  TEST_ASSERT_TRUE(parseOffsets(fixture("offsets-9445882.json"), "9445882", sub, o, error));
  TEST_ASSERT_TRUE(sub);
  TEST_ASSERT_EQUAL_STRING("9447130", o.referenceID.c_str());
  TEST_ASSERT_EQUAL_DOUBLE(4, o.timeHigh);
  TEST_ASSERT_EQUAL_DOUBLE(5, o.timeLow);
  TEST_ASSERT_EQUAL_DOUBLE(1, o.ratioHigh);
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 1.02, o.ratioLow);  // ArduinoJson stores short decimals as float
  TEST_ASSERT_TRUE(parseOffsets(fixture("offsets-9445958.json"), "9445958", sub, o, error));
  TEST_ASSERT_FALSE(sub);  // Bremerton has its own predictions
}

static std::string replace(std::string text, const std::string& from, const std::string& to) {
  const size_t at = text.find(from);
  TEST_ASSERT_TRUE(at != std::string::npos);
  return text.replace(at, from.size(), to);
}

static void test_added_feet_and_incomplete_offsets_are_errors() {
  const std::string eagle = fixture("offsets-9445882.json");
  bool sub = false;
  Offsets o;
  std::string error;
  TEST_ASSERT_FALSE(parseOffsets(replace(eagle, "\"heightAdjustedType\": \"R\"", "\"heightAdjustedType\": \"A\""), "9445882", sub, o, error));
  TEST_ASSERT_TRUE(error.find("Station 9445882 is a subordinate station whose heights are corrected by adding a fixed amount to reference station 9447130's (\"A\" offsets).") == 0);
  TEST_ASSERT_FALSE(parseOffsets(replace(eagle, "\"heightOffsetLowTide\": 1.02", "\"heightOffsetLowTide\": null"), "9445882", sub, o, error));
  TEST_ASSERT_TRUE(error.find("incomplete tide-prediction offsets") != std::string::npos);
  TEST_ASSERT_FALSE(parseOffsets(replace(eagle, "\"refStationId\": \"9447130\"", "\"refStationId\": \"\""), "9445882", sub, o, error));
  TEST_ASSERT_TRUE(error.find("incomplete tide-prediction offsets") != std::string::npos);
}

static void test_observation_url_from_start_to_now() {
  const std::string url = observationUrl(bremerton(), utcMs(2026, 11, 9, 8, 0), utcMs(2026, 11, 10, 7, 0));
  TEST_ASSERT_EQUAL_STRING("water_level", sim::queryParam(url, "product").c_str());
  TEST_ASSERT_EQUAL_STRING("20261109%2008%3A00", sim::queryParam(url, "begin_date").c_str());
  TEST_ASSERT_EQUAL_STRING("20261110%2007%3A00", sim::queryParam(url, "end_date").c_str());
  TEST_ASSERT_EQUAL_STRING("9445958", sim::queryParam(url, "station").c_str());
  TEST_ASSERT_EQUAL_STRING("MLLW", sim::queryParam(url, "datum").c_str());
  TEST_ASSERT_EQUAL_STRING("gmt", sim::queryParam(url, "time_zone").c_str());
}

static void test_parses_observations_skipping_empty_readings() {
  Points obs;
  std::string error;
  TEST_ASSERT_TRUE(parseObservations(fixture("obs-9445958.json"), obs, error));
  TEST_ASSERT_EQUAL(231, obs.size());
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 9, 8, 0), obs[0].t);
  TEST_ASSERT_EQUAL_DOUBLE(1.253, obs[0].v);
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 10, 7, 0), obs[230].t);
  const char* gappy = R"({"data":[{"t":"2026-11-09 08:00","v":"1.5"},{"t":"2026-11-09 08:06","v":""},{"t":"2026-11-09 08:12","v":"1.7"}]})";
  TEST_ASSERT_TRUE(parseObservations(gappy, obs, error));
  TEST_ASSERT_EQUAL(2, obs.size());
  TEST_ASSERT_EQUAL_DOUBLE(1.7, obs[1].v);
}

static void test_station_without_observations_is_an_error() {
  Points obs;
  std::string error;
  TEST_ASSERT_FALSE(parseObservations(fixture("obs-error.json"), obs, error));
  TEST_ASSERT_EQUAL_STRING("NOAA: There is no MLLW for the station: 9445882", error.c_str());
  TEST_ASSERT_FALSE(parseObservations("{}", obs, error));
  TEST_ASSERT_EQUAL_STRING("NOAA: response has no water level data", error.c_str());
}

static void test_recording_names() {
  TEST_ASSERT_EQUAL_STRING("station-9445958.json", sim::recordingName(stationUrl("9445958")).c_str());
  TEST_ASSERT_EQUAL_STRING("offsets-9445958.json", sim::recordingName(offsetsUrl("9445958")).c_str());
  TEST_ASSERT_EQUAL_STRING("curve-9445958.json", sim::recordingName(curveUrl(bremerton(), 0, 1)).c_str());
  TEST_ASSERT_EQUAL_STRING("hilo-9445958.json", sim::recordingName(hiloUrl(bremerton(), 0, 1)).c_str());
  TEST_ASSERT_EQUAL_STRING("obs-9445958.json", sim::recordingName(observationUrl(bremerton(), 0, 1)).c_str());
  TEST_ASSERT_EQUAL_STRING("", sim::recordingName("https://example.com/").c_str());
  TEST_ASSERT_EQUAL_STRING("etss-master.csv", sim::recordingName("https://slosh.nws.noaa.gov/etsurge2.0/datafiles/master.csv").c_str());
  TEST_ASSERT_EQUAL_STRING("etss-9447130.json",
                           sim::recordingName("https://slosh.nws.noaa.gov/etsurge2.0/fixed/php/getData.php", "st=9447130").c_str());
  TEST_ASSERT_EQUAL_STRING("", sim::recordingName("https://slosh.nws.noaa.gov/etsurge2.0/fixed/php/getData.php").c_str());
}

// --- Subordinate stations ---

static const int64_t H = HOUR_MS;
static const int64_t MIN = MINUTE_MS;

// A made-up parent: high 10 ft at 0 h, low 2 ft at 6 h, high 10 ft at 12 h; a curve point every hour.
static Points HILO() { return {{0, 10, 'H'}, {6 * H, 2, 'L'}, {12 * H, 10, 'H'}}; }
static double parent(double h) { return 6 + 4 * std::cos(M_PI * h / 6); }
static Points CURVE() {
  Points out;
  for (int h = 0; h <= 12; h++) out.push_back({h * H, parent(h), 0});
  return out;
}
// Exaggerated corrections so the blend is easy to see: highs +10 min ×1, lows +30 min ×2
static Offsets OFFSETS() {
  Offsets o;
  o.timeHigh = 10;
  o.timeLow = 30;
  o.ratioHigh = 1;
  o.ratioLow = 2;
  return o;
}

static Points model(int64_t start, int64_t end) {
  Points out;
  std::string error;
  TEST_ASSERT_TRUE_MESSAGE(modelCurve(CURVE(), HILO(), OFFSETS(), start, end, out, error), error.c_str());
  return out;
}

static const Point* findAt(const Points& points, int64_t t) {
  for (const Point& p : points) {
    if (std::llabs(p.t - t) <= 1) return &p;
  }
  return nullptr;
}

static void test_at_a_high_and_a_low_the_point_gets_that_correction() {
  const Points curve = model(10 * MIN, 12 * H);
  TEST_ASSERT_EQUAL_INT64(10 * MIN, curve[0].t);
  TEST_ASSERT_EQUAL_DOUBLE(10, curve[0].v);
  const Point* low = findAt(curve, 6 * H + 30 * MIN);
  TEST_ASSERT_NOT_NULL(low);
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 4, low->v);
}

static void test_between_a_high_and_a_low_the_correction_is_blended_by_time() {
  const Points curve = model(10 * MIN, 12 * H);
  const Point* half = findAt(curve, 3 * H + 20 * MIN);
  TEST_ASSERT_NOT_NULL(half);
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 9, half->v);
  const Point* sixth = findAt(curve, H + static_cast<int64_t>(std::llround((10 + 20.0 / 6) * MIN)));
  TEST_ASSERT_NOT_NULL(sixth);
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, parent(1) * 7 / 6, sixth->v);
}

static void test_curve_starts_and_ends_at_the_window_edges() {
  const int64_t start = 2 * H, end = 10 * H;
  const Points curve = model(start, end);
  TEST_ASSERT_EQUAL_INT64(start, curve.front().t);
  TEST_ASSERT_EQUAL_INT64(end, curve.back().t);
  for (size_t i = 1; i < curve.size(); i++) TEST_ASSERT_TRUE(curve[i].t > curve[i - 1].t);
  const double t1 = H + (10 + 20.0 / 6) * MIN, v1 = parent(1) * 7 / 6;
  const double t2 = 2 * H + (10 + 40.0 / 6) * MIN, v2 = parent(2) * 8 / 6;
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, v1 + (v2 - v1) * (start - t1) / (t2 - t1), curve[0].v);
}

static void test_fails_when_the_parent_does_not_cover_the_window() {
  Points out;
  std::string error;
  TEST_ASSERT_FALSE(modelCurve(CURVE(), HILO(), OFFSETS(), 0, 12 * H, out, error));
  TEST_ASSERT_TRUE(error.find("don't cover the whole chart") != std::string::npos);
  TEST_ASSERT_FALSE(modelCurve(CURVE(), HILO(), OFFSETS(), H, 13 * H, out, error));
  TEST_ASSERT_FALSE(modelCurve({}, HILO(), OFFSETS(), H, 2 * H, out, error));
}

static void test_real_data_margin_covers_3_hour_offsets() {
  const Points refCurve = parse("curve-9447130.json");
  const Points refHilo = parse("hilo-9447130.json");
  const int64_t start = utcMs(2026, 11, 22, 8, 0), end = utcMs(2026, 11, 24, 8, 0);
  for (double shift : {180.0, -180.0}) {
    Offsets o;
    o.timeHigh = o.timeLow = shift;
    Points out;
    std::string error;
    TEST_ASSERT_TRUE_MESSAGE(modelCurve(refCurve, refHilo, o, start, end, out, error), error.c_str());
    TEST_ASSERT_EQUAL_INT64(start, out.front().t);
    TEST_ASSERT_EQUAL_INT64(end, out.back().t);
  }
}

static void test_correct_points_without_covering_a_window() {
  const Points corrected = correctPoints({{0, 11, 0}, {3 * H, 7, 0}}, HILO(), OFFSETS());
  TEST_ASSERT_EQUAL(2, corrected.size());
  TEST_ASSERT_EQUAL_INT64(10 * MIN, corrected[0].t);
  TEST_ASSERT_EQUAL_DOUBLE(11, corrected[0].v);
  TEST_ASSERT_EQUAL_INT64(3 * H + 20 * MIN, corrected[1].t);
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 10.5, corrected[1].v);
  TEST_ASSERT_EQUAL(0, correctPoints({{13 * H, 5, 0}}, HILO(), OFFSETS()).size());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_urls_ask_for_utc_predictions_over_the_window);
  RUN_TEST(test_parses_the_6_minute_curve);
  RUN_TEST(test_parses_highs_and_lows_with_their_type);
  RUN_TEST(test_noaa_error_responses_become_errors);
  RUN_TEST(test_station_name_from_metadata);
  RUN_TEST(test_offsets_say_whether_a_station_is_subordinate);
  RUN_TEST(test_added_feet_and_incomplete_offsets_are_errors);
  RUN_TEST(test_observation_url_from_start_to_now);
  RUN_TEST(test_parses_observations_skipping_empty_readings);
  RUN_TEST(test_station_without_observations_is_an_error);
  RUN_TEST(test_recording_names);
  RUN_TEST(test_at_a_high_and_a_low_the_point_gets_that_correction);
  RUN_TEST(test_between_a_high_and_a_low_the_correction_is_blended_by_time);
  RUN_TEST(test_curve_starts_and_ends_at_the_window_edges);
  RUN_TEST(test_fails_when_the_parent_does_not_cover_the_window);
  RUN_TEST(test_real_data_margin_covers_3_hour_offsets);
  RUN_TEST(test_correct_points_without_covering_a_window);
  return UNITY_END();
}
