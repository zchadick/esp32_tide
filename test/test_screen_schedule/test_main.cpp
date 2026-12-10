// The nightly screen-off hours, waking with a double tap, and the flash before the daily reboot
#include <unity.h>

#include <cstdio>
#include <string>

#include "screen_schedule.h"

using namespace tide;

void setUp() {}
void tearDown() {}

static TimeZone seattle() {
  TimeZone z;
  std::string error;
  z.parse("PST8PDT,M3.2.0,M11.1.0", error);
  return z;
}
static const TimeZone kZone = seattle();

// UTC ms for a Seattle date ("YYYY-MM-DD") and clock time
static int64_t at(const char* date, int hour, int minute, int second = 0) {
  int y, m, d;
  sscanf(date, "%d-%d-%d", &y, &m, &d);
  return kZone.localToUtc(y, m, d, hour, minute) + second * 1000LL;
}

static const ScreenHours kNight{0, 0, 6, 0};  // midnight to 6 AM, the default

void test_off_hours_edges() {
  TEST_ASSERT_FALSE(inScreenOffHours(at("2026-11-28", 23, 59, 59), kNight, kZone));
  TEST_ASSERT_TRUE(inScreenOffHours(at("2026-11-29", 0, 0), kNight, kZone));
  TEST_ASSERT_TRUE(inScreenOffHours(at("2026-11-29", 3, 0), kNight, kZone));
  TEST_ASSERT_TRUE(inScreenOffHours(at("2026-11-29", 5, 59, 59), kNight, kZone));
  TEST_ASSERT_FALSE(inScreenOffHours(at("2026-11-29", 6, 0), kNight, kZone));
  TEST_ASSERT_FALSE(inScreenOffHours(at("2026-11-29", 12, 0), kNight, kZone));
}

void test_off_hours_can_wrap_past_midnight() {
  const ScreenHours late{22, 30, 5, 15};
  TEST_ASSERT_FALSE(inScreenOffHours(at("2026-11-28", 22, 29), late, kZone));
  TEST_ASSERT_TRUE(inScreenOffHours(at("2026-11-28", 22, 30), late, kZone));
  TEST_ASSERT_TRUE(inScreenOffHours(at("2026-11-29", 1, 0), late, kZone));
  TEST_ASSERT_TRUE(inScreenOffHours(at("2026-11-29", 5, 14), late, kZone));
  TEST_ASSERT_FALSE(inScreenOffHours(at("2026-11-29", 5, 15), late, kZone));
}

void test_equal_times_never_turn_off() {
  const ScreenHours never{6, 0, 6, 0};
  for (int hour = 0; hour < 24; hour++) TEST_ASSERT_FALSE(inScreenOffHours(at("2026-11-28", hour, 0), never, kZone));
}

void test_off_hours_follow_seattle_time_across_daylight_changes() {
  // Fall back (2026-11-01): 1 AM happens twice, both inside the off hours
  const int64_t firstOne = at("2026-11-01", 1, 30);
  TEST_ASSERT_TRUE(inScreenOffHours(firstOne, kNight, kZone));
  TEST_ASSERT_TRUE(inScreenOffHours(firstOne + HOUR_MS, kNight, kZone));
  TEST_ASSERT_FALSE(inScreenOffHours(at("2026-11-01", 6, 0), kNight, kZone));
  // Spring forward (2026-03-08): 2 AM is skipped; 6 AM still turns the screen on
  TEST_ASSERT_TRUE(inScreenOffHours(at("2026-03-08", 1, 59), kNight, kZone));
  TEST_ASSERT_TRUE(inScreenOffHours(at("2026-03-08", 5, 59), kNight, kZone));
  TEST_ASSERT_FALSE(inScreenOffHours(at("2026-03-08", 6, 0), kNight, kZone));
}

void test_screen_follows_the_off_hours_without_a_wake() {
  ScreenSchedule s(kNight, kZone);
  TEST_ASSERT_TRUE(s.screenOn(at("2026-11-28", 23, 59)));
  TEST_ASSERT_FALSE(s.screenOn(at("2026-11-29", 0, 0)));
  TEST_ASSERT_FALSE(s.screenOn(at("2026-11-29", 4, 0)));
  TEST_ASSERT_TRUE(s.screenOn(at("2026-11-29", 6, 0)));
  TEST_ASSERT_EQUAL_INT64(0, s.wokenUntil());
}

void test_a_wake_lasts_until_the_next_midnight() {
  ScreenSchedule s(kNight, kZone);
  s.wake(at("2026-11-29", 2, 0));
  TEST_ASSERT_EQUAL_INT64(at("2026-11-30", 0, 0), s.wokenUntil());
  TEST_ASSERT_TRUE(s.screenOn(at("2026-11-29", 2, 0)));
  TEST_ASSERT_TRUE(s.screenOn(at("2026-11-29", 5, 59)));
  TEST_ASSERT_TRUE(s.screenOn(at("2026-11-29", 23, 59)));
  TEST_ASSERT_FALSE(s.screenOn(at("2026-11-30", 0, 0)));
  TEST_ASSERT_FALSE(s.screenOn(at("2026-11-30", 5, 0)));
}

void test_a_wake_survives_a_restart_via_restore() {
  ScreenSchedule before(kNight, kZone);
  before.wake(at("2026-11-29", 3, 0));
  ScreenSchedule after(kNight, kZone);  // the board after its 4:00 AM reboot
  after.restoreWake(before.wokenUntil());
  TEST_ASSERT_TRUE(after.screenOn(at("2026-11-29", 4, 1)));
  TEST_ASSERT_FALSE(after.screenOn(at("2026-11-30", 0, 1)));
}

void test_a_stale_wake_is_ignored() {
  ScreenSchedule s(kNight, kZone);
  s.restoreWake(at("2026-11-28", 0, 0));  // ended a day ago
  TEST_ASSERT_FALSE(s.screenOn(at("2026-11-29", 3, 0)));
}

void test_flash_runs_one_minute_before_the_reboot() {
  const int64_t reboot = at("2026-11-29", 4, 0);
  TEST_ASSERT_EQUAL_INT64(-1, flashColorAt(reboot - FLASH_LEAD_MS - 1, reboot));
  TEST_ASSERT_EQUAL_INT64(0xff0000, flashColorAt(reboot - FLASH_LEAD_MS, reboot));
  TEST_ASSERT_EQUAL_INT64(0x00ff00, flashColorAt(reboot - FLASH_LEAD_MS + FLASH_STEP_MS, reboot));
  TEST_ASSERT_EQUAL_INT64(0x0000ff, flashColorAt(reboot - FLASH_LEAD_MS + 2 * FLASH_STEP_MS, reboot));
  TEST_ASSERT_EQUAL_INT64(0xffffff, flashColorAt(reboot - FLASH_LEAD_MS + 3 * FLASH_STEP_MS, reboot));
  TEST_ASSERT_EQUAL_INT64(0x000000, flashColorAt(reboot - FLASH_LEAD_MS + 5 * FLASH_STEP_MS - 1, reboot));
  TEST_ASSERT_EQUAL_INT64(-1, flashColorAt(reboot - FLASH_LEAD_MS + 5 * FLASH_STEP_MS, reboot));
  TEST_ASSERT_EQUAL_INT64(-1, flashColorAt(reboot, reboot));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_off_hours_edges);
  RUN_TEST(test_off_hours_can_wrap_past_midnight);
  RUN_TEST(test_equal_times_never_turn_off);
  RUN_TEST(test_off_hours_follow_seattle_time_across_daylight_changes);
  RUN_TEST(test_screen_follows_the_off_hours_without_a_wake);
  RUN_TEST(test_a_wake_lasts_until_the_next_midnight);
  RUN_TEST(test_a_wake_survives_a_restart_via_restore);
  RUN_TEST(test_a_stale_wake_is_ignored);
  RUN_TEST(test_flash_runs_one_minute_before_the_reboot);
  return UNITY_END();
}
