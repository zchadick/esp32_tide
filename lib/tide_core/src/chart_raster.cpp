#include "chart_raster.h"

#include <algorithm>
#include <cmath>

namespace tide {

namespace {

// MMM-TideChartSVG.css, at the module's scale (multiplied by RasterStyle::lineScale)
constexpr float FILL_OPACITY = 0.55f;         // strongest shading, fading to 0
constexpr float SHADE_PAST_OPACITY = 0.35f;
constexpr uint32_t GRID = 0xffffff;           // at 6%
constexpr float GRID_ALPHA = 0.06f;
constexpr uint32_t ZERO = 0x8d959e;
constexpr uint32_t DIVIDER = 0x666666;        // dashed 3 3
constexpr uint32_t MSL = 0xffffff;            // at 35%, dashed 4 4
constexpr float MSL_ALPHA = 0.35f;
constexpr uint32_t PAST = 0x555555;
constexpr float CURVE_FUTURE_W = 2, CURVE_PAST_W = 1.5f;
constexpr uint32_t OBSERVED = 0x777777;
constexpr float OBSERVED_W = 3;
constexpr uint32_t ETSS = 0xb86b6b;
constexpr float ETSS_W = 1.75f, ETSS_DASH = 5, ETSS_GAP = 4;
constexpr uint32_t CONNECTOR = 0x999999;      // 1 px dots every 4 px, at 70%
constexpr float CONNECTOR_ALPHA = 0.7f;
constexpr float POINT_R = 2.5f;
constexpr uint32_t AXIS_TICKS = 0x777777;
constexpr uint32_t NOW_LINE = 0xffffff;       // at 60%
constexpr float NOW_ALPHA = 0.6f;
constexpr float NOW_DOT_R = 5.5f, NOW_DOT_STROKE = 2;

struct Painter {
  PixelBuffer& buf;
  int x0, x1;  // columns being drawn
  float offsetX;  // plot x → canvas x (the gutter)

  void blend(int x, int y, uint32_t color, float alpha) {
    if (x < x0 || x >= x1 || y < 0 || y >= buf.height || alpha <= 0) return;
    if (alpha > 1) alpha = 1;
    uint16_t& p = buf.pixels[y * buf.width + x];
    const uint32_t under = rgb888(p);
    auto mix = [alpha](uint32_t a, uint32_t b) {
      return static_cast<uint32_t>(std::lround(a + (static_cast<float>(b) - a) * alpha));
    };
    const uint32_t r = mix((under >> 16) & 0xff, (color >> 16) & 0xff);
    const uint32_t g = mix((under >> 8) & 0xff, (color >> 8) & 0xff);
    const uint32_t b = mix(under & 0xff, color & 0xff);
    p = rgb565((r << 16) | (g << 8) | b);
  }

  // A horizontal line, 1 px, over plot x from a to b at plot y (optionally dashed)
  void hline(float y, float a, float b, uint32_t color, float alpha, float dash = 0, float gap = 0) {
    const int row = static_cast<int>(std::floor(y));
    for (int x = std::max(x0, static_cast<int>(std::floor(a + offsetX))); x < std::min(x1, static_cast<int>(std::ceil(b + offsetX))); x++) {
      const float s = x - offsetX - a;
      if (dash > 0 && std::fmod(s, dash + gap) >= dash) continue;
      blend(x, row, color, alpha);
    }
  }

  // A vertical line, 1 px, at plot x from y a to b (optionally dashed)
  void vline(float x, float a, float b, uint32_t color, float alpha, float dash = 0, float gap = 0) {
    const int col = static_cast<int>(std::floor(x + offsetX));
    if (col < x0 || col >= x1) return;
    for (int y = static_cast<int>(std::floor(a)); y < static_cast<int>(std::ceil(b)); y++) {
      if (dash > 0 && std::fmod(y - a, dash + gap) >= dash) continue;
      blend(col, y, color, alpha);
    }
  }

  // An anti-aliased disk (filled) or ring (stroke > 0: only the outline)
  void disk(float cx, float cy, float r, uint32_t color, float alpha) {
    cx += offsetX;
    for (int y = static_cast<int>(std::floor(cy - r - 1)); y <= static_cast<int>(std::ceil(cy + r + 1)); y++) {
      for (int x = static_cast<int>(std::floor(cx - r - 1)); x <= static_cast<int>(std::ceil(cx + r + 1)); x++) {
        const float d = std::hypot(x + 0.5f - cx, y + 0.5f - cy);
        blend(x, y, color, alpha * std::min(1.0f, std::max(0.0f, r + 0.5f - d)));
      }
    }
  }

  // An anti-aliased stroke along an x-ordered polyline (plot coordinates), drawn only for canvas
  // columns [clipA, clipB). Joins are round; overlapping segments don't darken each other.
  void stroke(const Polyline& line, float width, uint32_t color, float alpha, float clipA, float clipB, float dash = 0,
              float gap = 0) {
    if (line.size() < 2) return;
    const float half = width / 2;
    const float reach = half + 1;
    // Arc length at each point, for dashes
    std::vector<float> length(line.size(), 0);
    for (size_t i = 1; i < line.size(); i++) {
      length[i] = length[i - 1] + std::hypot(line[i].x - line[i - 1].x, line[i].y - line[i - 1].y);
    }
    const int colA = std::max({x0, static_cast<int>(std::floor(clipA)), static_cast<int>(std::floor(line.front().x + offsetX - reach))});
    const int colB = std::min({x1, static_cast<int>(std::ceil(clipB)), static_cast<int>(std::ceil(line.back().x + offsetX + reach))});
    size_t first = 0;
    for (int col = colA; col < colB; col++) {
      if (col + 0.5f < clipA || col + 0.5f >= clipB) continue;
      const float px = col + 0.5f - offsetX;
      while (first + 1 < line.size() && line[first + 1].x < px - reach) first++;
      // The segments near this column and their vertical extent
      float top = 1e9f, bottom = -1e9f;
      size_t last = first;
      for (size_t i = first; i + 1 < line.size() && line[i].x <= px + reach; i++) {
        top = std::min({top, line[i].y, line[i + 1].y});
        bottom = std::max({bottom, line[i].y, line[i + 1].y});
        last = i + 1;
      }
      if (last == first) continue;
      for (int row = static_cast<int>(std::floor(top - reach)); row <= static_cast<int>(std::ceil(bottom + reach)); row++) {
        const float py = row + 0.5f;
        float best = 1e9f, at = 0;
        for (size_t i = first; i < last; i++) {
          const PixelPoint& a = line[i];
          const PixelPoint& b = line[i + 1];
          const float dx = b.x - a.x, dy = b.y - a.y;
          const float len2 = dx * dx + dy * dy;
          float u = len2 > 0 ? ((px - a.x) * dx + (py - a.y) * dy) / len2 : 0;
          u = std::min(1.0f, std::max(0.0f, u));
          const float d = std::hypot(px - (a.x + u * dx), py - (a.y + u * dy));
          if (d < best) {
            best = d;
            at = length[i] + u * std::sqrt(len2);
          }
        }
        if (dash > 0 && std::fmod(at, dash + gap) >= dash) continue;
        blend(col, row, color, alpha * std::min(1.0f, std::max(0.0f, half + 0.5f - best)));
      }
    }
  }

  // A dotted straight line: round dots of diameter `width`, one every `period`
  void dotted(float ax, float ay, float bx, float by, float width, float period, uint32_t color, float alpha) {
    const float len = std::hypot(bx - ax, by - ay);
    for (float s = 0; s <= len; s += period) {
      const float u = len > 0 ? s / len : 0;
      disk(ax + (bx - ax) * u, ay + (by - ay) * u, width / 2, color, alpha);
    }
  }
};

// The curve's y at plot x (linear between points), clamped to its ends
float curveY(const Polyline& line, size_t& hint, float x) {
  if (x <= line.front().x) return line.front().y;
  if (x >= line.back().x) return line.back().y;
  while (hint + 1 < line.size() && line[hint + 1].x < x) hint++;
  while (hint > 0 && line[hint].x > x) hint--;
  const PixelPoint& a = line[hint];
  const PixelPoint& b = line[hint + 1];
  return b.x > a.x ? a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x) : a.y;
}

}  // namespace

uint16_t rgb565(uint32_t rgb) {
  return static_cast<uint16_t>(((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x07e0) | ((rgb >> 3) & 0x001f));
}

uint32_t rgb888(uint16_t p) {
  const uint32_t r = (p >> 11) & 0x1f, g = (p >> 5) & 0x3f, b = p & 0x1f;
  return ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
}

void renderChart(const Chart& chart, const Overlay& overlay, int64_t now, const RasterStyle& style, PixelBuffer& buffer,
                 int x0, int x1) {
  const Scale& s = chart.scale;
  const float k = style.lineScale;
  x0 = std::max(0, x0);
  x1 = std::min(buffer.width, x1);
  if (x0 >= x1) return;
  Painter p{buffer, x0, x1, s.gutter};
  const uint16_t background = rgb565(style.background);
  for (int y = 0; y < buffer.height; y++) {
    std::fill(buffer.pixels + y * buffer.width + x0, buffer.pixels + y * buffer.width + x1, background);
  }
  const float pastX = pastWidth(s, now) + s.gutter;  // canvas x of now
  const float plotA = s.gutter, plotB = s.gutter + s.plotWidth;

  // Grid: faint lines at every grid level but 0, and every six hours
  for (const GridLevel& l : chart.levels) {
    if (l.v != 0) p.hline(l.y, 0, s.plotWidth, GRID, GRID_ALPHA);
  }
  for (const Tick& t : chart.ticks) p.vline(t.x, 0, s.axis, GRID, GRID_ALPHA);

  // Shading under the curve (or between the curve and MSL), faded in the past
  if (chart.curve.size() >= 2) {
    size_t hint = 0;
    for (int col = std::max(x0, static_cast<int>(plotA)); col < std::min(x1, static_cast<int>(std::ceil(plotB))); col++) {
      const float px = col + 0.5f - s.gutter;
      const float cy = curveY(chart.curve, hint, px);
      const float strength = (col + 0.5f < pastX ? SHADE_PAST_OPACITY : 1.0f) * FILL_OPACITY;
      float from, to, fadeTop, fadeBottom;
      uint32_t color = style.blue;
      bool fadesDown;  // strongest at the top
      if (!chart.hasMsl) {
        from = cy, to = s.bottom, fadeTop = s.top, fadeBottom = s.bottom, fadesDown = true;
      } else if (cy <= chart.mslY) {
        from = cy, to = chart.mslY, fadeTop = s.top, fadeBottom = chart.mslY, fadesDown = true;
      } else {
        from = chart.mslY, to = cy, fadeTop = chart.mslY, fadeBottom = s.yOf(s.min), fadesDown = false;
        color = style.sand;
      }
      for (int row = static_cast<int>(std::floor(from)); row < static_cast<int>(std::ceil(to)); row++) {
        // Partial coverage where the curve crosses the pixel
        const float covered = std::min(row + 1.0f, to) - std::max(static_cast<float>(row), from);
        if (covered <= 0) continue;
        float u = (row + 0.5f - fadeTop) / (fadeBottom - fadeTop);
        u = std::min(1.0f, std::max(0.0f, u));
        const float opacity = strength * (fadesDown ? 1 - u : u);
        p.blend(col, row, color, opacity * covered);
      }
    }
  }

  if (chart.hasMsl) p.hline(chart.mslY, 0, s.plotWidth, MSL, MSL_ALPHA, 4 * k, 4 * k);
  p.hline(chart.zeroY, 0, s.plotWidth, ZERO, 1);
  p.vline(chart.dividerX, 0, s.axis, DIVIDER, 1, 3 * k, 3 * k);

  // Curve: grey up to now, blue from now on; the ETSS forecast dashed from now on; observed on top
  p.stroke(chart.curve, CURVE_PAST_W * k, PAST, 1, plotA, pastX);
  p.stroke(chart.curve, CURVE_FUTURE_W * k, style.blue, 1, pastX, plotB + 1);
  p.stroke(chart.etss, ETSS_W * k, ETSS, 1, pastX, plotB + 1, ETSS_DASH * k, ETSS_GAP * k);
  p.stroke(chart.observed, OBSERVED_W * k, OBSERVED, 1, 0, static_cast<float>(buffer.width));

  // Highs and lows: connectors from the predicted points, then the points
  for (const HiloView& h : chart.hilo) {
    if (h.connector) p.dotted(h.px, h.py, h.x, h.y, 1.2f * k, 4 * k, CONNECTOR, CONNECTOR_ALPHA);
  }
  for (const HiloView& h : chart.hilo) {
    const bool past = h.x + s.gutter < pastX;
    uint32_t color = style.blue;
    if (h.extreme == ExtremeKind::High) color = style.red;
    if (h.extreme == ExtremeKind::Low) color = style.purple;
    p.disk(h.x, h.y, POINT_R * k, past ? PAST : color, 1);
  }

  // Ticks under the six-hour marks, and a longer one at midnight
  for (const Tick& t : chart.ticks) p.vline(t.x, s.axis, s.axis + 4 * k, AXIS_TICKS, 1);
  p.vline(chart.dividerX, s.axis, s.axis + 8 * k, AXIS_TICKS, 1);

  // Now: a vertical line and a blue dot with a white outline
  if (overlay.visible) {
    p.vline(overlay.x, 0, s.axis, NOW_LINE, NOW_ALPHA);
    p.disk(overlay.x, overlay.y, (NOW_DOT_R + NOW_DOT_STROKE / 2) * k, 0xffffff, 1);
    p.disk(overlay.x, overlay.y, (NOW_DOT_R - NOW_DOT_STROKE / 2) * k, style.blue, 1);
  }
}

void changedColumns(const Chart& chart, const Overlay& before, const Overlay& after, const RasterStyle& style, int& x0,
                    int& x1) {
  const float margin = (NOW_DOT_R + NOW_DOT_STROKE) * style.lineScale + 3;
  float lo = 1e9f, hi = -1e9f;
  for (const Overlay* o : {&before, &after}) {
    if (!o->visible) continue;
    lo = std::min(lo, o->x);
    hi = std::max(hi, o->x);
  }
  if (lo > hi) {
    x0 = x1 = 0;
    return;
  }
  x0 = static_cast<int>(std::floor(lo + chart.scale.gutter - margin));
  x1 = static_cast<int>(std::ceil(hi + chart.scale.gutter + margin));
}

}  // namespace tide
