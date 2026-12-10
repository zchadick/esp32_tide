// Tide curves for subordinate stations (ported from MMM-TideChartSVG lib/subordinate.js).
//
// NOAA publishes no curve for a subordinate station, only highs and lows: its reference station's
// highs and lows shifted in time and scaled in height by two fixed corrections, one for highs and one
// for lows. This builds the curve the same way from the reference station's 6-minute curve. Between a
// high and the next low (or a low and the next high), each point's correction is blended by time.
// The same corrections turn the reference station's observed water levels into the subordinate
// station's (modeled).
#pragma once

#include <string>

#include "noaa.h"

namespace tide {

// The reference station's points (curve or observations) with the corrections applied, blended by
// time between its highs and lows. Points outside its highs and lows are dropped.
Points correctPoints(const Points& refPoints, const Points& refHilo, const Offsets& offsets);

// The subordinate station's curve over start…end, starting and ending exactly there (interpolated).
// False if the reference data doesn't cover the whole window.
bool modelCurve(const Points& refCurve, const Points& refHilo, const Offsets& offsets, int64_t start, int64_t end,
                Points& out, std::string& error);

}  // namespace tide
