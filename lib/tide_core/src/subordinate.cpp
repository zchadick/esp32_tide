#include "subordinate.h"

#include <cmath>

#include "tide_time.h"

namespace tide {

namespace {

// Linear interpolation of points (sorted by t) at time t, which must be inside them
double valueAt(const Points& points, double t) {
  size_t i = 0;
  while (i < points.size() && points[i].t < t) i++;
  if (i == 0) return points[0].v;
  const Point& a = points[i - 1];
  const Point& b = points[i];
  return a.v + (b.v - a.v) * (t - a.t) / static_cast<double>(b.t - a.t);
}

}  // namespace

Points correctPoints(const Points& refPoints, const Points& refHilo, const Offsets& offsets) {
  struct Correction {
    double dt, ratio;
  };
  const Correction high{offsets.timeHigh * MINUTE_MS, offsets.ratioHigh};
  const Correction low{offsets.timeLow * MINUTE_MS, offsets.ratioLow};
  Points shifted;
  shifted.reserve(refPoints.size());
  size_t k = 0;
  for (const Point& p : refPoints) {
    while (k + 2 < refHilo.size() && refHilo[k + 1].t <= p.t) k++;
    if (k + 1 >= refHilo.size()) break;
    const Point& a = refHilo[k];
    const Point& b = refHilo[k + 1];
    if (p.t < a.t || p.t > b.t) continue;  // outside the reference's highs and lows: no correction known
    const double w = static_cast<double>(p.t - a.t) / static_cast<double>(b.t - a.t);
    const Correction& ca = a.type == 'H' ? high : low;
    const Correction& cb = b.type == 'H' ? high : low;
    Point out;
    out.t = p.t + static_cast<int64_t>(std::llround(ca.dt + (cb.dt - ca.dt) * w));
    out.v = p.v * (ca.ratio + (cb.ratio - ca.ratio) * w);
    shifted.push_back(out);
  }
  return shifted;
}

bool modelCurve(const Points& refCurve, const Points& refHilo, const Offsets& offsets, int64_t start, int64_t end,
                Points& out, std::string& error) {
  const Points shifted = correctPoints(refCurve, refHilo, offsets);
  if (shifted.empty() || shifted.front().t > start || shifted.back().t < end) {
    error = "NOAA: the reference station's predictions don't cover the whole chart";
    return false;
  }
  out.clear();
  out.push_back(Point{start, valueAt(shifted, start), 0});
  for (const Point& p : shifted) {
    if (p.t > start && p.t < end) out.push_back(Point{p.t, p.v, 0});
  }
  out.push_back(Point{end, valueAt(shifted, end), 0});
  return true;
}

}  // namespace tide
