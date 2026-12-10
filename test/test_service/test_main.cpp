// Ported from MMM-TideChartSVG tests/noaa.test.js (the fetch flows) and tests/fetchCycle.test.js
// (when to fetch), with a stand-in NOAA serving the fixtures and a fake clock.
#include <unity.h>

#include <cmath>

#include "../fake_noaa.h"
#include "tide_service.h"

using namespace tide;

void setUp() {}
void tearDown() {}

static const int64_t BREMERTON_NOW = utcMs(2026, 11, 9, 23, 30);       // Mon 15:30 PST
static const int64_t BREMERTON_OBS_NOW = utcMs(2026, 11, 10, 7, 0);    // Mon 23:00 PST (the observations' end)
static const int64_t EAGLE_NOW = utcMs(2026, 11, 22, 20, 0);
static const char* STATION_REQUEST = "/mdapi/";

struct Harness {
  FakeNoaa noaa;
  int64_t now;
  std::vector<std::string> logs;
  TideService service;

  Harness(const std::string& station, int64_t start, const std::string& datum = "MLLW")
      : now(start), service(settings(station, datum), noaa.http(), [this] { return now; },
                            [this](LogLevel, const std::string& m) { logs.push_back(m); }) {}

  static Settings settings(const std::string& station, const std::string& datum) {
    Settings s;
    s.query.stationID = station;
    s.query.datum = datum;
    std::string error;
    s.zone.parse("PST8PDT,M3.2.0,M11.1.0", error);
    return s;
  }

  int logged(const std::string& text) const {
    int n = 0;
    for (const std::string& l : logs) n += l.find(text) != std::string::npos;
    return n;
  }
};

static StationQuery query(const char* id) {
  StationQuery q;
  q.stationID = id;
  return q;
}

static Points parse(const std::string& name) {
  Points out;
  std::string error;
  parsePredictions(fixture(name), out, error);
  return out;
}

static void test_own_predictions_two_requests_after_the_startup_step() {
  Harness h("9445958", BREMERTON_NOW);
  h.noaa.silent = [](const std::string& url) { return url.find("water_level") != std::string::npos; };
  TEST_ASSERT_TRUE(h.service.poll());
  const TideState& s = h.service.state();
  const ChartWindow w{utcMs(2026, 11, 9, 8, 0), utcMs(2026, 11, 10, 8, 0), utcMs(2026, 11, 11, 8, 0)};
  TEST_ASSERT_EQUAL(5, h.noaa.requested.size());  // station, offsets, curve, highs/lows, observations
  TEST_ASSERT_EQUAL_STRING(stationUrl("9445958").c_str(), h.noaa.requested[0].c_str());
  TEST_ASSERT_EQUAL_STRING(offsetsUrl("9445958").c_str(), h.noaa.requested[1].c_str());
  TEST_ASSERT_EQUAL_STRING(curveUrl(query("9445958"), w.start, w.end).c_str(), h.noaa.requested[2].c_str());
  TEST_ASSERT_EQUAL_STRING(hiloUrl(query("9445958"), w.start, w.end).c_str(), h.noaa.requested[3].c_str());
  TEST_ASSERT_TRUE(s.hasData);
  TEST_ASSERT_FALSE(s.modeled);
  TEST_ASSERT_EQUAL_STRING("Bremerton, WA", s.stationName.c_str());
  TEST_ASSERT_EQUAL_INT64(w.start, s.window.start);
  TEST_ASSERT_EQUAL_INT64(w.mid, s.window.mid);
  TEST_ASSERT_EQUAL_INT64(w.end, s.window.end);
  TEST_ASSERT_EQUAL(481, s.curve.size());
  TEST_ASSERT_EQUAL(8, s.hilo.size());
}

static void test_subordinate_station_curve_modeled_from_the_reference() {
  Harness h("9445882", EAGLE_NOW);
  h.service.poll();
  const TideState& s = h.service.state();
  const int64_t start = utcMs(2026, 11, 22, 8, 0), end = utcMs(2026, 11, 24, 8, 0);
  // Station, offsets; Eagle Harbor's highs/lows; Seattle's curve and highs/lows with a day's margin
  TEST_ASSERT_EQUAL_STRING(hiloUrl(query("9445882"), start, end).c_str(), h.noaa.requested[2].c_str());
  TEST_ASSERT_EQUAL_STRING(curveUrl(query("9447130"), start - REFERENCE_MARGIN_MS, end + REFERENCE_MARGIN_MS).c_str(),
                           h.noaa.requested[3].c_str());
  TEST_ASSERT_EQUAL_STRING(hiloUrl(query("9447130"), start - REFERENCE_MARGIN_MS, end + REFERENCE_MARGIN_MS).c_str(),
                           h.noaa.requested[4].c_str());
  TEST_ASSERT_TRUE(s.modeled);
  TEST_ASSERT_EQUAL_STRING("Eagle Harbor, WA", s.stationName.c_str());
  TEST_ASSERT_EQUAL(8, s.hilo.size());
  TEST_ASSERT_EQUAL_INT64(start, s.curve.front().t);
  TEST_ASSERT_EQUAL_INT64(end, s.curve.back().t);
  // The modeled curve passes through every one of NOAA's published Eagle Harbor highs and lows
  for (const Point& p : s.hilo) {
    size_t i = 0;
    while (s.curve[i].t < p.t) i++;
    const Point& a = s.curve[i - 1];
    const Point& b = s.curve[i];
    const double v = a.v + (b.v - a.v) * (p.t - a.t) / static_cast<double>(b.t - a.t);
    TEST_ASSERT_DOUBLE_WITHIN(0.02, p.v, v);
  }
}

static void test_subordinate_fails_with_no_fallback_if_any_request_fails() {
  const char* patterns[] = {"station=9447130.*interval=hilo", "station=9445882.*interval=hilo"};
  for (const char* pattern : patterns) {
    Harness h("9445882", EAGLE_NOW);
    h.noaa.fail = [pattern](const std::string& url) {
      return url.find("water_level") == std::string::npos && std::regex_search(url, std::regex(pattern));
    };
    h.service.poll();
    TEST_ASSERT_FALSE(h.service.state().hasData);
    TEST_ASSERT_EQUAL_STRING("NOAA: HTTP 500", h.service.state().error.c_str());
  }
  // The reference curve
  Harness h("9445882", EAGLE_NOW);
  h.noaa.fail = [](const std::string& url) {
    return url.find("station=9447130") != std::string::npos && url.find("product=predictions") != std::string::npos &&
           url.find("interval") == std::string::npos;
  };
  h.service.poll();
  TEST_ASSERT_FALSE(h.service.state().hasData);
}

static void test_subordinate_with_a_datum_other_than_mllw_is_an_error() {
  Harness h("9445882", EAGLE_NOW, "MSL");
  h.service.poll();
  TEST_ASSERT_FALSE(h.service.state().hasData);
  TEST_ASSERT_TRUE(h.service.state().error.find(
                       "Station 9445882 is a subordinate station: NOAA publishes its predictions only with datum \"MLLW\", but the config sets datum \"MSL\"") == 0);
  // Other stations may use any datum
  Harness b("9445958", BREMERTON_NOW, "MSL");
  b.service.poll();
  TEST_ASSERT_TRUE(b.service.state().hasData);
}

static void test_station_without_a_name() {
  Harness h("9445958", BREMERTON_NOW);
  h.noaa.override["station-9445958.json"] = R"({"stations":[{}]})";
  h.service.poll();
  TEST_ASSERT_TRUE(h.service.state().hasData);
  TEST_ASSERT_EQUAL_STRING("", h.service.state().stationName.c_str());
}

static void test_startup_step_once_then_only_daily_requests() {
  Harness h("9445958", BREMERTON_NOW);
  for (int day = 0; day < 3; day++) {
    h.now = h.service.nextDue();
    h.service.poll();
  }
  TEST_ASSERT_EQUAL(2, h.noaa.count(STATION_REQUEST));
}

static void test_startup_step_retried_until_it_works_and_shared() {
  Harness h("9445882", EAGLE_NOW);
  bool down = true;
  h.noaa.fail = [&down](const std::string& url) { return down && url.find("tidepredoffsets") != std::string::npos; };
  h.service.poll();
  TEST_ASSERT_FALSE(h.service.state().hasData);
  // The observation fetch in the same poll doesn't repeat the failed startup step
  TEST_ASSERT_EQUAL(2, h.noaa.count(STATION_REQUEST));
  down = false;
  h.now += RETRY_MS;
  h.service.poll();
  TEST_ASSERT_TRUE(h.service.state().modeled);
  h.now = h.service.nextDue();
  h.service.poll();
  TEST_ASSERT_EQUAL(4, h.noaa.count(STATION_REQUEST));
}

static void test_permanent_errors_are_retried_like_any_other() {
  Harness h("9445882", EAGLE_NOW, "MHHW");
  h.service.poll();
  TEST_ASSERT_TRUE(h.service.state().error.find("only with datum \"MLLW\"") != std::string::npos);
  h.now += RETRY_MS;
  h.service.poll();
  TEST_ASSERT_TRUE(h.service.state().error.find("only with datum \"MLLW\"") != std::string::npos);
  TEST_ASSERT_EQUAL(4, h.noaa.count(STATION_REQUEST));
}

static void test_success_fetches_again_at_00_01_and_failure_every_hour() {
  Harness h("9445958", BREMERTON_NOW);
  h.noaa.fail = [](const std::string& url) { return url.find("water_level") != std::string::npos; };
  h.service.poll();
  // Observations every 15 minutes, predictions at 00:01 PST (08:01 UTC)
  TEST_ASSERT_EQUAL_INT64(BREMERTON_NOW + 15 * MINUTE_MS, h.service.nextDue());
  int predictionRequests = h.noaa.count("product=predictions");
  h.now = utcMs(2026, 11, 10, 8, 0, 59);
  h.service.poll();
  TEST_ASSERT_EQUAL(predictionRequests, h.noaa.count("product=predictions"));
  h.now = utcMs(2026, 11, 10, 8, 1);
  h.service.poll();
  TEST_ASSERT_EQUAL(predictionRequests + 2, h.noaa.count("product=predictions"));
  TEST_ASSERT_FALSE(h.service.state().lastFetchFailed);

  // A failure keeps the chart, marks it, and retries in an hour
  h.noaa.fail = [](const std::string&) { return true; };
  h.service.requestRefresh();
  h.service.poll();
  const TideState& s = h.service.state();
  TEST_ASSERT_TRUE(s.hasData);
  TEST_ASSERT_TRUE(s.lastFetchFailed);
  TEST_ASSERT_FALSE(s.lastFetchNoResponse);
  TEST_ASSERT_EQUAL_STRING("NOAA: HTTP 500", s.error.c_str());
  predictionRequests = h.noaa.count("product=predictions");
  h.now += RETRY_MS - 1;
  h.service.poll();
  TEST_ASSERT_EQUAL(predictionRequests, h.noaa.count("product=predictions"));
  h.now += 1;
  h.service.poll();
  TEST_ASSERT_EQUAL(predictionRequests + 1, h.noaa.count("product=predictions"));
}

static void test_no_response_is_reported() {
  Harness h("9445958", BREMERTON_NOW);
  h.noaa.silent = [](const std::string&) { return true; };
  h.service.poll();
  TEST_ASSERT_TRUE(h.service.state().lastFetchFailed);
  TEST_ASSERT_TRUE(h.service.state().lastFetchNoResponse);
}

static void test_observations_one_request_from_the_window_start_to_now() {
  Harness h("9445958", BREMERTON_OBS_NOW);
  h.service.poll();
  TEST_ASSERT_EQUAL_STRING(observationUrl(query("9445958"), utcMs(2026, 11, 9, 8, 0), BREMERTON_OBS_NOW).c_str(),
                           h.noaa.requested.back().c_str());
  TEST_ASSERT_EQUAL(231, h.service.state().observations.size());
  TEST_ASSERT_EQUAL_INT64(BREMERTON_OBS_NOW, h.service.state().latestObservedAt);
}

static void test_subordinate_observations_are_the_reference_corrected() {
  Harness h("9445882", EAGLE_NOW);
  h.service.poll();
  const int64_t start = utcMs(2026, 11, 22, 8, 0), end = utcMs(2026, 11, 24, 8, 0);
  const size_t n = h.noaa.requested.size();
  TEST_ASSERT_EQUAL_STRING(observationUrl(query("9447130"), start - REFERENCE_MARGIN_MS, EAGLE_NOW).c_str(),
                           h.noaa.requested[n - 2].c_str());
  TEST_ASSERT_EQUAL_STRING(hiloUrl(query("9447130"), start - REFERENCE_MARGIN_MS, end + REFERENCE_MARGIN_MS).c_str(),
                           h.noaa.requested[n - 1].c_str());
  const Points& obs = h.service.state().observations;
  TEST_ASSERT_TRUE(obs.size() > 100);
  for (const Point& p : obs) TEST_ASSERT_TRUE(p.t >= start && p.t <= EAGLE_NOW);
  // Seattle's 12:00 reading appears 4-5 minutes later, ×1.00-1.02
  Points seattle;
  std::string error;
  parseObservations(fixture("obs-9447130.json"), seattle, error);
  const Point* noon = nullptr;
  for (const Point& p : seattle) if (p.t == utcMs(2026, 11, 22, 12, 0)) noon = &p;
  TEST_ASSERT_NOT_NULL(noon);
  const Point* moved = nullptr;
  for (const Point& p : obs) if (p.t >= noon->t + 4 * MINUTE_MS && p.t <= noon->t + 5 * MINUTE_MS) moved = &p;
  TEST_ASSERT_NOT_NULL(moved);
  TEST_ASSERT_TRUE(moved->v >= noon->v - 1e-9 && moved->v <= noon->v * 1.02 + 1e-9);
}

static void test_observation_failures_keep_readings_and_log_only_start_and_end() {
  Harness h("9445958", BREMERTON_OBS_NOW);
  h.service.poll();
  TEST_ASSERT_EQUAL(231, h.service.state().observations.size());
  h.noaa.override["obs-9445958.json"] = fixture("obs-error.json");
  for (int i = 0; i < 3; i++) {
    h.now += 15 * MINUTE_MS;
    TEST_ASSERT_FALSE(h.service.poll());
  }
  TEST_ASSERT_EQUAL(231, h.service.state().observations.size());
  TEST_ASSERT_EQUAL(1, h.logged("Observed water level unavailable, retrying every 15 min: NOAA: There is no MLLW"));
  h.noaa.override.clear();
  h.now += 15 * MINUTE_MS;
  TEST_ASSERT_TRUE(h.service.poll());
  TEST_ASSERT_EQUAL(1, h.logged("Observed water level: working again"));
}

static void test_request_refresh_fetches_both_now() {
  Harness h("9445958", BREMERTON_NOW);
  h.service.poll();
  const int before = static_cast<int>(h.noaa.requested.size());
  h.now += MINUTE_MS;
  TEST_ASSERT_FALSE(h.service.poll());
  h.service.requestRefresh();
  TEST_ASSERT_TRUE(h.service.poll());
  TEST_ASSERT_EQUAL(before + 3, h.noaa.requested.size());  // curve, highs/lows, observations
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_own_predictions_two_requests_after_the_startup_step);
  RUN_TEST(test_subordinate_station_curve_modeled_from_the_reference);
  RUN_TEST(test_subordinate_fails_with_no_fallback_if_any_request_fails);
  RUN_TEST(test_subordinate_with_a_datum_other_than_mllw_is_an_error);
  RUN_TEST(test_station_without_a_name);
  RUN_TEST(test_startup_step_once_then_only_daily_requests);
  RUN_TEST(test_startup_step_retried_until_it_works_and_shared);
  RUN_TEST(test_permanent_errors_are_retried_like_any_other);
  RUN_TEST(test_success_fetches_again_at_00_01_and_failure_every_hour);
  RUN_TEST(test_no_response_is_reported);
  RUN_TEST(test_observations_one_request_from_the_window_start_to_now);
  RUN_TEST(test_subordinate_observations_are_the_reference_corrected);
  RUN_TEST(test_observation_failures_keep_readings_and_log_only_start_and_end);
  RUN_TEST(test_request_refresh_fetches_both_now);
  return UNITY_END();
}
