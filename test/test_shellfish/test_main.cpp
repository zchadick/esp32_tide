// The oyster warning (shellfish.h): DOH's requests and parsers, the geometry, the oyster rules, the
// header's text, and the fetch cycle in TideService. The fixtures are real DOH answers (Dec 10, 2026)
// to the board's own requests for Seattle: biotoxin zone 91.01 (Alki, no closure), beach 292
// (Lincoln Park, classified Closed), and all polluted areas and Vibrio advisory areas.
#include <unity.h>

#include <cstring>

#include "../fake_noaa.h"
#include "recording.h"
#include "shellfish.h"
#include "tide_service.h"

using namespace tide;

void setUp() {}
void tearDown() {}

static const int64_t NOW = utcMs(2026, 11, 22, 20, 0);  // Sun 12:00 PST, inside the NOAA fixtures' window

static TimeZone pacific() {
  TimeZone zone;
  std::string error;
  zone.parse("PST8PDT,M3.2.0,M11.1.0", error);
  return zone;
}

// A square about 1.1 km on a side, with a smaller square hole in it
static Polygon square(double lon, double lat, double half = 0.005) {
  Ring r{{lon - half, lat - half}, {lon + half, lat - half}, {lon + half, lat + half}, {lon - half, lat + half}};
  return Polygon{r};
}

// ---- Requests ----

static void test_requests_ask_only_for_the_configured_ids() {
  TEST_ASSERT_EQUAL_STRING(
      "https://services8.arcgis.com/rGGrs6HCnw87OFOT/ArcGIS/rest/services/Biotoxin_Closure_Zones/FeatureServer/0/"
      "query?where=ZONEID%20IN%20(%2791.01%27%2C%2781.01%27)&outFields=ZONEID,SPECIEDESCRIPTION&returnGeometry=false&f=json",
      dohZonesUrl({"91.01", "81.01"}).c_str());
  TEST_ASSERT_EQUAL_STRING(
      "https://services8.arcgis.com/rGGrs6HCnw87OFOT/ArcGIS/rest/services/Recreational_Shellfish_Beaches/FeatureServer/0/"
      "query?where=BEACHID%3D292&outFields=BEACHID,CLASSIFICATION,Midx,Midy&returnGeometry=false&f=json",
      dohBeachUrl(292).c_str());
  // The area requests carry no location: every area comes back
  TEST_ASSERT_NOT_NULL(strstr(DOH_POLLUTED_URL, "where=1%3D1"));
  TEST_ASSERT_NOT_NULL(strstr(DOH_VIBRIO_URL, "where=1%3D1"));
}

static void test_recording_names() {
  TEST_ASSERT_EQUAL_STRING("doh-zones.json", sim::recordingName(dohZonesUrl({"91.01"})).c_str());
  TEST_ASSERT_EQUAL_STRING("doh-beach-292.json", sim::recordingName(dohBeachUrl(292)).c_str());
  TEST_ASSERT_EQUAL_STRING("doh-polluted.json", sim::recordingName(DOH_POLLUTED_URL).c_str());
  TEST_ASSERT_EQUAL_STRING("doh-vibrio.json", sim::recordingName(DOH_VIBRIO_URL).c_str());
}

static void test_zone_list_setting() {
  std::vector<std::string> ids;
  std::string error;
  TEST_ASSERT_TRUE(parseZoneList("91.01", ids, error));
  TEST_ASSERT_EQUAL(1, ids.size());
  TEST_ASSERT_TRUE(parseZoneList("91.01, 81.01", ids, error));
  TEST_ASSERT_EQUAL(2, ids.size());
  TEST_ASSERT_EQUAL_STRING("81.01", ids[1].c_str());
  for (const char* bad : {"", "91.01,", "Alki", "91.01;81.01", "91.01 81.01", "'91.01'"}) {
    TEST_ASSERT_FALSE_MESSAGE(parseZoneList(bad, ids, error), bad);
  }
}

// ---- Parsers ----

static void test_zones_from_doh() {
  std::vector<ShellfishZone> zones;
  std::string error;
  TEST_ASSERT_TRUE(parseDohZones(fixture("doh-zones.json"), zones, error));
  TEST_ASSERT_EQUAL(1, zones.size());
  TEST_ASSERT_EQUAL_STRING("91.01", zones[0].id.c_str());
  TEST_ASSERT_EQUAL_STRING("None", zones[0].species.c_str());
  TEST_ASSERT_TRUE(parseDohZones(R"({"features":[]})", zones, error));
  TEST_ASSERT_EQUAL(0, zones.size());
}

static void test_arcgis_errors_and_non_json_are_errors() {
  std::vector<ShellfishZone> zones;
  ShellfishBeach beach;
  std::vector<Polygon> areas;
  std::string error;
  const std::string arcgisError =
      R"({"error":{"code":400,"message":"Cannot perform query. Invalid query parameters.","details":[]}})";
  TEST_ASSERT_FALSE(parseDohZones(arcgisError, zones, error));
  TEST_ASSERT_EQUAL_STRING("DOH: biotoxin zones: Cannot perform query. Invalid query parameters.", error.c_str());
  TEST_ASSERT_FALSE(parseDohBeach(arcgisError, beach, error));
  TEST_ASSERT_FALSE(parseDohPolygons(arcgisError, areas, error));
  TEST_ASSERT_FALSE(parseDohZones("<html>busy</html>", zones, error));
  TEST_ASSERT_EQUAL_STRING("DOH: biotoxin zones isn't JSON", error.c_str());
  TEST_ASSERT_FALSE(parseDohBeach(R"({"fields":[]})", beach, error));
  TEST_ASSERT_EQUAL_STRING("DOH: beach has no features", error.c_str());
  TEST_ASSERT_FALSE(parseDohPolygons(R"({"exceededTransferLimit":true,"features":[]})", areas, error));
}

static void test_beach_from_doh() {
  ShellfishBeach beach;
  std::string error;
  TEST_ASSERT_TRUE(parseDohBeach(fixture("doh-beach-292.json"), beach, error));
  TEST_ASSERT_TRUE(beach.found);
  TEST_ASSERT_EQUAL_STRING("Closed", beach.classification.c_str());
  TEST_ASSERT_TRUE(beach.hasPosition);
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, -122.39917595, beach.lon);
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 47.53216096, beach.lat);
  TEST_ASSERT_TRUE(parseDohBeach(R"({"features":[]})", beach, error));
  TEST_ASSERT_FALSE(beach.found);
  TEST_ASSERT_TRUE(parseDohBeach(R"({"features":[{"attributes":{"CLASSIFICATION":"Open","Midx":null}}]})", beach, error));
  TEST_ASSERT_TRUE(beach.found);
  TEST_ASSERT_FALSE(beach.hasPosition);
}

static void test_areas_from_doh() {
  std::vector<Polygon> polluted, vibrio;
  std::string error;
  TEST_ASSERT_TRUE(parseDohPolygons(fixture("doh-polluted.json"), polluted, error));
  TEST_ASSERT_EQUAL(12, polluted.size());
  TEST_ASSERT_TRUE(parseDohPolygons(fixture("doh-vibrio.json"), vibrio, error));
  TEST_ASSERT_EQUAL(28, vibrio.size());
  TEST_ASSERT_TRUE(vibrio[0][0].size() > 10);
  TEST_ASSERT_DOUBLE_WITHIN(5, 47, vibrio[0][0][0].lat);  // WGS 84 (outSR=4326), not Web Mercator meters
  TEST_ASSERT_DOUBLE_WITHIN(5, -123, vibrio[0][0][0].lon);
}

// ---- Geometry ----

static void test_inside_near_and_outside() {
  const std::vector<Polygon> areas{square(-122.9, 47.1)};
  TEST_ASSERT_EQUAL(Where::Inside, locate(areas, -122.9, 47.1));
  // 0.005° of latitude past the edge is about 556 m; 0.0004° about 44 m
  TEST_ASSERT_EQUAL(Where::Near, locate(areas, -122.9, 47.1054));
  TEST_ASSERT_EQUAL(Where::Outside, locate(areas, -122.9, 47.11));
  TEST_ASSERT_EQUAL(Where::Outside, locate({}, -122.9, 47.1));
  // A hole: inside the hole is outside the polygon (near its edge, here)
  Polygon withHole = square(-122.9, 47.1);
  withHole.push_back(square(-122.9, 47.1, 0.002)[0]);
  TEST_ASSERT_EQUAL(Where::Near, locate({withHole}, -122.9, 47.1 + 0.0015));
  TEST_ASSERT_EQUAL(Where::Inside, locate({withHole}, -122.9, 47.1 + 0.004));
}

static void test_seattle_beach_is_far_from_vibrio_areas() {
  std::vector<Polygon> vibrio;
  std::string error;
  parseDohPolygons(fixture("doh-vibrio.json"), vibrio, error);
  TEST_ASSERT_EQUAL(Where::Outside, locate(vibrio, -122.39917595, 47.53216096));
}

// ---- Oyster rules ----

static void test_biotoxin_species_for_oysters() {
  TEST_ASSERT_EQUAL(Verdict::Clear, oysterBiotoxin("None"));
  TEST_ASSERT_EQUAL(Verdict::Closed, oysterBiotoxin("All Species"));
  TEST_ASSERT_EQUAL(Verdict::Closed, oysterBiotoxin("ALL SPECIES"));
  TEST_ASSERT_EQUAL(Verdict::Closed, oysterBiotoxin("All Species excluding Razor Clams"));
  TEST_ASSERT_EQUAL(Verdict::Unclear, oysterBiotoxin("All Species excluding Oysters"));
  TEST_ASSERT_EQUAL(Verdict::Clear, oysterBiotoxin("Butter Clams,Varnish Clams"));
  TEST_ASSERT_EQUAL(Verdict::Clear, oysterBiotoxin("Butter Clams,Geoducks,Varnish Clams"));
  TEST_ASSERT_EQUAL(Verdict::Clear, oysterBiotoxin("Butter Clams and Varnish Clams"));
  TEST_ASSERT_EQUAL(Verdict::Closed, oysterBiotoxin("Butter Clams,Pacific Oysters"));
  TEST_ASSERT_EQUAL(Verdict::Unclear, oysterBiotoxin("Mussels"));
  TEST_ASSERT_EQUAL(Verdict::Unclear, oysterBiotoxin("Butter Clams,Moon Snails"));
  TEST_ASSERT_EQUAL(Verdict::Unclear, oysterBiotoxin(""));
}

static void test_classification_for_oysters() {
  TEST_ASSERT_EQUAL(Verdict::Clear, oysterClassification("Open"));
  TEST_ASSERT_EQUAL(Verdict::Closed, oysterClassification("Closed"));
  TEST_ASSERT_EQUAL(Verdict::Unclear, oysterClassification("Conditionally Open"));
  TEST_ASSERT_EQUAL(Verdict::Unclear, oysterClassification("Unclassified"));
  TEST_ASSERT_EQUAL(Verdict::Unclear, oysterClassification(""));
}

static ShellfishBeach openBeach(double lon = -122.9, double lat = 47.2) {
  ShellfishBeach b;
  b.found = true;
  b.classification = "Open";
  b.hasPosition = true;
  b.lon = lon;
  b.lat = lat;
  return b;
}

static void test_assess_zones_worst_wins_and_a_missing_zone_is_unclear() {
  const std::vector<ShellfishZone> zones{{"1.01", "None"}, {"1.02", "All Species"}, {"1.03", "Butter Clams,Varnish Clams"}};
  TEST_ASSERT_EQUAL(Verdict::Clear, assessOysters({"1.01", "1.03"}, zones, openBeach(), {}, false, NOW).biotoxin);
  TEST_ASSERT_EQUAL(Verdict::Closed, assessOysters({"1.01", "1.02"}, zones, openBeach(), {}, false, NOW).biotoxin);
  TEST_ASSERT_EQUAL(Verdict::Unclear, assessOysters({"1.01", "9.99"}, zones, openBeach(), {}, false, NOW).biotoxin);
  TEST_ASSERT_EQUAL(Verdict::Closed, assessOysters({"9.99", "1.02"}, zones, openBeach(), {}, false, NOW).biotoxin);
}

static void test_assess_pollution_and_vibrio() {
  const std::vector<ShellfishZone> zones{{"1.01", "None"}};
  const std::vector<Polygon> area{square(-122.9, 47.2)};
  OysterStatus s = assessOysters({"1.01"}, zones, openBeach(), {}, false, NOW);
  TEST_ASSERT_TRUE(s.known);
  TEST_ASSERT_EQUAL_INT64(NOW, s.fetchedAt);
  TEST_ASSERT_EQUAL(Verdict::Clear, s.pollution);
  TEST_ASSERT_FALSE(s.vibrioArea);
  TEST_ASSERT_EQUAL(Verdict::Closed, assessOysters({"1.01"}, zones, openBeach(), area, false, NOW).pollution);
  TEST_ASSERT_EQUAL(Verdict::Unclear, assessOysters({"1.01"}, zones, openBeach(-122.9, 47.2054), area, false, NOW).pollution);
  // The Vibrio answer is passed through (it's worked out once per restart, with inVibrioArea)
  TEST_ASSERT_TRUE(assessOysters({"1.01"}, zones, openBeach(), {}, true, NOW).vibrioArea);
  TEST_ASSERT_TRUE(assessOysters({"1.01"}, zones, ShellfishBeach{}, {}, true, NOW).vibrioArea);
  TEST_ASSERT_TRUE(inVibrioArea(openBeach(), area));
  TEST_ASSERT_TRUE(inVibrioArea(openBeach(-122.9, 47.2054), area));  // near counts
  TEST_ASSERT_FALSE(inVibrioArea(openBeach(-122.9, 47.3), area));
  ShellfishBeach noPosition = openBeach();
  noPosition.hasPosition = false;
  TEST_ASSERT_FALSE(inVibrioArea(noPosition, area));
  // A Closed classification stays closed whatever the areas say
  ShellfishBeach closed = openBeach();
  closed.classification = "Closed";
  TEST_ASSERT_EQUAL(Verdict::Closed, assessOysters({"1.01"}, zones, closed, {}, false, NOW).pollution);
  // No beach, or no position to check the areas with: unclear
  TEST_ASSERT_EQUAL(Verdict::Unclear, assessOysters({"1.01"}, zones, ShellfishBeach{}, {}, false, NOW).pollution);
  ShellfishBeach nowhere = openBeach();
  nowhere.hasPosition = false;
  TEST_ASSERT_EQUAL(Verdict::Unclear, assessOysters({"1.01"}, zones, nowhere, {}, false, NOW).pollution);
}

// ---- The header's text ----

static OysterStatus status(Verdict biotoxin, Verdict pollution, bool vibrio = false, int64_t at = NOW) {
  OysterStatus s;
  s.known = true;
  s.fetchedAt = at;
  s.biotoxin = biotoxin;
  s.pollution = pollution;
  s.vibrioArea = vibrio;
  return s;
}

static void assertMessage(const std::vector<TextPart>& expected, const std::vector<TextPart>& actual) {
  TEST_ASSERT_EQUAL(expected.size(), actual.size());
  for (size_t i = 0; i < expected.size(); i++) {
    TEST_ASSERT_EQUAL_STRING(expected[i].text.c_str(), actual[i].text.c_str());
    TEST_ASSERT_EQUAL(static_cast<int>(expected[i].color), static_cast<int>(actual[i].color));
  }
}

static void test_red_only_for_clear_closures_and_red_wins() {
  const TimeZone z = pacific();
  assertMessage({{"Oysters Closed (biotoxin)", TextColor::Red}},
                oysterMessage(status(Verdict::Closed, Verdict::Clear), NOW, z));
  assertMessage({{"Oysters Closed (pollution)", TextColor::Red}},
                oysterMessage(status(Verdict::Clear, Verdict::Closed), NOW, z));
  assertMessage({{"Oysters Closed (biotoxin, pollution)", TextColor::Red}},
                oysterMessage(status(Verdict::Closed, Verdict::Closed), NOW, z));
  // Red wins: the unclear part isn't mentioned
  assertMessage({{"Oysters Closed (biotoxin)", TextColor::Red}},
                oysterMessage(status(Verdict::Closed, Verdict::Unclear, true), NOW, z));
}

static void test_yellow_check_doh_with_the_reason() {
  const TimeZone z = pacific();
  assertMessage({{"Oysters: Check DOH (pollution)", TextColor::Yellow}},
                oysterMessage(status(Verdict::Clear, Verdict::Unclear), NOW, z));
  assertMessage({{"Oysters: Check DOH (biotoxin)", TextColor::Yellow}},
                oysterMessage(status(Verdict::Unclear, Verdict::Clear), NOW, z));
  assertMessage({{"Oysters: Check DOH (biotoxin, pollution)", TextColor::Yellow}},
                oysterMessage(status(Verdict::Unclear, Verdict::Unclear), NOW, z));
}

static void test_green_with_the_vibrio_note_may_through_september() {
  const TimeZone z = pacific();
  const std::vector<TextPart> green{{"No Oyster Warnings", TextColor::Green}};
  const std::vector<TextPart> withNote{{"No Oyster Warnings", TextColor::Green},
                                       {" \xC2\xB7 ", TextColor::Gray},
                                       {"Vibrio season", TextColor::Yellow}};
  assertMessage(green, oysterMessage(status(Verdict::Clear, Verdict::Clear), NOW, z));
  assertMessage(green, oysterMessage(status(Verdict::Clear, Verdict::Clear, true), NOW, z));  // November
  // Local time: May 1 00:00 PDT is 07:00 UTC; Sep 30 23:59 PDT is Oct 1 06:59 UTC
  const int64_t may1 = utcMs(2027, 5, 1, 7, 0), sep30 = utcMs(2027, 10, 1, 6, 59);
  assertMessage(withNote, oysterMessage(status(Verdict::Clear, Verdict::Clear, true, may1), may1, z));
  assertMessage(withNote, oysterMessage(status(Verdict::Clear, Verdict::Clear, true, sep30), sep30, z));
  assertMessage(green, oysterMessage(status(Verdict::Clear, Verdict::Clear, true, may1 - 1), may1 - 1, z));
  assertMessage(green, oysterMessage(status(Verdict::Clear, Verdict::Clear, true, sep30 + MINUTE_MS), sep30 + MINUTE_MS, z));
  // Only the green message gets the note
  assertMessage({{"Oysters: Check DOH (pollution)", TextColor::Yellow}},
                oysterMessage(status(Verdict::Clear, Verdict::Unclear, true, may1), may1, z));
}

static void test_gray_unknown_without_data_or_after_24_hours() {
  const TimeZone z = pacific();
  const std::vector<TextPart> unknown{{"Oyster Status Unknown", TextColor::Gray}};
  assertMessage(unknown, oysterMessage(OysterStatus{}, NOW, z));
  const OysterStatus s = status(Verdict::Closed, Verdict::Clear);
  assertMessage({{"Oysters Closed (biotoxin)", TextColor::Red}}, oysterMessage(s, NOW + DAY_MS, z));
  assertMessage(unknown, oysterMessage(s, NOW + DAY_MS + 1, z));
}

// ---- The fetch cycle ----

struct Harness {
  FakeNoaa noaa;
  int64_t now = NOW;
  std::vector<std::string> logs;
  TideService service;

  explicit Harness(bool shellfish = true, std::vector<std::string> zones = {"91.01"}, int beach = 292)
      : service(settings(shellfish, zones, beach), noaa.http(), [this] { return now; },
                [this](LogLevel, const std::string& m) { logs.push_back(m); }) {}

  static Settings settings(bool shellfish, const std::vector<std::string>& zones, int beach) {
    Settings s;
    s.query.stationID = "9447130";
    s.observationIntervalMs = DAY_MS;
    s.shellfish = shellfish;
    s.shellfishZones = zones;
    s.shellfishBeach = beach;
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

static void test_fetches_the_four_doh_requests_and_assesses_them() {
  Harness h;
  TEST_ASSERT_TRUE(h.service.poll());
  TEST_ASSERT_EQUAL(4, h.noaa.count("services8\\.arcgis\\.com"));
  TEST_ASSERT_EQUAL(1, h.noaa.count("Biotoxin_Closure_Zones"));
  TEST_ASSERT_EQUAL(1, h.noaa.count("BEACHID%3D292"));
  const OysterStatus& s = h.service.state().oysters;
  TEST_ASSERT_TRUE(s.known);
  TEST_ASSERT_EQUAL_INT64(NOW, s.fetchedAt);
  TEST_ASSERT_EQUAL(Verdict::Clear, s.biotoxin);    // Alki: None
  TEST_ASSERT_EQUAL(Verdict::Closed, s.pollution);  // Lincoln Park: classified Closed
  TEST_ASSERT_FALSE(s.vibrioArea);
  TEST_ASSERT_EQUAL(1, h.logged("DOH shellfish data: biotoxin clear, pollution closed"));
  assertMessage({{"Oysters Closed (pollution)", TextColor::Red}}, oysterMessage(s, h.now, pacific()));
}

static void test_every_six_hours_and_on_double_tap() {
  Harness h;
  h.service.poll();
  TEST_ASSERT_EQUAL_INT64(NOW + 6 * HOUR_MS, h.service.nextDue());
  h.noaa.requested.clear();
  h.now += 6 * HOUR_MS;
  h.service.poll();
  TEST_ASSERT_EQUAL(3, h.noaa.requested.size());  // only DOH, without the Vibrio areas: predictions wait for 00:01
  TEST_ASSERT_EQUAL_INT64(h.now, h.service.state().oysters.fetchedAt);
  h.noaa.requested.clear();
  h.now += HOUR_MS;
  h.service.requestRefresh();
  h.service.poll();
  TEST_ASSERT_EQUAL(3, h.noaa.count("services8\\.arcgis\\.com"));
  TEST_ASSERT_EQUAL(0, h.noaa.count("Vibrio"));
}

// The Vibrio areas: fetched until they work once, then only the answer is kept until the restart
static void test_vibrio_areas_once_per_restart_answer_kept() {
  Harness h;
  // Lincoln Park sits on a made-up Vibrio area, so the kept answer is visible
  h.noaa.override["doh-vibrio.json"] =
      R"({"features":[{"geometry":{"rings":[[[-122.41,47.52],[-122.39,47.52],[-122.39,47.54],[-122.41,47.54],[-122.41,47.52]]]}}]})";
  h.service.poll();
  TEST_ASSERT_EQUAL(1, h.noaa.count("Vibrio"));
  TEST_ASSERT_TRUE(h.service.state().oysters.vibrioArea);
  TEST_ASSERT_EQUAL(1, h.logged("DOH Vibrio areas: the beach is in one (kept until the next restart)"));
  TEST_ASSERT_EQUAL(1, h.logged("DOH shellfish data: biotoxin clear, pollution closed, Vibrio area"));
  for (int i = 0; i < 4; i++) {
    h.now += 6 * HOUR_MS;
    h.service.poll();
  }
  h.service.requestRefresh();
  h.service.poll();
  TEST_ASSERT_EQUAL(1, h.noaa.count("Vibrio"));  // never again
  TEST_ASSERT_TRUE(h.service.state().oysters.vibrioArea);
}

// A failed Vibrio download leaves the note off, doesn't fail the rest, and is retried next time
static void test_vibrio_failure_does_not_block_and_is_retried() {
  bool down = true;
  Harness h;
  h.noaa.fail = [&down](const std::string& r) { return down && r.find("Vibrio") != std::string::npos; };
  h.service.poll();
  const OysterStatus& s = h.service.state().oysters;
  TEST_ASSERT_TRUE(s.known);
  TEST_ASSERT_EQUAL(Verdict::Closed, s.pollution);
  TEST_ASSERT_FALSE(s.vibrioArea);
  TEST_ASSERT_EQUAL(1, h.logged("DOH Vibrio areas unavailable, retrying with the next DOH fetch: DOH: HTTP 500"));
  TEST_ASSERT_EQUAL(0, h.logged("DOH shellfish data unavailable"));
  down = false;
  h.now += 6 * HOUR_MS;
  h.service.poll();
  TEST_ASSERT_EQUAL(2, h.noaa.count("Vibrio"));
  TEST_ASSERT_EQUAL(1, h.logged("DOH Vibrio areas: the beach is not in one"));
  h.now += 6 * HOUR_MS;
  h.service.poll();
  TEST_ASSERT_EQUAL(2, h.noaa.count("Vibrio"));
}

// Without the beach's position there is nothing to check the areas against: not fetched, tried again
static void test_vibrio_waits_for_the_beach_position() {
  Harness h;
  h.noaa.override["doh-beach-292.json"] = R"({"features":[{"attributes":{"CLASSIFICATION":"Open"}}]})";
  h.service.poll();
  TEST_ASSERT_EQUAL(0, h.noaa.count("Vibrio"));
  h.noaa.override.erase("doh-beach-292.json");
  h.now += 6 * HOUR_MS;
  h.service.poll();
  TEST_ASSERT_EQUAL(1, h.noaa.count("Vibrio"));
}

static void test_a_failure_keeps_the_last_result_and_is_logged_once() {
  bool down = false;
  Harness h;
  h.noaa.fail = [&down](const std::string& r) { return down && r.find("Polluted") != std::string::npos; };
  h.service.poll();
  const int64_t first = h.service.state().oysters.fetchedAt;
  down = true;
  for (int i = 0; i < 2; i++) {
    h.now += 6 * HOUR_MS;
    h.service.poll();
  }
  TEST_ASSERT_EQUAL_INT64(first, h.service.state().oysters.fetchedAt);
  TEST_ASSERT_EQUAL(Verdict::Closed, h.service.state().oysters.pollution);
  TEST_ASSERT_EQUAL(1, h.logged("DOH shellfish data unavailable, retrying every 360 min: DOH: HTTP 500"));
  down = false;
  h.now += 6 * HOUR_MS;
  h.service.poll();
  TEST_ASSERT_EQUAL(1, h.logged("DOH shellfish data: working again"));
  TEST_ASSERT_EQUAL_INT64(h.now, h.service.state().oysters.fetchedAt);
}

static void test_unknown_ids_are_logged_and_unclear() {
  Harness h(true, {"91.01", "99.99"}, 999999);
  h.noaa.override["doh-beach-999999.json"] = R"({"features":[]})";
  h.service.poll();
  TEST_ASSERT_EQUAL(1, h.logged("DOH: no biotoxin zone 99.99"));
  TEST_ASSERT_EQUAL(1, h.logged("DOH: no beach 999999"));
  TEST_ASSERT_EQUAL(Verdict::Unclear, h.service.state().oysters.biotoxin);
  TEST_ASSERT_EQUAL(Verdict::Unclear, h.service.state().oysters.pollution);
}

static void test_off_without_settings_nothing_is_fetched_from_doh() {
  Harness h(false);
  h.service.poll();
  TEST_ASSERT_EQUAL(0, h.noaa.count("arcgis"));
  TEST_ASSERT_FALSE(h.service.state().oysters.known);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_requests_ask_only_for_the_configured_ids);
  RUN_TEST(test_recording_names);
  RUN_TEST(test_zone_list_setting);
  RUN_TEST(test_zones_from_doh);
  RUN_TEST(test_arcgis_errors_and_non_json_are_errors);
  RUN_TEST(test_beach_from_doh);
  RUN_TEST(test_areas_from_doh);
  RUN_TEST(test_inside_near_and_outside);
  RUN_TEST(test_seattle_beach_is_far_from_vibrio_areas);
  RUN_TEST(test_biotoxin_species_for_oysters);
  RUN_TEST(test_classification_for_oysters);
  RUN_TEST(test_assess_zones_worst_wins_and_a_missing_zone_is_unclear);
  RUN_TEST(test_assess_pollution_and_vibrio);
  RUN_TEST(test_red_only_for_clear_closures_and_red_wins);
  RUN_TEST(test_yellow_check_doh_with_the_reason);
  RUN_TEST(test_green_with_the_vibrio_note_may_through_september);
  RUN_TEST(test_gray_unknown_without_data_or_after_24_hours);
  RUN_TEST(test_fetches_the_four_doh_requests_and_assesses_them);
  RUN_TEST(test_every_six_hours_and_on_double_tap);
  RUN_TEST(test_vibrio_areas_once_per_restart_answer_kept);
  RUN_TEST(test_vibrio_failure_does_not_block_and_is_retried);
  RUN_TEST(test_vibrio_waits_for_the_beach_position);
  RUN_TEST(test_a_failure_keeps_the_last_result_and_is_logged_once);
  RUN_TEST(test_unknown_ids_are_logged_and_unclear);
  RUN_TEST(test_off_without_settings_nothing_is_fetched_from_doh);
  return UNITY_END();
}
