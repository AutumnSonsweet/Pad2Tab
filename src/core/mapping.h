// Pad-to-screen mapping. Pure functions; all screen values are physical pixels.
#pragma once
#include "core/types.h"

namespace p2t {

// Precomputed mapping from raw device units inside the aim rectangle to the
// first..last usable pixel of the target rectangle (left .. left + width - 1).
struct Mapper {
  double rawL = 0, rawT = 0, rawR = 1, rawB = 1;  // aim rectangle in raw device units
  PixelRect screen{};
  bool auxZone = false;  // a strip left of the aim rectangle exists (width > 0)
};

// The aux strip only exists if the aim rectangle's left edge is clearly away from the pad edge.
constexpr double kAuxZoneMinWidth = 0.005;

// auxEnabled: the aux strip is switched on (it still needs room left of the aim rectangle).
Mapper makeMapper(const PadRange& pad, const NormRect& aim, const PixelRect& screen, bool auxEnabled = true);

// Map a raw coordinate, clamping it into the aim rectangle first.
PixelPoint mapClamped(const Mapper& m, int32_t rawX, int32_t rawY);

// Zone tests on raw coordinates (touch mode role assignment at touch-down).
bool inAimRect(const Mapper& m, int32_t rawX, int32_t rawY);
bool inAuxZone(const Mapper& m, int32_t rawX, int32_t rawY);

// Raw -> 0..1 within the device's logical range (not clamped).
double normalizeX(const PadRange& pad, int32_t rawX);
double normalizeY(const PadRange& pad, int32_t rawY);

// SendInput absolute coordinates (MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK).
// Windows converts back with pixel = origin + floor(abs * extent / 65536). The encoder picks the
// smallest abs value that decodes to the requested pixel, which also decodes correctly when the
// conversion rounds instead of truncating (requires extent <= 32768, true for any real desktop).
int32_t toAbsoluteCoord(int32_t pixel, int32_t origin, int32_t extent);
int32_t fromAbsoluteCoord(int32_t abs, int32_t origin, int32_t extent);

// Aim rectangle with the same aspect ratio as the target rectangle, as large as possible inside
// [leftLimit, 1] x [0, 1] of the pad, right-aligned and vertically centred.
NormRect fitAspect(double padWidthMm, double padHeightMm, double screenAspect, double leftLimit);

// Aspect (width / height) a rectangle needs in pad-normalised units to have the physical aspect
// `screenAspect` on a pad of the given size.
double normAspect(double padWidthMm, double padHeightMm, double screenAspect);

}  // namespace p2t
