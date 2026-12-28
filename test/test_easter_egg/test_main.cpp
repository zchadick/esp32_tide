// EASTER EGG (see lib/tide_core/src/easter_egg.h): its schedule, the poster's decoding and the
// glitched frames
#include <unity.h>

#include <vector>

#include "easter_egg.h"

using namespace tide;

void setUp() {}
void tearDown() {}

constexpr size_t PIXELS = static_cast<size_t>(EGG_W) * EGG_H;

// A test poster: each pixel's value says where it came from (row in the high bits, column low)
static std::vector<uint16_t> poster() {
  std::vector<uint16_t> p(PIXELS);
  for (int y = 0; y < EGG_H; y++)
    for (int x = 0; x < EGG_W; x++) p[y * EGG_W + x] = static_cast<uint16_t>(((y & 0x1f) << 11) | (x & 0x7ff));
  return p;
}
static const std::vector<uint16_t> kPoster = poster();
static uint16_t at(const std::vector<uint16_t>& img, int x, int y) { return img[y * EGG_W + x]; }

void test_random_range_includes_both_ends_and_repeats_from_a_seed() {
  EggRandom a(42), b(42);
  bool sawLo = false, sawHi = false;
  for (int i = 0; i < 2000; i++) {
    const int64_t v = a.range(1, 4);
    TEST_ASSERT_EQUAL(v, b.range(1, 4));
    TEST_ASSERT_TRUE(v >= 1 && v <= 4);
    sawLo |= v == 1;
    sawHi |= v == 4;
  }
  TEST_ASSERT_TRUE(sawLo && sawHi);
  EggRandom zero(0);  // a zero seed would stick at zero; it is replaced
  TEST_ASSERT_NOT_EQUAL(0, zero.next());
}

void test_first_showing_is_4_to_8_hours_after_start() {
  for (uint32_t seed = 1; seed <= 200; seed++) {
    const uint32_t start = 5000;
    EasterEggSchedule s(seed, start);
    const uint32_t gap = s.nextAt() - start;
    TEST_ASSERT_TRUE(gap >= EGG_MIN_GAP_MS && gap <= EGG_MAX_GAP_MS);
    TEST_ASSERT_FALSE(s.due(start));
    TEST_ASSERT_FALSE(s.due(s.nextAt() - 1));
    TEST_ASSERT_TRUE(s.due(s.nextAt()));
    TEST_ASSERT_TRUE(s.due(s.nextAt() + 60000));
  }
}

void test_each_showing_lasts_1_to_4_seconds_and_schedules_the_next() {
  EasterEggSchedule s(7, 0);
  bool sawShort = false, sawLong = false;
  uint32_t now = 0;
  for (int i = 0; i < 500; i++) {
    now = s.nextAt();
    const uint32_t duration = s.begin(now);
    TEST_ASSERT_TRUE(duration >= EGG_MIN_SHOW_MS && duration <= EGG_MAX_SHOW_MS);
    sawShort |= duration < 1500;
    sawLong |= duration > 3500;
    const uint32_t gap = s.nextAt() - now;
    TEST_ASSERT_TRUE(gap >= EGG_MIN_GAP_MS && gap <= EGG_MAX_GAP_MS);
    TEST_ASSERT_FALSE(s.due(now));
  }
  TEST_ASSERT_TRUE(sawShort && sawLong);
}

void test_postpone_picks_a_new_time_after_now() {
  EasterEggSchedule s(9, 0);
  const uint32_t now = s.nextAt() + 1000;  // fell due during the night
  TEST_ASSERT_TRUE(s.due(now));
  s.postpone(now);
  TEST_ASSERT_FALSE(s.due(now));
  const uint32_t gap = s.nextAt() - now;
  TEST_ASSERT_TRUE(gap >= EGG_MIN_GAP_MS && gap <= EGG_MAX_GAP_MS);
}

void test_schedule_survives_millis_wraparound() {
  const uint32_t start = 0xffffffffu - 1000;
  EasterEggSchedule s(3, start);
  TEST_ASSERT_TRUE(s.nextAt() < start);  // wrapped past zero
  TEST_ASSERT_FALSE(s.due(start));
  TEST_ASSERT_FALSE(s.due(0));
  TEST_ASSERT_TRUE(s.due(s.nextAt()));
}

void test_custom_gaps_for_test_builds() {
  EasterEggSchedule s(5, 0, 60000, 60000);
  TEST_ASSERT_EQUAL_UINT32(60000, s.nextAt());
}

void test_decode_unpacks_runs() {
  const uint16_t rle[] = {3, 0x1111, 1, 0x2222, 2, 0x3333};
  uint16_t out[6] = {};
  TEST_ASSERT_TRUE(decodeEggImage(rle, 6, out, 6));
  const uint16_t want[] = {0x1111, 0x1111, 0x1111, 0x2222, 0x3333, 0x3333};
  TEST_ASSERT_EQUAL_HEX16_ARRAY(want, out, 6);
}

void test_decode_rejects_data_of_the_wrong_size() {
  const uint16_t rle[] = {3, 0x1111, 4, 0x2222};
  uint16_t out[6] = {};
  TEST_ASSERT_FALSE(decodeEggImage(rle, 4, out, 6));  // 7 pixels: too many
  TEST_ASSERT_FALSE(decodeEggImage(rle, 2, out, 6));  // 3 pixels: too few
  TEST_ASSERT_FALSE(decodeEggImage(rle, 3, out, 6));  // half a pair
}

void test_a_clean_frame_is_the_poster() {
  GlitchFrame f;
  std::vector<uint16_t> out(PIXELS);
  renderGlitchFrame(f, kPoster.data(), nullptr, 0, 0, out.data());
  TEST_ASSERT_TRUE(out == kPoster);
}

void test_a_black_frame() {
  GlitchFrame f;
  f.black = true;
  std::vector<uint16_t> out(PIXELS, 0xffff);
  renderGlitchFrame(f, kPoster.data(), nullptr, 0, 0, out.data());
  for (uint16_t c : out) TEST_ASSERT_EQUAL_HEX16(0, c);
}

void test_a_band_slides_sideways_and_wraps() {
  GlitchFrame f;
  f.bandCount = 1;
  f.bands[0] = {100, 10, 50, -1};
  std::vector<uint16_t> out(PIXELS);
  renderGlitchFrame(f, kPoster.data(), nullptr, 0, 0, out.data());
  TEST_ASSERT_EQUAL_HEX16(at(kPoster, 0, 105), at(out, 50, 105));
  TEST_ASSERT_EQUAL_HEX16(at(kPoster, EGG_W - 50, 105), at(out, 0, 105));  // wrapped in from the right
  TEST_ASSERT_EQUAL_HEX16(at(kPoster, 0, 99), at(out, 0, 99));             // above the band: untouched
  TEST_ASSERT_EQUAL_HEX16(at(kPoster, 0, 110), at(out, 0, 110));           // below it: untouched
}

void test_a_smeared_band_repeats_one_row() {
  GlitchFrame f;
  f.bandCount = 1;
  f.bands[0] = {200, 5, 0, 20};
  std::vector<uint16_t> out(PIXELS);
  renderGlitchFrame(f, kPoster.data(), nullptr, 0, 0, out.data());
  for (int y = 200; y < 205; y++) TEST_ASSERT_EQUAL_HEX16(at(kPoster, 33, 20), at(out, 33, y));
}

void test_roll_moves_the_poster_down() {
  GlitchFrame f;
  f.roll = 30;
  std::vector<uint16_t> out(PIXELS);
  renderGlitchFrame(f, kPoster.data(), nullptr, 0, 0, out.data());
  TEST_ASSERT_EQUAL_HEX16(at(kPoster, 7, 0), at(out, 7, 30));
  TEST_ASSERT_EQUAL_HEX16(at(kPoster, 7, EGG_H - 30), at(out, 7, 0));
}

void test_tearing_shows_the_screen_behind_below_the_tear() {
  // The screen behind: 100 rows of 0x0aaa whose top is screen row 300
  std::vector<uint16_t> old(static_cast<size_t>(EGG_W) * 100, 0x0aaa);
  GlitchFrame f;
  f.tearY = 250;
  std::vector<uint16_t> out(PIXELS);
  renderGlitchFrame(f, kPoster.data(), old.data(), 300, 100, out.data());
  TEST_ASSERT_EQUAL_HEX16(at(kPoster, 5, 249), at(out, 5, 249));  // above the tear: the poster
  TEST_ASSERT_EQUAL_HEX16(0, at(out, 5, 250));                     // below, outside the chart: black
  TEST_ASSERT_EQUAL_HEX16(0x0aaa, at(out, 5, 300));                // the chart
  TEST_ASSERT_EQUAL_HEX16(0x0aaa, at(out, 5, 399));
  TEST_ASSERT_EQUAL_HEX16(0, at(out, 5, 400));
}

void test_the_old_screen_flickers_back_for_a_whole_frame() {
  std::vector<uint16_t> old(static_cast<size_t>(EGG_W) * 100, 0x0aaa);
  GlitchFrame f;
  f.oldOnly = true;
  std::vector<uint16_t> out(PIXELS);
  renderGlitchFrame(f, kPoster.data(), old.data(), 50, 100, out.data());
  TEST_ASSERT_EQUAL_HEX16(0, at(out, 5, 10));
  TEST_ASSERT_EQUAL_HEX16(0x0aaa, at(out, 5, 60));
  renderGlitchFrame(f, kPoster.data(), nullptr, 0, 0, out.data());  // no chart yet: black
  TEST_ASSERT_EQUAL_HEX16(0, at(out, 5, 60));
}

void test_red_shift_takes_red_from_the_right() {
  GlitchFrame f;
  f.redShift = 4;
  std::vector<uint16_t> out(PIXELS);
  std::vector<uint16_t> img(PIXELS);
  for (size_t i = 0; i < PIXELS; i++) img[i] = static_cast<uint16_t>(0xf800 | (i & 0x07ff));
  img[3 * EGG_W + 14] = 0x0000;  // no red at column 14 of row 3
  renderGlitchFrame(f, img.data(), nullptr, 0, 0, out.data());
  TEST_ASSERT_EQUAL_HEX16(img[3 * EGG_W + 10] & 0x07ff, at(out, 10, 3));  // red from 4 to the right: none
  TEST_ASSERT_EQUAL_HEX16(img[3 * EGG_W + 11], at(out, 11, 3));
}

void test_static_keeps_the_rows_own_colors() {
  GlitchFrame f;
  f.noiseY = 40;
  f.noiseH = 3;
  f.noiseSeed = 1234;
  std::vector<uint16_t> out(PIXELS);
  renderGlitchFrame(f, kPoster.data(), nullptr, 0, 0, out.data());
  int moved = 0;
  for (int x = 0; x < EGG_W; x++) {
    const uint16_t c = at(out, x, 41);
    TEST_ASSERT_EQUAL(41 & 0x1f, c >> 11);  // a pixel from the same row
    moved += (c & 0x7ff) != x;
  }
  TEST_ASSERT_TRUE(moved > EGG_W / 2);
  TEST_ASSERT_EQUAL_HEX16(at(kPoster, 9, 43), at(out, 9, 43));  // below the static: untouched
}

void test_planned_frames_stay_on_screen_and_mix_the_effects() {
  EggRandom r(2026);
  int clean = 0, black = 0, oldOnly = 0, torn = 0, rolled = 0;
  for (int i = 0; i < 3000; i++) {
    const GlitchFrame f = planGlitchFrame(r);
    TEST_ASSERT_TRUE(f.holdMs >= 30 && f.holdMs <= 250);
    TEST_ASSERT_TRUE(f.bandCount >= 0 && f.bandCount <= GlitchFrame::MAX_BANDS);
    for (int b = 0; b < f.bandCount; b++) {
      TEST_ASSERT_TRUE(f.bands[b].y >= 0 && f.bands[b].h > 0 && f.bands[b].y + f.bands[b].h <= EGG_H);
      TEST_ASSERT_TRUE(f.bands[b].repeatRow < EGG_H);
    }
    if (f.noiseH > 0) TEST_ASSERT_TRUE(f.noiseY >= 0 && f.noiseY + f.noiseH <= EGG_H);
    if (f.tearY >= 0) TEST_ASSERT_TRUE(f.tearY < EGG_H);
    const bool plain = !f.black && !f.oldOnly && f.bandCount == 0;
    clean += plain;
    black += f.black;
    oldOnly += f.oldOnly;
    torn += f.tearY >= 0;
    rolled += f.roll != 0;
  }
  // About a quarter clean, and every effect turns up
  TEST_ASSERT_TRUE(clean > 600 && clean < 900);
  TEST_ASSERT_TRUE(black > 50 && oldOnly > 150 && torn > 300 && rolled > 300);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_random_range_includes_both_ends_and_repeats_from_a_seed);
  RUN_TEST(test_first_showing_is_4_to_8_hours_after_start);
  RUN_TEST(test_each_showing_lasts_1_to_4_seconds_and_schedules_the_next);
  RUN_TEST(test_postpone_picks_a_new_time_after_now);
  RUN_TEST(test_schedule_survives_millis_wraparound);
  RUN_TEST(test_custom_gaps_for_test_builds);
  RUN_TEST(test_decode_unpacks_runs);
  RUN_TEST(test_decode_rejects_data_of_the_wrong_size);
  RUN_TEST(test_a_clean_frame_is_the_poster);
  RUN_TEST(test_a_black_frame);
  RUN_TEST(test_a_band_slides_sideways_and_wraps);
  RUN_TEST(test_a_smeared_band_repeats_one_row);
  RUN_TEST(test_roll_moves_the_poster_down);
  RUN_TEST(test_tearing_shows_the_screen_behind_below_the_tear);
  RUN_TEST(test_the_old_screen_flickers_back_for_a_whole_frame);
  RUN_TEST(test_red_shift_takes_red_from_the_right);
  RUN_TEST(test_static_keeps_the_rows_own_colors);
  RUN_TEST(test_planned_frames_stay_on_screen_and_mix_the_effects);
  return UNITY_END();
}
