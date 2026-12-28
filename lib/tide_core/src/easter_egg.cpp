// EASTER EGG: see easter_egg.h for what this is and why it isn't documented anywhere else.
#include "easter_egg.h"

#include <cstring>

namespace tide {

uint32_t EggRandom::next() {
  s_ ^= s_ << 13;
  s_ ^= s_ >> 17;
  s_ ^= s_ << 5;
  return s_;
}

int64_t EggRandom::range(int64_t lo, int64_t hi) {
  if (hi <= lo) return lo;
  const uint64_t span = static_cast<uint64_t>(hi - lo) + 1;
  return lo + static_cast<int64_t>(next() % span);
}

EasterEggSchedule::EasterEggSchedule(uint32_t seed, uint32_t nowMs, uint32_t minGapMs, uint32_t maxGapMs)
    : random_(seed), minGap_(minGapMs), maxGap_(maxGapMs) {
  postpone(nowMs);
}

void EasterEggSchedule::postpone(uint32_t nowMs) {
  nextAt_ = nowMs + static_cast<uint32_t>(random_.range(minGap_, maxGap_));
}

uint32_t EasterEggSchedule::begin(uint32_t nowMs) {
  const uint32_t duration = static_cast<uint32_t>(random_.range(EGG_MIN_SHOW_MS, EGG_MAX_SHOW_MS));
  postpone(nowMs);
  return duration;
}

bool decodeEggImage(const uint16_t* rle, size_t len, uint16_t* out, size_t pixels) {
  if (len % 2 != 0) return false;
  size_t at = 0;
  for (size_t i = 0; i < len; i += 2) {
    const size_t count = rle[i];
    if (count > pixels - at) return false;
    for (size_t k = 0; k < count; k++) out[at + k] = rle[i + 1];
    at += count;
  }
  return at == pixels;
}

GlitchFrame planGlitchFrame(EggRandom& r) {
  GlitchFrame f;
  const int64_t kind = r.range(0, 99);
  if (kind < 25) {  // the clean poster, held a little longer
    f.holdMs = static_cast<uint32_t>(r.range(80, 250));
    return f;
  }
  if (kind < 33) {  // the chart flickers back
    f.oldOnly = true;
    f.holdMs = static_cast<uint32_t>(r.range(30, 90));
    return f;
  }
  if (kind < 37) {  // a dropped frame
    f.black = true;
    f.holdMs = static_cast<uint32_t>(r.range(30, 60));
    return f;
  }
  f.holdMs = static_cast<uint32_t>(r.range(30, 140));
  if (r.range(0, 99) < 30) f.roll = static_cast<int>(r.range(-140, 140));
  if (r.range(0, 99) < 35) f.tearY = static_cast<int>(r.range(40, EGG_H - 40));
  f.bandCount = static_cast<int>(r.range(1, GlitchFrame::MAX_BANDS));
  for (int i = 0; i < f.bandCount; i++) {
    GlitchBand& b = f.bands[i];
    b.h = static_cast<int>(r.range(2, 64));
    b.y = static_cast<int>(r.range(0, EGG_H - b.h));
    const int magnitude = static_cast<int>(r.range(8, 260));
    b.dx = r.range(0, 1) ? magnitude : -magnitude;
    if (r.range(0, 99) < 30) b.repeatRow = static_cast<int>(r.range(0, b.y));
  }
  if (r.range(0, 99) < 40) f.redShift = static_cast<int>(r.range(-14, 14));
  if (r.range(0, 99) < 25) {
    f.noiseH = static_cast<int>(r.range(2, 28));
    f.noiseY = static_cast<int>(r.range(0, EGG_H - f.noiseH));
    f.noiseSeed = r.next();
  }
  return f;
}

namespace {

int wrap(int v, int n) {
  v %= n;
  return v < 0 ? v + n : v;
}

}  // namespace

void renderGlitchFrame(const GlitchFrame& f, const uint16_t* image, const uint16_t* old, int oldY, int oldH,
                       uint16_t* out) {
  if (f.black) {
    memset(out, 0, sizeof(uint16_t) * EGG_W * EGG_H);
    return;
  }
  for (int y = 0; y < EGG_H; y++) {
    uint16_t* dst = out + static_cast<size_t>(y) * EGG_W;
    // The last band that covers this row wins
    const GlitchBand* band = nullptr;
    for (int i = 0; i < f.bandCount; i++) {
      if (y >= f.bands[i].y && y < f.bands[i].y + f.bands[i].h) band = &f.bands[i];
    }
    const int srcY = band != nullptr && band->repeatRow >= 0 ? band->repeatRow : y;
    const uint16_t* row = nullptr;
    if (f.oldOnly || (f.tearY >= 0 && y >= f.tearY)) {
      // The screen behind isn't rolled: it is the frame the panel "hadn't finished replacing"
      if (old != nullptr && srcY >= oldY && srcY < oldY + oldH) row = old + static_cast<size_t>(srcY - oldY) * EGG_W;
    } else {
      row = image + static_cast<size_t>(wrap(srcY - f.roll, EGG_H)) * EGG_W;
    }
    if (row == nullptr) {
      memset(dst, 0, sizeof(uint16_t) * EGG_W);
      continue;
    }
    const int dx = band != nullptr ? band->dx : 0;
    if (f.noiseH > 0 && y >= f.noiseY && y < f.noiseY + f.noiseH) {
      EggRandom noise(f.noiseSeed ^ (static_cast<uint32_t>(y) * 2654435761u));
      for (int x = 0; x < EGG_W; x++) dst[x] = row[noise.next() % EGG_W];
      continue;
    }
    int sx = wrap(-dx, EGG_W);
    int rx = wrap(-dx + f.redShift, EGG_W);
    for (int x = 0; x < EGG_W; x++) {
      uint16_t c = row[sx];
      if (f.redShift != 0) c = static_cast<uint16_t>((c & 0x07ff) | (row[rx] & 0xf800));
      dst[x] = c;
      if (++sx == EGG_W) sx = 0;
      if (++rx == EGG_W) rx = 0;
    }
  }
}

}  // namespace tide
