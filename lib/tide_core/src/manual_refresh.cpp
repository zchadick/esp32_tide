#include "manual_refresh.h"

#include <cstdlib>

namespace tide {

namespace {
bool near(int x1, int y1, int x2, int y2, int limit) { return std::abs(x1 - x2) <= limit && std::abs(y1 - y2) <= limit; }
}  // namespace

bool DoubleTapDetector::update(bool touched, int x, int y, uint32_t nowMs) {
  if (touched) {
    if (!down_) {
      down_ = true;
      downAt_ = nowMs;
      downX_ = x;
      downY_ = y;
      moved_ = false;
      // Too late or too far from the first tap: this one may become the new first tap
      if (haveFirstTap_ &&
          (nowMs - firstTapEndedAt_ > DOUBLE_TAP_GAP_MS || !near(x, y, firstTapX_, firstTapY_, DOUBLE_TAP_MAX_DISTANCE_PX))) {
        haveFirstTap_ = false;
      }
    } else if (!near(x, y, downX_, downY_, TAP_MAX_MOVE_PX)) {
      moved_ = true;
    }
    return false;
  }

  if (!down_) return false;
  down_ = false;
  const bool isTap = !moved_ && nowMs - downAt_ <= TAP_MAX_MS;
  if (!isTap) {
    haveFirstTap_ = false;
    return false;
  }
  if (haveFirstTap_) {
    haveFirstTap_ = false;
    return true;
  }
  haveFirstTap_ = true;
  firstTapEndedAt_ = nowMs;
  firstTapX_ = downX_;
  firstTapY_ = downY_;
  return false;
}

bool ManualRefreshGate::tryStart(uint32_t nowMs) {
  if (started_ && nowMs - lastAt_ < cooldownMs_) return false;
  started_ = true;
  lastAt_ = nowMs;
  return true;
}

}  // namespace tide
