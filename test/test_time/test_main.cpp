// Ported from MMM-TideChartSVG tests/tideTime.test.js, plus the POSIX TZ rules the board uses in
// place of IANA names.
#include <unity.h>

#include "tide_time.h"

using namespace tide;

static TimeZone zone(const char* rule) {
  TimeZone z;
  std::string error;
  TEST_ASSERT_TRUE_MESSAGE(z.parse(rule, error), error.c_str());
  return z;
}

static const char* LA = "PST8PDT,M3.2.0,M11.1.0";

void setUp() {}
void tearDown() {}

static void test_civil_round_trip() {
  TEST_ASSERT_EQUAL_INT64(0, daysFromCivil(1970, 1, 1));
  TEST_ASSERT_EQUAL_INT64(1795132800000LL, utcMs(2026, 11, 20, 0, 0));
  int y, m, d;
  civilFromDays(daysFromCivil(2028, 2, 29), y, m, d);
  TEST_ASSERT_EQUAL(2028, y);
  TEST_ASSERT_EQUAL(2, m);
  TEST_ASSERT_EQUAL(29, d);
  // Runs over like Date.UTC
  TEST_ASSERT_EQUAL_INT64(utcMs(2027, 1, 1, 0, 0), utcMs(2026, 12, 32, 0, 0));
  TEST_ASSERT_EQUAL_INT64(utcMs(2027, 1, 1, 0, 0), utcMs(2026, 13, 1, 0, 0));
}

static void test_chart_window_today_to_day_after_tomorrow() {
  const TimeZone la = zone(LA);
  const ChartWindow w = chartWindow(utcMs(2026, 11, 9, 23, 30), la);  // 15:30 PST, Nov 9
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 9, 8, 0), w.start);
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 10, 8, 0), w.mid);
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 11, 8, 0), w.end);
}

static void test_chart_window_uses_local_date() {
  const ChartWindow w = chartWindow(utcMs(2026, 11, 10, 3, 0), zone(LA));  // still Nov 9 in Seattle
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 9, 8, 0), w.start);
}

static void test_chart_window_49_hours_when_daylight_time_ends() {
  const ChartWindow w = chartWindow(utcMs(2026, 11, 1, 12, 0), zone(LA));
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 1, 7, 0), w.start);
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 2, 8, 0), w.mid);
  TEST_ASSERT_EQUAL_INT64(49 * HOUR_MS, w.end - w.start);
}

static void test_chart_window_47_hours_when_daylight_time_starts() {
  const ChartWindow w = chartWindow(utcMs(2026, 3, 8, 18, 0), zone(LA));
  TEST_ASSERT_EQUAL_INT64(47 * HOUR_MS, w.end - w.start);
}

static void test_next_daily_refresh() {
  const TimeZone la = zone(LA);
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 10, 8, 1), nextDailyRefresh(utcMs(2026, 11, 9, 23, 30), la));
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 10, 8, 1), nextDailyRefresh(utcMs(2026, 11, 10, 8, 0, 30), la));
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 11, 8, 1), nextDailyRefresh(utcMs(2026, 11, 10, 8, 1), la));
}

static void test_other_zones() {
  const int64_t now = utcMs(2026, 11, 9, 12, 0);
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 9, 5, 0), chartWindow(now, zone("EST5EDT,M3.2.0,M11.1.0")).start);
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 9, 10, 0), chartWindow(now, zone("HST10")).start);
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 9, 0, 0), chartWindow(now, zone("UTC0")).start);
}

static void test_southern_hemisphere_and_quoted_names() {
  // New Zealand: daylight time from the last Sunday in September to the first Sunday in April
  const TimeZone nz = zone("NZST-12NZDT,M9.5.0,M4.1.0/3");
  TEST_ASSERT_EQUAL_INT64(13 * HOUR_MS, nz.offsetAt(utcMs(2026, 1, 15, 0, 0)));
  TEST_ASSERT_EQUAL_INT64(12 * HOUR_MS, nz.offsetAt(utcMs(2026, 7, 15, 0, 0)));
  // Names in angle brackets, half-hour offsets
  const TimeZone india = zone("<+0530>-5:30");
  TEST_ASSERT_EQUAL_INT64(5 * HOUR_MS + 30 * MINUTE_MS, india.offsetAt(utcMs(2026, 7, 15, 0, 0)));
}

static void test_daylight_time_switches_at_2am_local() {
  const TimeZone la = zone(LA);
  // 2026-03-08 02:00 PST = 10:00 UTC; 2026-11-01 02:00 PDT = 09:00 UTC
  TEST_ASSERT_EQUAL_INT64(-8 * HOUR_MS, la.offsetAt(utcMs(2026, 3, 8, 9, 59)));
  TEST_ASSERT_EQUAL_INT64(-7 * HOUR_MS, la.offsetAt(utcMs(2026, 3, 8, 10, 0)));
  TEST_ASSERT_EQUAL_INT64(-7 * HOUR_MS, la.offsetAt(utcMs(2026, 11, 1, 8, 59)));
  TEST_ASSERT_EQUAL_INT64(-8 * HOUR_MS, la.offsetAt(utcMs(2026, 11, 1, 9, 0)));
}

static void test_bad_rules_are_errors() {
  TimeZone z;
  std::string error;
  TEST_ASSERT_FALSE(z.parse("America/Los_Angeles", error));
  TEST_ASSERT_TRUE(error.find("POSIX") != std::string::npos);
  TEST_ASSERT_FALSE(z.parse("PST8PDT", error));  // daylight time without rules
  TEST_ASSERT_FALSE(z.parse("PST8PDT,J60,J300", error));
  TEST_ASSERT_FALSE(z.parse("", error));
}

static void test_labels() {
  const TimeZone la = zone(LA);
  const int64_t t = utcMs(2026, 11, 9, 21, 44);
  TEST_ASSERT_EQUAL_STRING("13:44", formatTime(t, la).c_str());
  TEST_ASSERT_EQUAL_STRING("00:05", formatTime(utcMs(2026, 11, 10, 8, 5), la).c_str());
  TEST_ASSERT_EQUAL_STRING("Mon", formatDay(t, la).c_str());
  TEST_ASSERT_EQUAL_STRING("Mon, Nov 9", formatDate(t, la).c_str());
  TEST_ASSERT_EQUAL_STRING("2026-11-09 13:44", formatLogTime(t, la).c_str());
}

static void test_clock_colon_blinks_each_second() {
  const int64_t t = utcMs(2026, 11, 9, 21, 44);  // :00 seconds
  TEST_ASSERT_TRUE(clockColonShown(t));
  TEST_ASSERT_TRUE(clockColonShown(t + 999));
  TEST_ASSERT_FALSE(clockColonShown(t + 1000));
  TEST_ASSERT_FALSE(clockColonShown(t + 1999));
  TEST_ASSERT_TRUE(clockColonShown(t + 2000));
  TEST_ASSERT_FALSE(clockColonShown(t + 59000));
}

static void test_next_time_of_day() {
  const TimeZone la = zone(LA);
  // 4:00 AM reboot: from 15:30 PST Nov 9 → 4:00 PST Nov 10 = 12:00 UTC
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 10, 12, 0), nextTimeOfDay(utcMs(2026, 11, 9, 23, 30), la, 4, 0));
  // Exactly at the time: the next day's
  TEST_ASSERT_EQUAL_INT64(utcMs(2026, 11, 11, 12, 0), nextTimeOfDay(utcMs(2026, 11, 10, 12, 0), la, 4, 0));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_civil_round_trip);
  RUN_TEST(test_chart_window_today_to_day_after_tomorrow);
  RUN_TEST(test_chart_window_uses_local_date);
  RUN_TEST(test_chart_window_49_hours_when_daylight_time_ends);
  RUN_TEST(test_chart_window_47_hours_when_daylight_time_starts);
  RUN_TEST(test_next_daily_refresh);
  RUN_TEST(test_other_zones);
  RUN_TEST(test_southern_hemisphere_and_quoted_names);
  RUN_TEST(test_daylight_time_switches_at_2am_local);
  RUN_TEST(test_bad_rules_are_errors);
  RUN_TEST(test_labels);
  RUN_TEST(test_clock_colon_blinks_each_second);
  RUN_TEST(test_next_time_of_day);
  return UNITY_END();
}
