// Double-tap detection and the manual-refresh cooldown. The cooldown cases follow
// MMM-WaStateFerry's tests/fetching.test.js (button presses and buttonCooldown).
#include <unity.h>

#include "manual_refresh.h"

using namespace tide;

void setUp() {}
void tearDown() {}

// Finger down at `at` for `holdMs`, sampled every 20 ms; returns true if any sample reported a double tap
static bool tap(DoubleTapDetector& d, uint32_t at, int x = 400, int y = 240, uint32_t holdMs = 80) {
  bool fired = false;
  for (uint32_t t = at; t < at + holdMs; t += 20) fired |= d.update(true, x, y, t);
  fired |= d.update(false, 0, 0, at + holdMs);
  return fired;
}

void test_two_quick_taps_are_a_double_tap() {
  DoubleTapDetector d;
  TEST_ASSERT_FALSE(tap(d, 1000));
  TEST_ASSERT_TRUE(tap(d, 1300));
}

void test_a_single_tap_is_not() {
  DoubleTapDetector d;
  TEST_ASSERT_FALSE(tap(d, 1000));
  for (uint32_t t = 1100; t < 3000; t += 20) TEST_ASSERT_FALSE(d.update(false, 0, 0, t));
}

void test_taps_too_far_apart_in_time_are_not() {
  DoubleTapDetector d;
  TEST_ASSERT_FALSE(tap(d, 1000));                         // ends at 1080
  TEST_ASSERT_FALSE(tap(d, 1080 + DOUBLE_TAP_GAP_MS + 1));  // too late: becomes the new first tap
  TEST_ASSERT_TRUE(tap(d, 1800));                          // ...so this one completes a double
}

void test_taps_in_different_places_are_not() {
  DoubleTapDetector d;
  TEST_ASSERT_FALSE(tap(d, 1000, 100, 100));
  TEST_ASSERT_FALSE(tap(d, 1300, 700, 400));
}

void test_a_long_press_is_not_a_tap() {
  DoubleTapDetector d;
  TEST_ASSERT_FALSE(tap(d, 1000, 400, 240, TAP_MAX_MS + 100));
  TEST_ASSERT_FALSE(tap(d, 1600));  // only one real tap so far
  TEST_ASSERT_TRUE(tap(d, 1900));
}

void test_a_swipe_is_not_a_tap() {
  DoubleTapDetector d;
  TEST_ASSERT_FALSE(tap(d, 1000));
  d.update(true, 400, 240, 1300);
  d.update(true, 500, 240, 1320);  // moved 100 px
  TEST_ASSERT_FALSE(d.update(false, 0, 0, 1340));
}

void test_a_third_tap_does_not_fire_again() {
  DoubleTapDetector d;
  TEST_ASSERT_FALSE(tap(d, 1000));
  TEST_ASSERT_TRUE(tap(d, 1200));
  TEST_ASSERT_FALSE(tap(d, 1400));
}

void test_first_manual_refresh_always_runs() {
  ManualRefreshGate gate(30000);
  TEST_ASSERT_TRUE(gate.tryStart(0));
}

void test_manual_refreshes_inside_the_cooldown_are_ignored() {
  ManualRefreshGate gate(30000);
  TEST_ASSERT_TRUE(gate.tryStart(5000));
  TEST_ASSERT_FALSE(gate.tryStart(15000));
  TEST_ASSERT_FALSE(gate.tryStart(34999));
  TEST_ASSERT_TRUE(gate.tryStart(35000));  // once the cooldown has passed
  TEST_ASSERT_FALSE(gate.tryStart(40000));  // ...and it starts again from there
}

void test_ignored_requests_do_not_extend_the_cooldown() {
  ManualRefreshGate gate(30000);
  TEST_ASSERT_TRUE(gate.tryStart(0));
  TEST_ASSERT_FALSE(gate.tryStart(29000));
  TEST_ASSERT_TRUE(gate.tryStart(30000));
}

void test_cooldown_survives_millis_wraparound() {
  ManualRefreshGate gate(30000);
  TEST_ASSERT_TRUE(gate.tryStart(0xFFFFFFFFu - 10000));
  TEST_ASSERT_FALSE(gate.tryStart(5000));   // 15 s later, after the wrap
  TEST_ASSERT_TRUE(gate.tryStart(20000));   // 30 s later
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_two_quick_taps_are_a_double_tap);
  RUN_TEST(test_a_single_tap_is_not);
  RUN_TEST(test_taps_too_far_apart_in_time_are_not);
  RUN_TEST(test_taps_in_different_places_are_not);
  RUN_TEST(test_a_long_press_is_not_a_tap);
  RUN_TEST(test_a_swipe_is_not_a_tap);
  RUN_TEST(test_a_third_tap_does_not_fire_again);
  RUN_TEST(test_first_manual_refresh_always_runs);
  RUN_TEST(test_manual_refreshes_inside_the_cooldown_are_ignored);
  RUN_TEST(test_ignored_requests_do_not_extend_the_cooldown);
  RUN_TEST(test_cooldown_survives_millis_wraparound);
  return UNITY_END();
}
