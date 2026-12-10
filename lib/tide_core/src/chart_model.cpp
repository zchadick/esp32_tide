#include "chart_model.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tide {

namespace {

float clampf(float v, float lo, float hi) { return std::min(std::max(v, lo), hi); }

// JavaScript's Math.round (halves round up), so labels match MMM-TideChartSVG's
double jsRound(double v) { return std::floor(v + 0.5); }

// The highest (or lowest, for a low) of `points` within 90 minutes of a predicted high/low, or null
// if there are fewer than three or it is at either end of them (the series hasn't turned there)
const Point* extremeNear(const Points& points, const Point& h) {
  const Point* first = nullptr;
  const Point* best = nullptr;
  const Point* last = nullptr;
  int count = 0;
  for (const Point& p : points) {
    if (std::llabs(p.t - h.t) > OBSERVED_SEARCH_MS) continue;
    if (!first) first = &p;
    last = &p;
    count++;
    if (!best || (h.type == 'H' ? p.v > best->v : p.v < best->v)) best = &p;
  }
  if (count < 3 || best == first || best == last) return nullptr;
  return best;
}

std::string scaleNumber(double value, double step) {
  int decimals = 0;
  if (step < 1) {
    while (decimals < 4 && std::fabs(step * std::pow(10, decimals) - std::round(step * std::pow(10, decimals))) > 1e-9) decimals++;
  }
  if (value == 0) value = 0;  // no "-0"
  char text[24];
  snprintf(text, sizeof text, "%.*f", decimals, value);
  return text;
}

}  // namespace

float Scale::xOf(int64_t t) const {
  return static_cast<float>(static_cast<double>(t - start) / static_cast<double>(end - start) * plotWidth);
}

float Scale::yOf(double v) const { return static_cast<float>(top + (max - v) / (max - min) * (bottom - top)); }

std::string unitLabel(Units units) { return units == Units::Metric ? "m" : "ft"; }

std::string formatHeight(double value, Units units, const char* mark) {
  double rounded = jsRound(value * 10) / 10;
  if (rounded == 0) rounded = 0;
  char text[32];
  snprintf(text, sizeof text, "%.1f%s %s", rounded, mark, unitLabel(units).c_str());
  return text;
}

double defaultGridStep(Units units) { return units == Units::Metric ? 0.5 : 2; }

ExtremeKind extremeKind(double value, const ChartOptions& options) {
  if (!options.hasExtremeRange) return ExtremeKind::None;
  if (value < options.extremeLow) return ExtremeKind::Low;
  if (value > options.extremeHigh) return ExtremeKind::High;
  return ExtremeKind::None;
}

Extremes shownExtremes(const Points& hilo, const Points& observations, const Points& etss) {
  Extremes out;
  const int64_t latest = observations.empty() ? 0 : observations.back().t;
  for (const Point& h : hilo) {
    Extreme e;
    e.shown = h;
    const Point* observed = observations.empty() ? nullptr : extremeNear(observations, h);
    const Point* forecast = etss.empty() ? nullptr : extremeNear(etss, h);
    if (observed && latest - observed->t >= OBSERVED_SETTLE_MS) {
      e.shown = Point{observed->t, observed->v, h.type};
      e.hasPredicted = true;
      e.predicted = Point{h.t, h.v, 0};
    } else if (forecast) {
      e.shown = Point{forecast->t, forecast->v, h.type};
      e.hasPredicted = true;
      e.predicted = Point{h.t, h.v, 0};
      e.etss = true;
    }
    out.push_back(e);
  }
  return out;
}

bool etssShown(const Points& hilo, const Points& etss, int64_t now, double threshold) {
  if (etss.empty() || !(threshold > 0)) return false;
  for (const Point& h : hilo) {
    if (h.t < now) continue;
    const Point* forecast = extremeNear(etss, h);
    if (forecast && std::fabs(forecast->v - h.v) >= threshold) return true;
  }
  return false;
}

Scale makeScale(const ChartData& data, const ChartOptions& options, const Geometry& g) {
  double lo = 0, hi = 0;
  auto cover = [&](double v) {
    lo = std::min(lo, v);
    hi = std::max(hi, v);
  };
  for (const Point& p : data.curve) cover(p.v);
  for (const Extreme& e : data.hilo) {
    cover(e.shown.v);
    if (e.hasPredicted) cover(e.predicted.v);
  }
  for (const Point& p : data.observations) cover(p.v);
  for (const Point& p : data.etss) cover(p.v);
  if (options.hasMeanSeaLevel) cover(options.meanSeaLevel);
  if (lo == hi) hi += 1;
  Scale s;
  s.start = data.window.start;
  s.end = data.window.end;
  s.gutter = g.gutter;
  s.plotWidth = g.width - g.gutter;
  s.width = g.width;
  s.height = g.height;
  s.top = g.labelSpace;
  s.bottom = g.height - g.axisRow - g.labelSpace;
  s.axis = g.height - g.axisRow;
  s.min = lo;
  s.max = hi;
  return s;
}

std::vector<double> gridLevels(const Scale& scale, double step) {
  std::vector<double> levels;
  for (long k = static_cast<long>(std::ceil(scale.min / step - 1e-9)); k * step <= scale.max + 1e-9; k++) {
    levels.push_back(std::round(k * step * 1e6) / 1e6);
  }
  return levels;
}

Chart buildChart(const ChartData& data, const ChartOptions& options, const Geometry& g) {
  Chart c;
  c.scale = makeScale(data, options, g);
  const Scale& s = c.scale;
  const double step = options.gridStep > 0 ? options.gridStep : defaultGridStep(options.units);

  for (double v : gridLevels(s, step)) c.levels.push_back(GridLevel{v, s.yOf(v), scaleNumber(v, step)});

  for (int64_t dayStart : {data.window.start, data.window.mid}) {
    const LocalParts d = options.zone.localParts(dayStart);
    for (int hour : {6, 12, 18}) {
      const int64_t t = options.zone.localToUtc(d.year, d.month, d.day, hour, 0);
      char label[4];
      snprintf(label, sizeof label, "%02d", hour);
      c.ticks.push_back(Tick{t, s.xOf(t), label});
    }
  }
  c.dividerX = s.xOf(data.window.mid);
  c.labelRow = s.axis + g.hourLabelDy;
  c.day1 = formatDay(data.window.start, options.zone);
  c.day2 = formatDay(data.window.mid, options.zone);
  c.day1X = g.dayLabelDx;
  c.day2X = c.dividerX + g.dayLabelDx;
  c.axisTitle = "Height above " + options.datum + " (" + unitLabel(options.units) + ")";
  c.hasMsl = options.hasMeanSeaLevel;
  c.mslY = options.hasMeanSeaLevel ? s.yOf(options.meanSeaLevel) : 0;
  c.zeroY = s.yOf(0);

  auto polyline = [&](const Points& points) {
    Polyline out;
    out.reserve(points.size());
    for (const Point& p : points) out.push_back(PixelPoint{s.xOf(p.t), s.yOf(p.v)});
    return out;
  };
  c.curve = polyline(data.curve);
  c.observed = polyline(data.observations);
  c.etss = polyline(data.etss);

  for (const Extreme& e : data.hilo) {
    HiloView h;
    h.t = e.shown.t;
    h.high = e.shown.type == 'H';
    h.extreme = extremeKind(e.shown.v, options);
    h.x = s.xOf(e.shown.t);
    h.y = s.yOf(e.shown.v);
    h.connector = e.hasPredicted;
    h.px = e.hasPredicted ? s.xOf(e.predicted.t) : h.x;
    h.py = e.hasPredicted ? s.yOf(e.predicted.v) : h.y;
    const double outer = !e.hasPredicted ? e.shown.v : h.high ? std::max(e.shown.v, e.predicted.v) : std::min(e.shown.v, e.predicted.v);
    const float labelY = s.yOf(outer);
    h.labelX = clampf(h.x, g.labelEdge, s.plotWidth - g.labelEdge);
    h.line1 = labelY + (h.high ? g.highLine1 : g.lowLine1);
    h.line2 = labelY + (h.high ? g.highLine2 : g.lowLine2);
    h.time = formatTime(e.shown.t, options.zone);
    h.height = formatHeight(e.shown.v, options.units, e.etss ? "*" : "");
    c.hilo.push_back(h);
  }
  return c;
}

float pastWidth(const Scale& scale, int64_t now) { return clampf(scale.xOf(now), 0, scale.plotWidth); }

Overlay overlayState(const Scale& scale, const Points& curve, int64_t now, Units units, const Point& latest,
                     const Geometry& g) {
  Overlay o;
  if (curve.size() < 2 || now < curve.front().t || now > curve.back().t) return o;
  if (now < scale.start || now > scale.end) return o;
  size_t low = 0, high = curve.size() - 1;
  while (high - low > 1) {
    const size_t middle = (low + high) / 2;
    if (curve[middle].t <= now) low = middle;
    else high = middle;
  }
  const Point& a = curve[low];
  const Point& b = curve[high];
  const bool observed = latest.t != 0 && latest.t <= now && now - latest.t <= OBSERVED_FRESH_MS;
  o.visible = true;
  o.value = observed ? latest.v : a.v + (b.v - a.v) * static_cast<double>(now - a.t) / static_cast<double>(b.t - a.t);
  o.rising = b.v >= a.v;
  o.x = scale.xOf(now);
  o.y = scale.yOf(o.value);
  const bool nearRight = o.x > scale.plotWidth - g.overlayNearRight;
  o.label = std::string(o.rising ? "\xE2\x86\x91 " : "\xE2\x86\x93 ") + formatHeight(o.value, units);
  o.labelX = nearRight ? o.x - g.overlayDx : o.x + g.overlayDx;
  o.labelY = clampf(o.y + g.overlayDy, g.overlayTopMin, scale.axis - g.overlayBottomGap);
  o.anchorEnd = nearRight;
  return o;
}

float clearTop(float left, float right, float top, float height, const std::vector<Box>& obstacles, float gap,
               float minTop, float maxTop) {
  auto clear = [&](float t) {
    for (const Box& b : obstacles) {
      if (left < b.right && right > b.left && t < b.bottom + gap && t + height > b.top - gap) return false;
    }
    return true;
  };
  if (clear(top)) return top;
  bool found = false;
  float best = top;
  for (const Box& b : obstacles) {
    for (float t : {b.bottom + gap, b.top - gap - height}) {
      if (t < minTop || t > maxTop || !clear(t)) continue;
      if (!found || std::fabs(t - top) < std::fabs(best - top)) best = t;
      found = true;
    }
  }
  return best;
}

std::string observationNote(int64_t latest, int64_t now, const TimeZone& zone) {
  if (latest == 0 || now - latest <= OBSERVED_STALE_MS) return "";
  return "Observations not updated since " + formatDay(latest, zone) + " " + formatTime(latest, zone);
}

}  // namespace tide
