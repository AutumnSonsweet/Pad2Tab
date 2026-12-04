// Rectangle editing for the two previews: hit testing, move, edge/corner resize, drag-to-create.
// Works in an arbitrary model space (pad-normalised units or virtual-desktop pixels). Pure.
#pragma once

namespace p2t {

struct RectD {
  double l = 0, t = 0, r = 0, b = 0;
  double w() const { return r - l; }
  double h() const { return b - t; }
  bool operator==(const RectD&) const = default;
};

enum class Hit { None, Inside, L, R, T, B, TL, TR, BL, BR };

// Hit test in canvas pixels: rect and point already transformed to canvas space.
Hit hitTest(const RectD& rect, double x, double y, double tolerance);

// Apply a drag (dx, dy in model units) of `hit` to `start`, constrained to `bounds` and a
// minimum size. Moving keeps the size; resizing keeps the opposite edge.
RectD applyDrag(Hit hit, const RectD& start, double dx, double dy, const RectD& bounds, double minW,
                double minH);

// Rectangle spanned by two points, clamped to bounds and grown to the minimum size.
RectD fromPoints(double x0, double y0, double x1, double y1, const RectD& bounds, double minW, double minH);

// Fit `r` inside `bounds`: shrink if larger, then shift inside.
RectD fitInside(const RectD& r, const RectD& bounds);

// Aspect-locked variants; `aspect` = width / height in model units. Corners keep the opposite
// corner, edges keep the opposite edge and the centre line, creation starts at (x0, y0).
RectD applyDragAspect(Hit hit, const RectD& start, double dx, double dy, const RectD& bounds, double minW,
                      double minH, double aspect);
RectD fromPointsAspect(double x0, double y0, double x1, double y1, const RectD& bounds, double minW, double minH,
                       double aspect);

// `r` reshaped to `aspect` around its centre with the same area, shrunk and shifted into bounds.
RectD reshapeAspect(const RectD& r, const RectD& bounds, double aspect);

}  // namespace p2t
