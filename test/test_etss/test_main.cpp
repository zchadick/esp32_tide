// Ported from MMM-TideChartSVG tests/etss.test.js, with a stand-in NOAA and ETSS serving the fixtures:
// ETSS 2.0's station list (header and the Washington rows) and Seattle's ETSS data (Nov 21–26, 2026,
// fetched Nov 23 01:00 UTC); NOAA's records for Seattle, Bremerton and Eagle Harbor. The fetches run
// in TideService's ETSS cycle, so the flow tests drive the service.
#include <unity.h>

#include <cmath>

#include "../fake_noaa.h"
#include "chart_model.h"
#include "etss.h"
#include "subordinate.h"
#include "tide_service.h"

using namespace tide;

void setUp() {}
void tearDown() {}

static const int64_t NOW = utcMs(2026, 11, 22, 20, 0);  // Sun 12:00 PST: the window is Nov 22 08:00 → Nov 24 08:00 UTC
static const std::string DATA = std::string(ETSS_DATA_URL) + " st=";

static Points parse(const std::string& name) {
  Points out;
  std::string error;
  parsePredictions(fixture(name), out, error);
  return out;
}

static EtssOffsets seattleOffsets() {
  EtssOffsets out;
  std::string error;
  parseEtssOffsets(fixture("etss-9447130.json"), "9447130", out, error);
  return out;
}

static double at(const Points& points, int64_t t) {
  for (const Point& p : points) {
    if (p.t == t) return p.v;
  }
  TEST_FAIL_MESSAGE("no point at that time");
  return 0;
}

static StationQuery query(const char* id) {
  StationQuery q;
  q.stationID = id;
  return q;
}

// The service with ETSS on. Observations are fetched only once a day here, so that after the first
// poll, a poll one ETSS cycle (6 hours) later runs only the ETSS fetch (the predictions wait for 00:01).
struct Harness {
  FakeNoaa noaa;
  int64_t now;
  std::vector<std::string> logs;
  TideService service;

  Harness(const std::string& station, double threshold = 1.0, const std::string& etssStation = "",
          const std::string& units = "english")
      : now(NOW),
        service(settings(station, threshold, etssStation, units), noaa.http(), [this] { return now; },
                [this](LogLevel, const std::string& m) { logs.push_back(m); }, noaa.post()) {}

  static Settings settings(const std::string& station, double threshold, const std::string& etssStation,
                           const std::string& units) {
    Settings s;
    s.query.stationID = station;
    s.query.units = units;
    s.observationIntervalMs = DAY_MS;
    s.etss = threshold > 0;
    s.etssThreshold = threshold;
    s.etssStation = etssStation;
    std::string error;
    s.zone.parse("PST8PDT,M3.2.0,M11.1.0", error);
    return s;
  }

  // Poll now, then one ETSS cycle later with only the ETSS requests recorded
  void pollTwice() {
    service.poll();
    noaa.requested.clear();
    now += ETSS_INTERVAL_MS;
    service.poll();
  }

  int logged(const std::string& text) const {
    int n = 0;
    for (const std::string& l : logs) n += l.find(text) != std::string::npos;
    return n;
  }

  bool requested(const std::string& request) const {
    for (const std::string& r : noaa.requested) {
      if (r == request) return true;
    }
    return false;
  }
};

// ---- Parsing ----

static void test_station_list_one_entry_per_row_with_location_and_obs_and_tides() {
  std::vector<EtssStation> list;
  std::string error;
  TEST_ASSERT_TRUE(parseEtssStationList(fixture("etss-master.csv"), list, error));
  TEST_ASSERT_EQUAL(28, list.size());
  const EtssStation* seattle = nullptr;
  const EtssStation* wauna = nullptr;
  for (const EtssStation& s : list) {
    if (s.id == "9447130") seattle = &s;
    if (s.id == "9446291") wauna = &s;
  }
  TEST_ASSERT_NOT_NULL(seattle);
  TEST_ASSERT_EQUAL_STRING("Seattle-WA", seattle->name.c_str());
  TEST_ASSERT_EQUAL_DOUBLE(47.6, seattle->lat);
  TEST_ASSERT_EQUAL_DOUBLE(-122.34, seattle->lon);
  TEST_ASSERT_TRUE(seattle->obs);
  TEST_ASSERT_TRUE(seattle->tide);
  TEST_ASSERT_NOT_NULL(wauna);
  TEST_ASSERT_FALSE(wauna->obs);  // Wauna: tides, no observations
  TEST_ASSERT_FALSE(parseEtssStationList("Name,ID\nx,1", list, error));
  TEST_ASSERT_EQUAL_STRING("ETSS: station list has no \"Station Name\" column", error.c_str());
}

static void test_nearest_station_only_with_observations_and_tides() {
  std::vector<EtssStation> list;
  std::string error;
  parseEtssStationList(fixture("etss-master.csv"), list, error);
  // Bremerton: the Shilshole buoy (19 km, no tides) and Wauna (20 km, no observations) are closer than Seattle.
  EtssChoice bremerton;
  TEST_ASSERT_TRUE(nearestEtssStation(list, 47.5617, -122.623, bremerton, error));
  TEST_ASSERT_EQUAL_STRING("9447130", bremerton.id.c_str());
  TEST_ASSERT_DOUBLE_WITHIN(0.2, 21.6, bremerton.km);
  EtssChoice eagle;
  TEST_ASSERT_TRUE(nearestEtssStation(list, 47.62, -122.515, eagle, error));
  TEST_ASSERT_EQUAL_STRING("9447130", eagle.id.c_str());
  std::vector<EtssStation> noObs;
  for (const EtssStation& s : list) {
    if (!s.obs) noObs.push_back(s);
  }
  EtssChoice none;
  TEST_ASSERT_FALSE(nearestEtssStation(noObs, 47.6, -122.3, none, error));
  TEST_ASSERT_EQUAL_STRING("ETSS: no station with observations and tides in the station list", error.c_str());
}

static void test_etss_times_are_utc() {
  int64_t t = 0;
  TEST_ASSERT_TRUE(parseEtssTime("202611222200", t));
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 22, 22, 0), t);
  TEST_ASSERT_FALSE(parseEtssTime("2026-11-22", t));
}

static void test_offsets_total_minus_tide_hourly_unknown_station_is_an_error() {
  const EtssOffsets offsets = seattleOffsets();
  TEST_ASSERT_TRUE(offsets.size() > 0);
  bool found = false;
  for (const EtssOffset& o : offsets) {
    if (o.t == utcMs(2026, 11, 22, 22, 0)) {
      TEST_ASSERT_DOUBLE_WITHIN(1e-4, 12.677 - 11.702, o.off);  // ArduinoJson keeps short decimals as float
      found = true;
    }
  }
  TEST_ASSERT_TRUE(found);
  for (size_t i = 1; i < offsets.size(); i++) TEST_ASSERT_EQUAL_INT64(HOUR_MS, offsets[i].t - offsets[i - 1].t);

  EtssOffsets out;
  std::string error;
  TEST_ASSERT_FALSE(parseEtssOffsets(R"({"ts":[],"pred":[],"twl":[]})", "9445958", out, error));
  TEST_ASSERT_EQUAL_STRING("ETSS: no forecast for station 9445958", error.c_str());
  TEST_ASSERT_FALSE(parseEtssOffsets(R"({"ts":["202611222200"],"pred":[9999],"twl":[1]})", "1", out, error));
  TEST_ASSERT_EQUAL_STRING("ETSS: no forecast for station 1", error.c_str());
  TEST_ASSERT_FALSE(parseEtssOffsets("<html>", "1", out, error));
  TEST_ASSERT_EQUAL_STRING("ETSS: station data isn't JSON", error.c_str());
}

static void test_adjusted_curve_interpolated_only_where_covered_scaled_for_meters() {
  const EtssOffsets offsets = {{0, 1}, {HOUR_MS, 2}};
  const Points curve = {{-6 * MINUTE_MS, 5}, {0, 5}, {HOUR_MS / 2, 5}, {HOUR_MS, 5}, {HOUR_MS + 6 * MINUTE_MS, 5}};
  const Points out = adjustCurve(curve, offsets);
  TEST_ASSERT_EQUAL(3, out.size());
  TEST_ASSERT_EQUAL_INT64(0, out[0].t);
  TEST_ASSERT_EQUAL_DOUBLE(6, out[0].v);
  TEST_ASSERT_EQUAL_INT64(HOUR_MS / 2, out[1].t);
  TEST_ASSERT_EQUAL_DOUBLE(6.5, out[1].v);
  TEST_ASSERT_EQUAL_INT64(HOUR_MS, out[2].t);
  TEST_ASSERT_EQUAL_DOUBLE(7, out[2].v);
  const Points meters = adjustCurve({{0, 1}}, offsets, 0.3048);
  TEST_ASSERT_EQUAL(1, meters.size());
  TEST_ASSERT_DOUBLE_WITHIN(1e-12, 1.3048, meters[0].v);
}

static void test_data_form() {
  TEST_ASSERT_EQUAL_STRING("st=9447130", etssDataForm("9447130").c_str());
}

// ---- Station choice ----

static void test_station_choice_from_the_config_makes_no_requests() {
  Harness h("9445958", 1.0, "9444900");
  h.service.poll();
  TEST_ASSERT_EQUAL(0, h.noaa.count("master\\.csv"));
  TEST_ASSERT_TRUE(h.requested(DATA + "9444900"));
  TEST_ASSERT_EQUAL(1, h.logged("ETSS station 9444900 (set in config)"));
}

static void test_station_choice_nearest_the_station() {
  Harness h("9445958");  // Bremerton
  h.service.poll();
  TEST_ASSERT_EQUAL(1, h.noaa.count("master\\.csv"));
  TEST_ASSERT_EQUAL(2, h.noaa.count("/stations/9445958\\.json"));  // the startup step, then its location
  TEST_ASSERT_TRUE(h.requested(DATA + "9447130"));
  TEST_ASSERT_EQUAL(1, h.logged("ETSS station 9447130 (Seattle-WA, 21."));
}

static void test_station_choice_for_a_subordinate_station_nearest_its_reference_station() {
  Harness h("9445882");  // Eagle Harbor
  h.service.poll();
  TEST_ASSERT_EQUAL(1, h.noaa.count("/stations/9447130\\.json"));
  // Measured from Seattle, Eagle Harbor's reference station (the list rounds Seattle's location)
  TEST_ASSERT_EQUAL(1, h.logged("ETSS station 9447130 (Seattle-WA, 0.3 km away)"));
}

// ---- The adjusted curve ----

static void test_own_predictions_plus_offset_from_window_start_to_a_day_past_its_end() {
  Harness h("9447130");
  h.pollTwice();
  const ChartWindow window{utcMs(2026, 11, 22, 8, 0), utcMs(2026, 11, 23, 8, 0), utcMs(2026, 11, 24, 8, 0)};
  TEST_ASSERT_EQUAL(2, h.noaa.requested.size());
  TEST_ASSERT_EQUAL_STRING(curveUrl(query("9447130"), window.start, window.end + DAY_MS).c_str(),
                           h.noaa.requested[0].c_str());
  TEST_ASSERT_EQUAL_STRING((DATA + "9447130").c_str(), h.noaa.requested[1].c_str());

  const Points& curve = h.service.state().etss;
  TEST_ASSERT_TRUE(curve.size() > 400);
  for (const Point& p : curve) {
    TEST_ASSERT_TRUE(p.t >= window.start && p.t <= window.end + DAY_MS);
  }
  TEST_ASSERT_EQUAL_INT64(window.start, curve.front().t);
  const int64_t t22 = utcMs(2026, 11, 22, 22, 0);
  TEST_ASSERT_DOUBLE_WITHIN(1e-4, at(parse("curve-9447130.json"), t22) + (12.677 - 11.702), at(curve, t22));
}

static void test_meters_the_offset_in_feet_is_converted() {
  Harness english("9447130");
  english.service.poll();
  Harness metric("9447130", 1.0, "", "metric");
  metric.service.poll();
  // The fixture predictions are in feet either way; only the offset changes.
  const Point e = english.service.state().etss[10];
  const Point m = metric.service.state().etss[10];
  const double pred = at(parse("curve-9447130.json"), e.t);
  TEST_ASSERT_EQUAL_INT64(e.t, m.t);
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, (e.v - pred) * 0.3048, m.v - pred);
}

static void test_subordinate_reference_adjusted_curve_then_corrections() {
  Harness h("9445882");
  h.pollTwice();
  const ChartWindow window{utcMs(2026, 11, 22, 8, 0), utcMs(2026, 11, 23, 8, 0), utcMs(2026, 11, 24, 8, 0)};
  const int64_t from = window.start - REFERENCE_MARGIN_MS, to = window.end + DAY_MS + REFERENCE_MARGIN_MS;
  TEST_ASSERT_EQUAL(3, h.noaa.requested.size());
  TEST_ASSERT_EQUAL_STRING(curveUrl(query("9447130"), from, to).c_str(), h.noaa.requested[0].c_str());
  TEST_ASSERT_EQUAL_STRING(hiloUrl(query("9447130"), from, to).c_str(), h.noaa.requested[1].c_str());
  TEST_ASSERT_EQUAL_STRING((DATA + "9447130").c_str(), h.noaa.requested[2].c_str());

  // Same as correcting Seattle's adjusted curve directly
  bool subordinate = false;
  Offsets offsets;
  std::string error;
  TEST_ASSERT_TRUE(parseOffsets(fixture("offsets-9445882.json"), "9445882", subordinate, offsets, error));
  Points expected;
  for (const Point& p : correctPoints(adjustCurve(parse("curve-9447130.json"), seattleOffsets()), parse("hilo-9447130.json"), offsets)) {
    if (p.t >= window.start && p.t <= window.end + DAY_MS) expected.push_back(p);
  }
  const Points& curve = h.service.state().etss;
  TEST_ASSERT_EQUAL(expected.size(), curve.size());
  for (size_t i = 0; i < curve.size(); i++) {
    TEST_ASSERT_EQUAL_INT64(expected[i].t, curve[i].t);
    TEST_ASSERT_EQUAL_DOUBLE(expected[i].v, curve[i].v);
  }
  TEST_ASSERT_TRUE(curve.size() > 400);
}

// ---- Failures and the cycle ----

static void test_fails_if_any_request_fails_or_no_forecast_for_the_station() {
  for (const char* failing : {"getData", "datagetter"}) {
    Harness h("9447130");
    h.noaa.fail = [failing](const std::string& r) { return r.find(failing) != std::string::npos; };
    h.service.poll();
    TEST_ASSERT_EQUAL(1, h.logged(std::string("ETSS surge forecast unavailable, retrying every 360 min: ") +
                                  (std::string(failing) == "getData" ? "ETSS: HTTP 500" : "NOAA: HTTP 500")));
    TEST_ASSERT_EQUAL(0, h.service.state().etss.size());
  }
  Harness h("9447130", 1.0, "9445958");
  h.noaa.override["etss-9445958.json"] = R"({"ts":[],"pred":[],"twl":[]})";
  h.service.poll();
  TEST_ASSERT_EQUAL(1, h.logged("no forecast for station 9445958"));
}

static void test_chooses_the_station_once_retried_until_it_works_then_only_the_forecast() {
  bool down = true;
  Harness h("9447130");
  h.noaa.fail = [&down](const std::string& r) { return down && r.find("master.csv") != std::string::npos; };
  h.service.poll();
  TEST_ASSERT_EQUAL(1, h.logged("ETSS surge forecast unavailable"));
  TEST_ASSERT_EQUAL(0, h.service.state().etss.size());
  down = false;
  h.now += ETSS_INTERVAL_MS;
  h.service.poll();
  h.now += ETSS_INTERVAL_MS;
  h.service.poll();
  TEST_ASSERT_TRUE(h.service.state().etss.size() > 400);
  TEST_ASSERT_EQUAL(2, h.noaa.count("master\\.csv"));  // the failed try and the one that worked
  TEST_ASSERT_EQUAL(1, h.logged("ETSS station 9447130 (Seattle-WA, 0.3 km away)"));
  TEST_ASSERT_EQUAL(1, h.logged("ETSS surge forecast: working again"));
  TEST_ASSERT_EQUAL(2, h.noaa.count("getData"));  // not on the try whose station list failed
}

static void test_a_failure_keeps_the_last_curve() {
  bool down = false;
  Harness h("9447130");
  h.noaa.fail = [&down](const std::string& r) { return down && r.find("getData") != std::string::npos; };
  h.service.poll();
  const size_t n = h.service.state().etss.size();
  TEST_ASSERT_TRUE(n > 400);
  down = true;
  h.now += ETSS_INTERVAL_MS;
  h.service.poll();
  TEST_ASSERT_EQUAL(n, h.service.state().etss.size());
}

static void test_without_a_threshold_nothing_is_fetched_from_etss() {
  Harness h("9447130", 0);
  h.service.poll();
  TEST_ASSERT_EQUAL(0, h.noaa.count("slosh"));
  TEST_ASSERT_FALSE(h.service.state().etssVisible);
  TEST_ASSERT_EQUAL(0, h.service.state().etss.size());
}

static void test_next_due_includes_the_etss_cycle() {
  Harness h("9447130");
  h.service.poll();
  TEST_ASSERT_EQUAL_INT64(NOW + ETSS_INTERVAL_MS, h.service.nextDue());  // before 00:01 and the daily observations
}

// ---- Shown or not (the module's updateEtssVisible: etssShown with the threshold) ----

static void test_shown_when_a_coming_high_or_low_differs_by_the_threshold() {
  // Seattle's forecast runs about a foot above the prediction on Nov 22–23
  Harness low("9447130", 0.5);
  low.service.poll();
  TEST_ASSERT_TRUE(low.service.state().etssVisible);
  Harness high("9447130", 3.0);
  high.service.poll();
  TEST_ASSERT_FALSE(high.service.state().etssVisible);
  // The same decision as etssShown on the service's data
  const TideState& s = low.service.state();
  TEST_ASSERT_EQUAL(etssShown(s.hilo, s.etss, NOW, 0.5), s.etssVisible);
}

static void test_a_double_tap_refetches_the_etss_forecast_too() {
  Harness h("9447130");
  h.service.poll();
  h.now += 10 * MINUTE_MS;
  h.service.requestRefresh();
  h.service.poll();
  TEST_ASSERT_EQUAL(2, h.noaa.count("getData"));
  TEST_ASSERT_EQUAL(1, h.noaa.count("master\\.csv"));  // the station is still chosen only once
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_station_list_one_entry_per_row_with_location_and_obs_and_tides);
  RUN_TEST(test_nearest_station_only_with_observations_and_tides);
  RUN_TEST(test_etss_times_are_utc);
  RUN_TEST(test_offsets_total_minus_tide_hourly_unknown_station_is_an_error);
  RUN_TEST(test_adjusted_curve_interpolated_only_where_covered_scaled_for_meters);
  RUN_TEST(test_data_form);
  RUN_TEST(test_station_choice_from_the_config_makes_no_requests);
  RUN_TEST(test_station_choice_nearest_the_station);
  RUN_TEST(test_station_choice_for_a_subordinate_station_nearest_its_reference_station);
  RUN_TEST(test_own_predictions_plus_offset_from_window_start_to_a_day_past_its_end);
  RUN_TEST(test_meters_the_offset_in_feet_is_converted);
  RUN_TEST(test_subordinate_reference_adjusted_curve_then_corrections);
  RUN_TEST(test_fails_if_any_request_fails_or_no_forecast_for_the_station);
  RUN_TEST(test_chooses_the_station_once_retried_until_it_works_then_only_the_forecast);
  RUN_TEST(test_a_failure_keeps_the_last_curve);
  RUN_TEST(test_without_a_threshold_nothing_is_fetched_from_etss);
  RUN_TEST(test_next_due_includes_the_etss_cycle);
  RUN_TEST(test_shown_when_a_coming_high_or_low_differs_by_the_threshold);
  RUN_TEST(test_a_double_tap_refetches_the_etss_forecast_too);
  return UNITY_END();
}
