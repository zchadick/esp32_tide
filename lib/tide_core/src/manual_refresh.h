// Refreshing by hand: a double tap on the screen, and the cooldown between manual refreshes.
// The board feeds touch samples in; nothing here touches hardware. Times are milliseconds from any
// steady clock (the board uses millis()); differences are taken unsigned, so wraparound is safe.
#pragma once

#include <cstdint>

namespace tide {

// A tap: finger down and up within this time, without moving more than TAP_MAX_MOVE_PX
constexpr uint32_t TAP_MAX_MS = 400;
constexpr int TAP_MAX_MOVE_PX = 40;
// A double tap: the second tap starts within this time of the first one ending, near the first one
constexpr uint32_t DOUBLE_TAP_GAP_MS = 400;
constexpr int DOUBLE_TAP_MAX_DISTANCE_PX = 80;

class DoubleTapDetector {
 public:
  // Feed one touch sample (finger down or not, where, and when). Returns true when this sample ends
  // a double tap (on the second release). A third tap starts over rather than making another double.
  bool update(bool touched, int x, int y, uint32_t nowMs);

 private:
  bool down_ = false;
  uint32_t downAt_ = 0;
  int downX_ = 0, downY_ = 0;
  bool moved_ = false;
  bool haveFirstTap_ = false;  // a tap ended recently and may be the first of a double
  uint32_t firstTapEndedAt_ = 0;
  int firstTapX_ = 0, firstTapY_ = 0;
};

// Manual refreshes inside the cooldown of the last manual refresh are ignored. Scheduled fetches
// don't count toward it, so a double tap can always pull the latest data (the cooldown is from
// esp32_ferry, the sister project this board code comes from).
class ManualRefreshGate {
 public:
  explicit ManualRefreshGate(uint32_t cooldownMs) : cooldownMs_(cooldownMs) {}

  // True (and the cooldown starts) if a manual refresh may run now
  bool tryStart(uint32_t nowMs);

 private:
  uint32_t cooldownMs_;
  bool started_ = false;
  uint32_t lastAt_ = 0;
};

}  // namespace tide
