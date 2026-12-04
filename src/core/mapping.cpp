#include "core/mapping.h"

#include <algorithm>
#include <cmath>

namespace p2t {

Mapper makeMapper(const PadRange& pad, const NormRect& aim, const PixelRect& screen, bool auxEnabled) {
  Mapper m;
  const double spanX = double(pad.maxX) - double(pad.minX);
  const double spanY = double(pad.maxY) - double(pad.minY);
  m.rawL = pad.minX + aim.left * spanX;
  m.rawR = pad.minX + aim.right * spanX;
  m.rawT = pad.minY + aim.top * spanY;
  m.rawB = pad.minY + aim.bottom * spanY;
  if (m.rawR < m.rawL) std::swap(m.rawL, m.rawR);
  if (m.rawB < m.rawT) std::swap(m.rawT, m.rawB);
  m.screen = screen;
  if (m.screen.width < 1) m.screen.width = 1;
  if (m.screen.height < 1) m.screen.height = 1;
  m.auxZone = auxEnabled && aim.left >= kAuxZoneMinWidth;
  return m;
}

static int32_t mapAxis(double raw, double lo, double hi, int32_t first, int32_t count) {
  if (count <= 1) return first;
  const double c = std::clamp(raw, lo, hi);
  const double span = hi - lo;
  // Degenerate (zero-width) source: everything lands in the middle of the target.
  const double u = span > 0 ? (c - lo) / span : 0.5;
  const double px = std::floor(u * double(count - 1) + 0.5);
  return first + std::clamp(int32_t(px), 0, count - 1);
}

PixelPoint mapClamped(const Mapper& m, int32_t rawX, int32_t rawY) {
  return {mapAxis(rawX, m.rawL, m.rawR, m.screen.left, m.screen.width),
          mapAxis(rawY, m.rawT, m.rawB, m.screen.top, m.screen.height)};
}

bool inAimRect(const Mapper& m, int32_t rawX, int32_t rawY) {
  return rawX >= m.rawL && rawX <= m.rawR && rawY >= m.rawT && rawY <= m.rawB;
}

bool inAuxZone(const Mapper& m, int32_t rawX, int32_t /*rawY*/) {
  // Whole-height strip left of the aim rectangle.
  return m.auxZone && rawX < m.rawL;
}

double normalizeX(const PadRange& pad, int32_t rawX) {
  const double span = double(pad.maxX) - double(pad.minX);
  return span > 0 ? (rawX - pad.minX) / span : 0.0;
}

double normalizeY(const PadRange& pad, int32_t rawY) {
  const double span = double(pad.maxY) - double(pad.minY);
  return span > 0 ? (rawY - pad.minY) / span : 0.0;
}

int32_t toAbsoluteCoord(int32_t pixel, int32_t origin, int32_t extent) {
  if (extent <= 1) return 0;
  const int64_t rel = std::clamp<int64_t>(int64_t(pixel) - origin, 0, extent - 1);
  const int64_t abs = (rel * 65536 + extent - 1) / extent;  // ceil(rel * 65536 / extent)
  return int32_t(std::min<int64_t>(abs, 65535));
}

int32_t fromAbsoluteCoord(int32_t abs, int32_t origin, int32_t extent) {
  return origin + int32_t((int64_t(abs) * extent) / 65536);
}

NormRect fitAspect(double padWidthMm, double padHeightMm, double screenAspect, double leftLimit) {
  NormRect r;
  leftLimit = std::clamp(leftLimit, 0.0, 0.9);
  if (padWidthMm <= 0 || padHeightMm <= 0 || screenAspect <= 0) {
    r.left = leftLimit;
    return r;
  }
  const double availW = (1.0 - leftLimit) * padWidthMm;
  double wMm = availW;
  double hMm = wMm / screenAspect;
  if (hMm > padHeightMm) {
    hMm = padHeightMm;
    wMm = hMm * screenAspect;
  }
  r.right = 1.0;
  r.left = 1.0 - wMm / padWidthMm;
  const double h = hMm / padHeightMm;
  r.top = (1.0 - h) / 2.0;
  r.bottom = r.top + h;
  return r;
}

double normAspect(double padWidthMm, double padHeightMm, double screenAspect) {
  if (padWidthMm <= 0 || padHeightMm <= 0 || screenAspect <= 0) return 0;
  return screenAspect * padHeightMm / padWidthMm;
}

}  // namespace p2t
