#include <cmath>

#include "core/mapping.h"
#include "test.h"

using namespace p2t;

namespace {
const PadRange kPad{0, 1481, 0, 911};  // ThinkBook X G2 IAH (21TU)
const NormRect kFull{0, 0, 1, 1};
}  // namespace

TEST(mapping_full_pad_corners_and_centre) {
  const Mapper m = makeMapper(kPad, kFull, PixelRect{0, 0, 2880, 1920});
  CHECK(mapClamped(m, 0, 0) == (PixelPoint{0, 0}));
  CHECK(mapClamped(m, 1481, 0) == (PixelPoint{2879, 0}));
  CHECK(mapClamped(m, 0, 911) == (PixelPoint{0, 1919}));
  CHECK(mapClamped(m, 1481, 911) == (PixelPoint{2879, 1919}));
  const PixelPoint c = mapClamped(m, 740, 455);
  CHECK_EQ(c.x, std::lround(740.0 / 1481 * 2879));
  CHECK_EQ(c.y, std::lround(455.0 / 911 * 1919));
}

TEST(mapping_test_area_raw_bounds) {
  // Central 90 x 60 mm test area: raw 171 76 1310 835.
  const NormRect aim{171.0 / 1481, 76.0 / 911, 1310.0 / 1481, 835.0 / 911};
  const Mapper m = makeMapper(kPad, aim, PixelRect{0, 0, 2880, 1920});
  CHECK(mapClamped(m, 171, 76) == (PixelPoint{0, 0}));
  CHECK(mapClamped(m, 1310, 835) == (PixelPoint{2879, 1919}));
  CHECK(mapClamped(m, 1310, 76) == (PixelPoint{2879, 0}));
  CHECK(mapClamped(m, 171, 835) == (PixelPoint{0, 1919}));
  // Outside the box clamps to the edge.
  CHECK(mapClamped(m, 0, 0) == (PixelPoint{0, 0}));
  CHECK(mapClamped(m, 1481, 911) == (PixelPoint{2879, 1919}));
  CHECK(mapClamped(m, 100, 500).x == 0);
  // Same raw coordinate always gives the same pixel.
  const PixelPoint a = mapClamped(m, 777, 444);
  for (int i = 0; i < 100; ++i) CHECK(mapClamped(m, 777, 444) == a);
}

TEST(mapping_negative_secondary_monitor) {
  // Secondary monitor left of and above the primary.
  const PixelRect scr{-1920, -300, 1920, 1080};
  const Mapper m = makeMapper(kPad, kFull, scr);
  CHECK(mapClamped(m, 0, 0) == (PixelPoint{-1920, -300}));
  CHECK(mapClamped(m, 1481, 911) == (PixelPoint{-1, 779}));
  const PixelPoint mid = mapClamped(m, 740, 455);
  CHECK(mid.x >= -1920 && mid.x <= -1);
  CHECK(mid.y >= -300 && mid.y <= 779);
}

TEST(mapping_narrow_and_degenerate) {
  // One-pixel target: everything maps to that pixel.
  Mapper m = makeMapper(kPad, kFull, PixelRect{100, 200, 1, 1});
  CHECK(mapClamped(m, 0, 0) == (PixelPoint{100, 200}));
  CHECK(mapClamped(m, 1481, 911) == (PixelPoint{100, 200}));
  // Two-pixel target: halves.
  m = makeMapper(kPad, kFull, PixelRect{0, 0, 2, 2});
  CHECK_EQ(mapClamped(m, 0, 0).x, 0);
  CHECK_EQ(mapClamped(m, 1481, 0).x, 1);
  CHECK_EQ(mapClamped(m, 700, 0).x, 0);
  CHECK_EQ(mapClamped(m, 800, 0).x, 1);
  // Zero-width source maps to the middle of the target.
  m = makeMapper(kPad, NormRect{0.5, 0.5, 0.5, 0.5}, PixelRect{0, 0, 101, 101});
  CHECK(mapClamped(m, 0, 0) == (PixelPoint{50, 50}));
  CHECK(mapClamped(m, 1481, 911) == (PixelPoint{50, 50}));
}

TEST(mapping_monotonic_and_in_range) {
  const Mapper m = makeMapper(kPad, NormRect{0.31, 0.12, 0.97, 0.88}, PixelRect{-1280, 50, 1279, 721});
  int prev = -100000;
  for (int x = 0; x <= 1481; ++x) {
    const PixelPoint p = mapClamped(m, x, 0);
    CHECK(p.x >= -1280 && p.x <= -1280 + 1279 - 1);
    CHECK(p.x >= prev);
    prev = p.x;
  }
}

TEST(mapping_zones) {
  const Mapper m = makeMapper(kPad, NormRect{0.3, 0.2, 1.0, 0.8}, PixelRect{0, 0, 100, 100});
  CHECK(m.auxZone);
  CHECK(inAuxZone(m, 0, 0));
  CHECK(inAuxZone(m, 443, 900));   // whole height strip
  CHECK(!inAuxZone(m, 445, 500));
  CHECK(inAimRect(m, 445, 500));
  CHECK(!inAimRect(m, 800, 100));  // above the aim box, right of the strip: neither
  CHECK(!inAuxZone(m, 800, 100));
  const Mapper off = makeMapper(kPad, NormRect{0.3, 0.2, 1.0, 0.8}, PixelRect{0, 0, 100, 100}, false);
  CHECK(!off.auxZone);  // switched off: the strip is just outside the box
  CHECK(!inAuxZone(off, 0, 0));
  const Mapper full = makeMapper(kPad, kFull, PixelRect{0, 0, 100, 100});
  CHECK(!full.auxZone);
  CHECK(!inAuxZone(full, 0, 0));
  CHECK(inAimRect(full, 0, 0));
}

TEST(absolute_coord_round_trip) {
  const int extents[] = {2, 3, 1920, 2880, 3840, 4800, 5760, 7680, 10240};
  for (int ext : extents) {
    for (int p = 0; p < ext; ++p) {
      const int abs = toAbsoluteCoord(p, 0, ext);
      CHECK(abs >= 0 && abs <= 65535);
      // Truncating conversion (documented behaviour) ...
      if (fromAbsoluteCoord(abs, 0, ext) != p) {
        CHECK_EQ(fromAbsoluteCoord(abs, 0, ext), p);
        break;
      }
      // ... and a rounding conversion both land on the same pixel.
      const long long rounded = (static_cast<long long>(abs) * ext + 32768) / 65536;
      if (rounded != p) {
        CHECK_EQ(rounded, p);
        break;
      }
    }
  }
  // Negative virtual-desktop origin.
  CHECK_EQ(fromAbsoluteCoord(toAbsoluteCoord(-1920, -1920, 4800), -1920, 4800), -1920);
  CHECK_EQ(fromAbsoluteCoord(toAbsoluteCoord(-1, -1920, 4800), -1920, 4800), -1);
  CHECK_EQ(fromAbsoluteCoord(toAbsoluteCoord(2879, -1920, 4800), -1920, 4800), 2879);
}

TEST(aspect_helpers) {
  // 117 x 72 mm pad, 3:2 screen, aux strip of at least 35 %.
  const NormRect r = fitAspect(117, 72, 1.5, 0.35);
  CHECK(std::fabs(r.right - 1.0) < 1e-9);
  CHECK(r.left >= 0.35 - 1e-9);
  const double aspect = (r.width() * 117) / (r.height() * 72);
  CHECK(std::fabs(aspect - 1.5) < 1e-6);
  CHECK(r.top >= 0 && r.bottom <= 1);
  // A normalised rectangle with normAspect has the screen's physical aspect on the pad.
  const double na = normAspect(117, 72, 1.5);
  CHECK(std::fabs((na * 117) / 72 - 1.5) < 1e-9);
  CHECK(normAspect(0, 72, 1.5) == 0);
}
