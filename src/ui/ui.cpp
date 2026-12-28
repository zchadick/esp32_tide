#include "ui.h"

#include <lvgl.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "chart_raster.h"
#include "easter_egg.h"
#include "shellfish.h"
#include "egg/egg_image.h"
#include "fonts/fonts.h"

namespace ui {

namespace {

// ---- Layout (800x480) ----
constexpr int SCREEN_W = 800;
constexpr int SCREEN_H = 480;
constexpr int MARGIN = 12;
constexpr int HEADER_LINE_Y = 44;  // MagicMirror's header rule under the station name
constexpr int CHART_Y = 50;
constexpr int CHART_H = 404;
constexpr int STATUS_Y = SCREEN_H - 24;

// The chart's geometry: MMM-TideChartSVG's layout scaled for an 800-pixel-wide, 7-inch screen
tide::Geometry chartGeometry() {
  tide::Geometry g;
  g.width = SCREEN_W;
  g.height = CHART_H;
  g.gutter = 60;
  g.axisRow = 28;
  g.labelSpace = 52;
  g.labelEdge = 32;
  g.highLine1 = -29;
  g.highLine2 = -8;
  g.lowLine1 = 23;
  g.lowLine2 = 44;
  g.hourLabelDy = 22;
  g.dayLabelDx = 6;
  g.overlayDx = 16;
  g.overlayDy = -12;
  g.overlayNearRight = 110;
  g.overlayTopMin = 20;
  g.overlayBottomGap = 6;
  return g;
}

tide::RasterStyle rasterStyle() {
  tide::RasterStyle s;
  s.lineScale = 1.5f;
  return s;
}

// ---- Colors (MMM-TideChartSVG.css and MagicMirror's greys) ----
const lv_color_t BACKGROUND = lv_color_hex(0x000000);
const lv_color_t HEADER = lv_color_hex(0x999999);      // MagicMirror's module header
const lv_color_t HEADER_RULE = lv_color_hex(0x666666);
const lv_color_t CLOCK = lv_color_hex(0xcccccc);
const lv_color_t DIMMED = lv_color_hex(0x999999);
const lv_color_t LABEL_TIME = lv_color_hex(0xdddddd);
const lv_color_t BLUE = lv_color_hex(0x7fa7c9);
const lv_color_t PAST = lv_color_hex(0x555555);
const lv_color_t RED = lv_color_hex(0xff6b6b);
const lv_color_t PURPLE = lv_color_hex(0xc77dff);
const lv_color_t SCALE = lv_color_hex(0x666666);
const lv_color_t SCALE_ZERO = lv_color_hex(0xaaaaaa);
const lv_color_t AXIS_TITLE = lv_color_hex(0x888888);
const lv_color_t HOUR = lv_color_hex(0x999999);
const lv_color_t DAY = lv_color_hex(0xcccccc);
const lv_color_t MSL_LABEL = lv_color_hex(0x777777);
const lv_color_t NOW_LABEL = lv_color_hex(0xffffff);
// The oyster warning's colors: the chart's red, and a green to go with it (the mockups, Dec 2026)
const uint32_t OYSTER_RED = 0xff6b6b, OYSTER_GREEN = 0x7bd88f, OYSTER_YELLOW = 0xffcc00, OYSTER_GRAY = 0x999999;
constexpr int OYSTER_GAP = 16;  // at least this much space each side of the oyster warning

// A label that changes look once its time has passed
struct TimedLabel {
  int64_t t;
  lv_obj_t* label;
  enum Kind { Hour, Time, Height, Badge } kind;
  tide::ExtremeKind extreme;
  bool past = false;
};

tide::ChartOptions g_options;
tide::Geometry g_geometry;
tide::RasterStyle g_style;
std::string g_nameSetting, g_stationID;

lv_obj_t* g_name = nullptr;
lv_obj_t* g_date = nullptr;
lv_obj_t* g_time = nullptr;
lv_obj_t* g_colonCover = nullptr;  // hides the clock's colon in odd seconds, so it blinks
lv_obj_t* g_canvas = nullptr;
lv_obj_t* g_labels = nullptr;   // the chart's text, rebuilt with each new chart
lv_obj_t* g_nowLabel = nullptr;
lv_obj_t* g_message = nullptr;  // in place of the chart, before the first data
lv_obj_t* g_status = nullptr;   // bottom line: "(latest update failed)", the old-observations note
lv_obj_t* g_wifiNotice = nullptr;
lv_obj_t* g_oyster = nullptr;  // the oyster warning, between the name and the date (colored with recolor)

lv_color_t* g_pixels = nullptr;
bool g_haveChart = false;
tide::Chart g_chart;
tide::Points g_curve;
tide::Point g_latest;
int64_t g_latestObservedAt = 0;
tide::Overlay g_overlay;
std::vector<TimedLabel> g_timed;
std::string g_statusText;
int64_t g_shownMinute = -1;
int64_t g_overlayMinute = -1;
bool g_loading = false;
bool g_oysterOn = false;
tide::OysterStatus g_oysterStatus;
std::string g_oysterText;   // with LVGL's recolor marks
std::string g_oysterPlain;  // without them, for measuring
int g_dateX = -1;           // the date's left edge, once the clock has been drawn
std::string g_nameText;     // the name as set: LONG_DOT writes its "..." into the label's own text,
                            // so the label's text can't be measured once it has been cut
bool g_headerDirty = true;  // the name, the oyster warning or the date changed: lay out the header again

lv_obj_t* makeLabel(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, const std::string& text = "") {
  lv_obj_t* label = lv_label_create(parent);
  lv_obj_set_style_text_font(label, font, 0);
  lv_obj_set_style_text_color(label, color, 0);
  lv_label_set_text(label, text.c_str());
  return label;
}

int textWidth(const std::string& text, const lv_font_t* font) {
  lv_point_t size;
  lv_txt_get_size(&size, text.c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return size.x;
}

// Distance from the top of a label to its text's baseline
int ascent(const lv_font_t* font) { return font->line_height - font->base_line; }

enum class Anchor { Start, Middle, End };

// A chart label placed as SVG places text: x by its anchor, y at the baseline (chart coordinates,
// with x in plot coordinates)
// `padX`, `padY`: padding the caller will give the label (it grows around its text, which stays put)
lv_obj_t* placeText(const std::string& text, const lv_font_t* font, lv_color_t color, float x, float baseline,
                    Anchor anchor, int padX = 0, int padY = 0) {
  lv_obj_t* label = makeLabel(g_labels, font, color, text);
  const int w = textWidth(text, font);
  float left = g_chart.scale.gutter + x - padX;
  if (anchor == Anchor::Middle) left -= w / 2.0f;
  if (anchor == Anchor::End) left -= w;
  lv_obj_set_pos(label, static_cast<lv_coord_t>(std::lround(left)), static_cast<lv_coord_t>(std::lround(baseline - ascent(font) - padY)));
  return label;
}

std::string upper(std::string text) {
  for (char& c : text) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
  return text;
}

void setStatusLine(const std::string& text) {
  if (text == g_statusText) return;
  g_statusText = text;
  lv_label_set_text(g_status, text.c_str());
}

void applyPastStyle(TimedLabel& l) {
  switch (l.kind) {
    case TimedLabel::Hour:
      lv_obj_set_style_text_color(l.label, l.past ? PAST : HOUR, 0);
      break;
    case TimedLabel::Time:
      lv_obj_set_style_text_color(l.label, l.past ? PAST : LABEL_TIME, 0);
      break;
    case TimedLabel::Height:
      lv_obj_set_style_text_color(l.label, l.past ? PAST : BLUE, 0);
      break;
    case TimedLabel::Badge: {
      // Extreme tides: a solid pill with black bold text; an outline (and the color in the text) once past
      const lv_color_t color = l.extreme == tide::ExtremeKind::High ? RED : PURPLE;
      lv_obj_set_style_bg_opa(l.label, l.past ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
      lv_obj_set_style_border_width(l.label, l.past ? 2 : 0, 0);
      lv_obj_set_style_border_opa(l.label, LV_OPA_60, 0);
      lv_obj_set_style_text_color(l.label, l.past ? color : lv_color_hex(0x000000), 0);
      lv_obj_set_style_text_opa(l.label, l.past ? LV_OPA_60 : LV_OPA_COVER, 0);
      break;
    }
  }
}

void updatePast(int64_t now, bool force) {
  for (TimedLabel& l : g_timed) {
    const bool past = l.t < now;
    if (past == l.past && !force) continue;
    l.past = past;
    applyPastStyle(l);
  }
}

void placeNowLabel() {
  if (!g_overlay.visible) {
    lv_obj_add_flag(g_nowLabel, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_label_set_text(g_nowLabel, g_overlay.label.c_str());
  const int w = textWidth(g_overlay.label, &font_label);
  const float left = g_chart.scale.gutter + (g_overlay.anchorEnd ? g_overlay.labelX - w : g_overlay.labelX);
  // Out of the way of the highs' and lows' labels (chart coordinates)
  std::vector<tide::Box> taken;
  const float lineH = font_label.line_height;
  for (const tide::HiloView& h : g_chart.hilo) {
    for (const std::pair<const std::string*, float> line : {std::make_pair(&h.time, h.line1), std::make_pair(&h.height, h.line2)}) {
      const float tw = textWidth(*line.first, &font_label) + (line.first == &h.height && h.extreme != tide::ExtremeKind::None ? 16 : 0);
      const float x = g_chart.scale.gutter + h.labelX - tw / 2;
      const float pad = line.first == &h.height && h.extreme != tide::ExtremeKind::None ? 1 : 0;  // a badge's padding
      const float top = line.second - ascent(&font_label) - pad;
      taken.push_back(tide::Box{x, top, x + tw, top + lineH + 2 * pad});
    }
  }
  const float top = tide::clearTop(left, left + w, g_overlay.labelY - ascent(&font_label), lineH, taken, 5,
                                   g_geometry.overlayTopMin - ascent(&font_label),
                                   g_chart.scale.axis - g_geometry.overlayBottomGap - ascent(&font_label));
  lv_obj_set_pos(g_nowLabel, static_cast<lv_coord_t>(std::lround(left)), static_cast<lv_coord_t>(CHART_Y + std::lround(top)));
  lv_obj_clear_flag(g_nowLabel, LV_OBJ_FLAG_HIDDEN);
}

// The axis title, rotated a quarter turn counterclockwise and centered on `middle` (chart y) in the
// gutter. LVGL 8 can't rotate a label reliably, so the text is drawn into a scratch canvas and its
// pixels copied, rotated, into a canvas of their own.
void placeAxisTitle(const std::string& text, float middle) {
  static lv_obj_t* rotated = nullptr;
  static std::string shown;
  static lv_color_t* pixels = nullptr;
  const int w = textWidth(text, &font_small) + 2;
  const int h = font_small.line_height;
  if (text != shown) {
    shown = text;
    std::vector<lv_color_t> flat(static_cast<size_t>(w) * h);
    lv_obj_t* scratch = lv_canvas_create(lv_scr_act());
    lv_canvas_set_buffer(scratch, flat.data(), w, h, LV_IMG_CF_TRUE_COLOR);
    lv_canvas_fill_bg(scratch, BACKGROUND, LV_OPA_COVER);
    lv_draw_label_dsc_t dsc;
    lv_draw_label_dsc_init(&dsc);
    dsc.font = &font_small;
    dsc.color = AXIS_TITLE;
    lv_canvas_draw_text(scratch, 1, 0, w, &dsc, text.c_str());
    lv_obj_del(scratch);
    free(pixels);
    pixels = static_cast<lv_color_t*>(malloc(sizeof(lv_color_t) * w * h));
    for (int y = 0; y < h; y++) {
      for (int x = 0; x < w; x++) pixels[(w - 1 - x) * h + y] = flat[static_cast<size_t>(y) * w + x];
    }
    if (rotated == nullptr) rotated = lv_canvas_create(lv_scr_act());
    lv_canvas_set_buffer(rotated, pixels, h, w, LV_IMG_CF_TRUE_COLOR);
    lv_obj_move_background(rotated);
  }
  lv_obj_set_pos(rotated, 4, static_cast<lv_coord_t>(CHART_Y + std::lround(middle - w / 2.0f)));
  lv_obj_move_foreground(rotated);
}

void buildLabels(int64_t now) {
  lv_obj_clean(g_labels);
  g_timed.clear();
  const tide::Chart& c = g_chart;
  const tide::Scale& s = c.scale;

  // Height scale in the gutter, and the rotated axis title
  for (const tide::GridLevel& l : c.levels) {
    lv_obj_t* label = makeLabel(g_labels, &font_small, l.v == 0 ? SCALE_ZERO : SCALE, l.label);
    const int w = textWidth(l.label, &font_small);
    lv_obj_set_pos(label, static_cast<lv_coord_t>(s.gutter - 8 - w), static_cast<lv_coord_t>(std::lround(l.y - font_small.line_height / 2.0f)));
  }
  placeAxisTitle(c.axisTitle, (s.top + s.bottom) / 2);

  if (c.hasMsl) placeText("MSL", &font_small, MSL_LABEL, s.plotWidth - 4, c.mslY - 5, Anchor::End);

  // Highs and lows: time, then height (on a pill for extreme tides)
  for (const tide::HiloView& h : c.hilo) {
    lv_obj_t* time = placeText(h.time, &font_label, LABEL_TIME, h.labelX, h.line1, Anchor::Middle);
    g_timed.push_back(TimedLabel{h.t, time, TimedLabel::Time, h.extreme});
    if (h.extreme == tide::ExtremeKind::None) {
      lv_obj_t* height = placeText(h.height, &font_label, BLUE, h.labelX, h.line2, Anchor::Middle);
      g_timed.push_back(TimedLabel{h.t, height, TimedLabel::Height, h.extreme});
    } else {
      constexpr int PAD_X = 8, PAD_Y = 1;
      lv_obj_t* badge = placeText(h.height, &font_label_bold, lv_color_hex(0x000000), h.labelX, h.line2, Anchor::Middle, PAD_X, PAD_Y);
      const lv_color_t color = h.extreme == tide::ExtremeKind::High ? RED : PURPLE;
      lv_obj_set_style_bg_color(badge, color, 0);
      lv_obj_set_style_border_color(badge, color, 0);
      lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_pad_hor(badge, PAD_X, 0);
      lv_obj_set_style_pad_ver(badge, PAD_Y, 0);
      g_timed.push_back(TimedLabel{h.t, badge, TimedLabel::Badge, h.extreme});
    }
  }

  // X-axis: hours under the six-hour ticks, day names at the start of each day
  for (const tide::Tick& t : c.ticks) {
    lv_obj_t* hour = placeText(t.label, &font_small, HOUR, t.x, c.labelRow, Anchor::Middle);
    g_timed.push_back(TimedLabel{t.t, hour, TimedLabel::Hour, tide::ExtremeKind::None});
  }
  placeText(c.day1, &font_label_bold, DAY, c.day1X, c.labelRow + 1, Anchor::Start);
  placeText(c.day2, &font_label_bold, DAY, c.day2X, c.labelRow + 1, Anchor::Start);

  updatePast(now, true);
}

void renderAll(int64_t now) {
  tide::PixelBuffer buffer{reinterpret_cast<uint16_t*>(g_pixels), SCREEN_W, CHART_H};
  tide::renderChart(g_chart, g_overlay, now, g_style, buffer, 0, SCREEN_W);
  lv_obj_invalidate(g_canvas);
}

std::string headerName(const tide::TideState& state) {
  std::string name = !g_nameSetting.empty() ? g_nameSetting : !state.stationName.empty() ? state.stationName : g_stationID;
  if (state.modeled) name += "*";
  return upper(name);
}

void updateOverlay(int64_t now, bool force) {
  if (!g_haveChart) return;
  const int64_t minute = now / tide::MINUTE_MS;
  if (minute == g_overlayMinute && !force) return;
  g_overlayMinute = minute;

  const tide::Overlay next = tide::overlayState(g_chart.scale, g_curve, now, g_options.units, g_latest, g_geometry);
  if (!force) {
    int x0 = 0, x1 = 0;
    tide::changedColumns(g_chart, g_overlay, next, g_style, x0, x1);
    g_overlay = next;
    if (x1 > x0) {
      tide::PixelBuffer buffer{reinterpret_cast<uint16_t*>(g_pixels), SCREEN_W, CHART_H};
      tide::renderChart(g_chart, g_overlay, now, g_style, buffer, x0, x1);
      lv_area_t area;
      lv_obj_get_coords(g_canvas, &area);
      area.x1 += x0;
      area.x2 = area.x1 + (x1 - x0) - 1;
      lv_obj_invalidate_area(g_canvas, &area);
    }
  } else {
    g_overlay = next;
  }
  placeNowLabel();
  updatePast(now, false);
}

uint32_t oysterColor(tide::TextColor c) {
  switch (c) {
    case tide::TextColor::Red: return OYSTER_RED;
    case tide::TextColor::Green: return OYSTER_GREEN;
    case tide::TextColor::Yellow: return OYSTER_YELLOW;
    default: return OYSTER_GRAY;
  }
}

// The oyster warning's text for this moment (it can change without new data: at 24 hours old, and
// when the Vibrio season starts or ends)
void refreshOyster(int64_t now) {
  if (!g_oysterOn) return;
  std::string text, plain;
  for (const tide::TextPart& part : tide::oysterMessage(g_oysterStatus, now, g_options.zone)) {
    char hex[8];
    snprintf(hex, sizeof hex, "%06X", static_cast<unsigned>(oysterColor(part.color)));
    text += std::string("#") + hex + " " + part.text + "#";
    plain += part.text;
  }
  if (text == g_oysterText) return;
  g_oysterText = text;
  g_oysterPlain = plain;
  lv_label_set_text(g_oyster, text.c_str());
  g_headerDirty = true;
}

void setName(const std::string& name) {
  if (name == g_nameText) return;
  g_nameText = name;
  lv_label_set_text(g_name, name.c_str());
  g_headerDirty = true;
}

// The name, then the oyster warning centered in the space left before the date. A long name is cut
// short (with an ellipsis) to leave the warning room. Without the warning, the name keeps its 520 px.
void layoutHeader() {
  if (g_dateX < 0) return;
  g_headerDirty = false;
  if (!g_oysterOn) {
    lv_obj_set_width(g_name, 520);
    return;
  }
  const int natural = textWidth(g_nameText, &font_header) + 1;
  const int textW = textWidth(g_oysterPlain, &font_small);
  const int nameW = std::max(0, std::min(natural, g_dateX - OYSTER_GAP - textW - OYSTER_GAP - MARGIN));
  lv_obj_set_width(g_name, nameW);
  const int left = MARGIN + nameW + OYSTER_GAP;
  const int right = g_dateX - OYSTER_GAP;
  lv_obj_set_pos(g_oyster, static_cast<lv_coord_t>(left + std::max(0, (right - left - textW) / 2)),
                 static_cast<lv_coord_t>(6 + ascent(&font_header) - ascent(&font_small)));
}

std::string g_failedText;  // "(latest update failed)" or ""

// The status line: the failed-update marker, then the note about old observations
void refreshStatusLine(int64_t now) {
  const std::string note = g_haveChart ? tide::observationNote(g_latestObservedAt, now, g_options.zone) : "";
  std::string text = g_failedText;
  if (!note.empty()) text += (text.empty() ? "" : " ") + note;
  setStatusLine(text);
}

}  // namespace

void create(const tide::ChartOptions& options, const std::string& stationName, const std::string& stationID,
            bool oysterWarning) {
  g_options = options;
  g_oysterOn = oysterWarning;
  g_geometry = chartGeometry();
  g_style = rasterStyle();
  g_nameSetting = stationName;
  g_stationID = stationID;

  lv_obj_t* screen = lv_scr_act();
  lv_obj_set_style_bg_color(screen, BACKGROUND, 0);
  lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

  // Header: station name (MagicMirror's module header: uppercase, grey, with a rule under it),
  // date and time at the right
  g_nameText = upper(!stationName.empty() ? stationName : stationID);
  g_name = makeLabel(screen, &font_header, HEADER, g_nameText);
  lv_obj_set_pos(g_name, MARGIN, 6);
  lv_obj_set_size(g_name, 520, font_header.line_height);  // one line: a long name ends in "…" (LONG_DOT needs a height)
  lv_label_set_long_mode(g_name, LV_LABEL_LONG_DOT);
  g_time = makeLabel(screen, &font_header, CLOCK);
  lv_obj_align(g_time, LV_ALIGN_TOP_RIGHT, -MARGIN, 6);
  g_colonCover = lv_obj_create(screen);
  lv_obj_remove_style_all(g_colonCover);
  lv_obj_set_style_bg_color(g_colonCover, BACKGROUND, 0);
  lv_obj_set_style_bg_opa(g_colonCover, LV_OPA_COVER, 0);
  lv_obj_clear_flag(g_colonCover, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(g_colonCover, LV_OBJ_FLAG_HIDDEN);
  g_date = makeLabel(screen, &font_small, DIMMED);
  lv_obj_t* rule = lv_obj_create(screen);
  lv_obj_remove_style_all(rule);
  lv_obj_set_style_bg_color(rule, HEADER_RULE, 0);
  lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
  lv_obj_set_pos(rule, MARGIN, HEADER_LINE_Y);
  lv_obj_set_size(rule, SCREEN_W - 2 * MARGIN, 1);
  // The oyster warning (on the date's baseline; placed by layoutHeader)
  g_oyster = makeLabel(screen, &font_small, DIMMED);
  lv_label_set_recolor(g_oyster, true);
  if (!g_oysterOn) lv_obj_add_flag(g_oyster, LV_OBJ_FLAG_HIDDEN);
  refreshOyster(0);

  // The chart: graphics in a canvas (drawn by chart_raster), text on top
  g_pixels = static_cast<lv_color_t*>(malloc(sizeof(lv_color_t) * SCREEN_W * CHART_H));
  g_canvas = lv_canvas_create(screen);
  lv_canvas_set_buffer(g_canvas, g_pixels, SCREEN_W, CHART_H, LV_IMG_CF_TRUE_COLOR);
  lv_canvas_fill_bg(g_canvas, BACKGROUND, LV_OPA_COVER);
  lv_obj_set_pos(g_canvas, 0, CHART_Y);
  lv_obj_add_flag(g_canvas, LV_OBJ_FLAG_HIDDEN);

  g_labels = lv_obj_create(screen);
  lv_obj_remove_style_all(g_labels);
  lv_obj_set_pos(g_labels, 0, CHART_Y);
  lv_obj_set_size(g_labels, SCREEN_W, CHART_H);
  lv_obj_clear_flag(g_labels, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_clear_flag(g_labels, LV_OBJ_FLAG_CLICKABLE);

  g_nowLabel = makeLabel(screen, &font_label, NOW_LABEL);
  lv_obj_add_flag(g_nowLabel, LV_OBJ_FLAG_HIDDEN);

  g_message = makeLabel(screen, &font_label, DIMMED, "Loading tides\xE2\x80\xA6");
  lv_obj_set_pos(g_message, MARGIN, CHART_Y + 16);
  lv_obj_set_width(g_message, SCREEN_W - 2 * MARGIN);
  lv_label_set_long_mode(g_message, LV_LABEL_LONG_WRAP);

  g_status = makeLabel(screen, &font_small, DIMMED);
  lv_obj_set_width(g_status, SCREEN_W - 2 * MARGIN);
  lv_obj_set_style_text_align(g_status, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(g_status, MARGIN, STATUS_Y);

  g_wifiNotice = makeLabel(screen, &font_small, lv_color_hex(0xdddddd));
  lv_obj_set_style_bg_color(g_wifiNotice, BACKGROUND, 0);
  lv_obj_set_style_bg_opa(g_wifiNotice, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_left(g_wifiNotice, 8, 0);
  lv_obj_align(g_wifiNotice, LV_ALIGN_BOTTOM_RIGHT, -MARGIN, -4);
}

void tick(int64_t now) {
  const int64_t minute = now / tide::MINUTE_MS;
  if (minute != g_shownMinute) {
    g_shownMinute = minute;
    lv_label_set_text(g_time, tide::formatTime(now, g_options.zone).c_str());
    lv_label_set_text(g_date, tide::formatDate(now, g_options.zone).c_str());
    lv_obj_update_layout(g_time);
    // The date sits left of the time, on the same baseline
    const int dateW = textWidth(lv_label_get_text(g_date), &font_small);
    g_dateX = lv_obj_get_x(g_time) - 12 - dateW;
    lv_obj_set_pos(g_date, g_dateX, 6 + ascent(&font_header) - ascent(&font_small));
    g_headerDirty = true;
    refreshOyster(now);
    // The colon's cover spans the colon's advance ("15:" less "15"), the label's full height
    const std::string text = lv_label_get_text(g_time);
    const int before = textWidth(text.substr(0, 2), &font_header);
    lv_obj_set_pos(g_colonCover, lv_obj_get_x(g_time) + before, lv_obj_get_y(g_time));
    lv_obj_set_size(g_colonCover, textWidth(text.substr(0, 3), &font_header) - before, lv_obj_get_height(g_time));
  }
  // Blink the colon: only the cover's few pixels redraw each second
  const bool coverOn = !tide::clockColonShown(now);
  if (coverOn == lv_obj_has_flag(g_colonCover, LV_OBJ_FLAG_HIDDEN)) {
    if (coverOn) lv_obj_clear_flag(g_colonCover, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(g_colonCover, LV_OBJ_FLAG_HIDDEN);
  }
  if (g_headerDirty) layoutHeader();
  updateOverlay(now, false);
  refreshStatusLine(now);
}

void show(const tide::TideState& state, int64_t now) {
  g_oysterStatus = state.oysters;
  refreshOyster(now);
  g_headerDirty = true;
  if (!state.hasData) {
    g_failedText.clear();
    setName(headerName(state));
    showStatus(state.lastFetchFailed ? "Tide data unavailable: " + state.error : "Loading tides\xE2\x80\xA6");
    return;
  }

  lv_obj_add_flag(g_message, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(g_canvas, LV_OBJ_FLAG_HIDDEN);
  setName(headerName(state));
  g_failedText = state.lastFetchFailed ? "(latest update failed)" : "";

  // Observations and highs/lows for the predictions' window
  tide::ChartData data;
  data.window = state.window;
  data.curve = state.curve;
  for (const tide::Point& p : state.observations) {
    if (p.t >= state.window.start && p.t <= state.window.end) data.observations.push_back(p);
  }
  // The ETSS curve when shown (state.etssVisible, decided by the service)
  if (state.etssVisible) {
    for (const tide::Point& p : state.etss) {
      if (p.t >= state.window.start && p.t <= state.window.end) data.etss.push_back(p);
    }
  }
  // Only the window's highs and lows (NOAA sends just those; a replay may send more)
  tide::Points hilo;
  for (const tide::Point& p : state.hilo) {
    if (p.t >= state.window.start && p.t <= state.window.end) hilo.push_back(p);
  }
  data.hilo = tide::shownExtremes(hilo, data.observations, data.etss);
  g_chart = tide::buildChart(data, g_options, g_geometry);
  g_curve = state.curve;
  g_latest = data.observations.empty() ? tide::Point{} : data.observations.back();
  g_latestObservedAt = state.latestObservedAt;
  g_haveChart = true;

  g_overlay = tide::overlayState(g_chart.scale, g_curve, now, g_options.units, g_latest, g_geometry);
  g_overlayMinute = now / tide::MINUTE_MS;
  renderAll(now);
  buildLabels(now);
  placeNowLabel();
  tick(now);
}

void setLoading(bool on) {
  if (on == g_loading) return;
  g_loading = on;
  lv_obj_set_style_text_color(g_name, on ? BLUE : HEADER, 0);
}

void showStatus(const std::string& text) {
  lv_label_set_text(g_message, text.c_str());
  if (!g_haveChart) lv_obj_clear_flag(g_message, LV_OBJ_FLAG_HIDDEN);
}

void showWifiNotice(const std::string& text) { lv_label_set_text(g_wifiNotice, text.c_str()); }

void showCover(int64_t color) {
  static lv_obj_t* cover = nullptr;
  static int64_t shown = -1;
  if (color == shown) return;
  shown = color;
  if (cover == nullptr) {
    cover = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(cover);
    lv_obj_set_size(cover, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(cover, LV_OPA_COVER, 0);
    lv_obj_clear_flag(cover, LV_OBJ_FLAG_CLICKABLE);
  }
  if (color < 0) {
    lv_obj_add_flag(cover, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_obj_set_style_bg_color(cover, lv_color_hex(static_cast<uint32_t>(color)), 0);
  lv_obj_clear_flag(cover, LV_OBJ_FLAG_HIDDEN);
}

bool hasChart() { return g_haveChart; }

// ---- EASTER EGG: see lib/tide_core/src/easter_egg.h (its only documentation, on purpose) ----
// A full-screen canvas on the top layer, above the chart (and above showCover's cover, which is why
// the board ends the egg before the reboot flash). Its two buffers come from PSRAM (malloc puts
// blocks this big there) only while it shows: the decoded poster, and the frame being shown.
namespace {
lv_obj_t* g_eggCanvas = nullptr;
uint16_t* g_eggPoster = nullptr;
lv_color_t* g_eggFrame = nullptr;
uint32_t g_eggStarted = 0, g_eggDuration = 0, g_eggNextFrame = 0;
tide::EggRandom g_eggRandom(1);

void eggDrawFrame(uint32_t nowMs) {
  const tide::GlitchFrame f = tide::planGlitchFrame(g_eggRandom);
  // The screen behind is the chart's canvas (the header's text isn't in it, so it shows as black)
  const uint16_t* behind = g_haveChart ? reinterpret_cast<const uint16_t*>(g_pixels) : nullptr;
  tide::renderGlitchFrame(f, g_eggPoster, behind, CHART_Y, CHART_H, reinterpret_cast<uint16_t*>(g_eggFrame));
  lv_obj_invalidate(g_eggCanvas);
  g_eggNextFrame = nowMs + f.holdMs;
}
}  // namespace

static_assert(sizeof(lv_color_t) == sizeof(uint16_t), "the egg's frames are RGB565");

void eggStart(uint32_t nowMs, uint32_t durationMs, uint32_t seed) {
  if (g_eggCanvas != nullptr) return;
  const size_t pixels = static_cast<size_t>(tide::EGG_W) * tide::EGG_H;
  g_eggPoster = static_cast<uint16_t*>(malloc(sizeof(uint16_t) * pixels));
  g_eggFrame = static_cast<lv_color_t*>(malloc(sizeof(lv_color_t) * pixels));
  if (g_eggPoster == nullptr || g_eggFrame == nullptr ||
      !tide::decodeEggImage(EGG_IMAGE_RLE, EGG_IMAGE_RLE_LEN, g_eggPoster, pixels)) {
    free(g_eggPoster);
    free(g_eggFrame);
    g_eggPoster = nullptr;
    g_eggFrame = nullptr;
    return;
  }
  g_eggRandom = tide::EggRandom(seed);
  g_eggCanvas = lv_canvas_create(lv_layer_top());
  lv_canvas_set_buffer(g_eggCanvas, g_eggFrame, tide::EGG_W, tide::EGG_H, LV_IMG_CF_TRUE_COLOR);
  lv_obj_set_pos(g_eggCanvas, 0, 0);
  lv_obj_clear_flag(g_eggCanvas, LV_OBJ_FLAG_CLICKABLE);
  g_eggStarted = nowMs;
  g_eggDuration = durationMs;
  eggDrawFrame(nowMs);
}

bool eggTick(uint32_t nowMs) {
  if (g_eggCanvas == nullptr) return false;
  if (nowMs - g_eggStarted >= g_eggDuration) {
    eggStop();
    return false;
  }
  if (static_cast<int32_t>(nowMs - g_eggNextFrame) >= 0) eggDrawFrame(nowMs);
  return true;
}

void eggStop() {
  if (g_eggCanvas == nullptr) return;
  lv_obj_del(g_eggCanvas);
  g_eggCanvas = nullptr;
  free(g_eggPoster);
  free(g_eggFrame);
  g_eggPoster = nullptr;
  g_eggFrame = nullptr;
  lv_obj_invalidate(lv_scr_act());
}

bool eggShowing() { return g_eggCanvas != nullptr; }

}  // namespace ui
