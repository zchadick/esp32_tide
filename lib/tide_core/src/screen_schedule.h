// When the screen is dark: the nightly off hours (local time), waking it with a double tap, and
// the colored flash shown shortly before the daily reboot (to keep the LCD from holding the same
// picture for months). Nothing here touches hardware; times are UTC milliseconds.
#pragma once

#include <cstdint>

#include "tide_time.h"

namespace tide {

// The screen is off from off to on, local time (24-hour clock). The hours may wrap past
// midnight (e.g. 22:00 to 6:00). Equal times mean the screen is never turned off.
struct ScreenHours {
  int offHour = 0, offMinute = 0;
  int onHour = 6, onMinute = 0;
};

// True if `utc` falls inside the off hours
bool inScreenOffHours(int64_t utc, const ScreenHours& hours, const TimeZone& zone);

class ScreenSchedule {
 public:
  ScreenSchedule(const ScreenHours& hours, const TimeZone& zone) : hours_(hours), zone_(zone) {}

  // Whether the screen should be lit at `now`: outside the off hours, or after a wake
  bool screenOn(int64_t now) const;

  // A double tap while dark: the screen stays on until the off hours next begin (after `now`)
  void wake(int64_t now);

  // The end of the current wake (0 if none). Kept across the daily reboot with restoreWake().
  int64_t wokenUntil() const { return wokenUntil_; }
  void restoreWake(int64_t until) { wokenUntil_ = until; }

 private:
  ScreenHours hours_;
  TimeZone zone_;
  int64_t wokenUntil_ = 0;
};

// The flash before the daily reboot: it starts this long before the reboot and shows each color
// for FLASH_STEP_MS
constexpr int64_t FLASH_LEAD_MS = 60 * 1000;
constexpr int64_t FLASH_STEP_MS = 3 * 1000;
constexpr int FLASH_COLOR_COUNT = 5;
extern const uint32_t FLASH_COLORS[FLASH_COLOR_COUNT];  // 0xRRGGBB: red, green, blue, white, black

// The flash color (0xRRGGBB) to show at `now` for a reboot at `rebootAt`, or -1 outside the flash
int64_t flashColorAt(int64_t now, int64_t rebootAt);

}  // namespace tide
