#include "core/rect_edit.h"

#include <algorithm>
#include <cmath>

namespace p2t {

Hit hitTest(const RectD& r, double x, double y, double tol) {
  const bool inX = x >= r.l - tol && x <= r.r + tol;
  const bool inY = y >= r.t - tol && y <= r.b + tol;
  if (!inX || !inY) return Hit::None;
  const bool nl = std::fabs(x - r.l) <= tol, nr = std::fabs(x - r.r) <= tol;
  const bool nt = std::fabs(y - r.t) <= tol, nb = std::fabs(y - r.b) <= tol;
  if (nl && nt) return Hit::TL;
  if (nr && nt) return Hit::TR;
  if (nl && nb) return Hit::BL;
  if (nr && nb) return Hit::BR;
  if (nl) return Hit::L;
  if (nr) return Hit::R;
  if (nt) return Hit::T;
  if (nb) return Hit::B;
  if (x > r.l && x < r.r && y > r.t && y < r.b) return Hit::Inside;
  return Hit::None;
}

RectD fitInside(const RectD& in, const RectD& bounds) {
  RectD r = in;
  const double w = std::min(r.w(), bounds.w());
  const double h = std::min(r.h(), bounds.h());
  r.l = std::clamp(r.l, bounds.l, bounds.r - w);
  r.t = std::clamp(r.t, bounds.t, bounds.b - h);
  r.r = r.l + w;
  r.b = r.t + h;
  return r;
}

RectD applyDrag(Hit hit, const RectD& s, double dx, double dy, const RectD& bounds, double minW, double minH) {
  RectD r = s;
  minW = std::min(minW, bounds.w());
  minH = std::min(minH, bounds.h());
  if (hit == Hit::Inside) {
    r.l += dx;
    r.r += dx;
    r.t += dy;
    r.b += dy;
    return fitInside(r, bounds);
  }
  const bool L = hit == Hit::L || hit == Hit::TL || hit == Hit::BL;
  const bool R = hit == Hit::R || hit == Hit::TR || hit == Hit::BR;
  const bool T = hit == Hit::T || hit == Hit::TL || hit == Hit::TR;
  const bool B = hit == Hit::B || hit == Hit::BL || hit == Hit::BR;
  if (L) r.l = std::clamp(s.l + dx, bounds.l, s.r - minW);
  if (R) r.r = std::clamp(s.r + dx, s.l + minW, bounds.r);
  if (T) r.t = std::clamp(s.t + dy, bounds.t, s.b - minH);
  if (B) r.b = std::clamp(s.b + dy, s.t + minH, bounds.b);
  return r;
}

RectD fromPoints(double x0, double y0, double x1, double y1, const RectD& bounds, double minW, double minH) {
  x0 = std::clamp(x0, bounds.l, bounds.r);
  x1 = std::clamp(x1, bounds.l, bounds.r);
  y0 = std::clamp(y0, bounds.t, bounds.b);
  y1 = std::clamp(y1, bounds.t, bounds.b);
  RectD r{std::min(x0, x1), std::min(y0, y1), std::max(x0, x1), std::max(y0, y1)};
  minW = std::min(minW, bounds.w());
  minH = std::min(minH, bounds.h());
  if (r.w() < minW) {
    if (x1 >= x0) r.r = r.l + minW; else r.l = r.r - minW;
  }
  if (r.h() < minH) {
    if (y1 >= y0) r.b = r.t + minH; else r.t = r.b - minH;
  }
  return fitInside(r, bounds);
}

namespace {

// Width for a rectangle growing from an anchor: at least the minimum size, at most what fits.
double clampWidth(double w, double maxW, double maxH, double minW, double minH, double aspect) {
  const double limit = std::max(0.0, std::min(maxW, maxH * aspect));
  return std::min(std::max(w, std::max(minW, minH * aspect)), limit);
}

// Rectangle of width w (height w / aspect) growing from (ax, ay) in direction (sx, sy).
RectD fromAnchor(double ax, double ay, double sx, double sy, double w, double aspect) {
  const double h = w / aspect;
  return RectD{sx > 0 ? ax : ax - w, sy > 0 ? ay : ay - h, sx > 0 ? ax + w : ax, sy > 0 ? ay + h : ay};
}

}  // namespace

RectD applyDragAspect(Hit hit, const RectD& s, double dx, double dy, const RectD& bounds, double minW, double minH,
                      double aspect) {
  if (aspect <= 0 || hit == Hit::Inside || hit == Hit::None) return applyDrag(hit, s, dx, dy, bounds, minW, minH);
  const bool L = hit == Hit::L || hit == Hit::TL || hit == Hit::BL;
  const bool R = hit == Hit::R || hit == Hit::TR || hit == Hit::BR;
  const bool T = hit == Hit::T || hit == Hit::TL || hit == Hit::TR;
  const bool B = hit == Hit::B || hit == Hit::BL || hit == Hit::BR;
  if ((L || R) && (T || B)) {
    const double ax = L ? s.r : s.l, ay = T ? s.b : s.t;
    const double sx = L ? -1 : 1, sy = T ? -1 : 1;
    double w = std::max(0.0, sx * ((L ? s.l : s.r) + dx - ax));
    const double h = std::max(0.0, sy * ((T ? s.t : s.b) + dy - ay));
    w = std::max(w, h * aspect);  // follow whichever side was pulled further
    w = clampWidth(w, sx > 0 ? bounds.r - ax : ax - bounds.l, sy > 0 ? bounds.b - ay : ay - bounds.t, minW, minH,
                   aspect);
    return fromAnchor(ax, ay, sx, sy, w, aspect);
  }
  if (L || R) {
    const double ax = L ? s.r : s.l, sx = L ? -1 : 1;
    const double w = clampWidth(std::max(0.0, sx * ((L ? s.l : s.r) + dx - ax)), sx > 0 ? bounds.r - ax : ax - bounds.l,
                                bounds.h(), minW, minH, aspect);
    const double h = w / aspect, cy = (s.t + s.b) / 2;
    const double t = std::clamp(cy - h / 2, bounds.t, bounds.b - h);
    return RectD{sx > 0 ? ax : ax - w, t, sx > 0 ? ax + w : ax, t + h};
  }
  const double ay = T ? s.b : s.t, sy = T ? -1 : 1;
  const double hRaw = std::max(0.0, sy * ((T ? s.t : s.b) + dy - ay));
  const double w = clampWidth(hRaw * aspect, bounds.w(), sy > 0 ? bounds.b - ay : ay - bounds.t, minW, minH, aspect);
  const double h = w / aspect, cx = (s.l + s.r) / 2;
  const double l = std::clamp(cx - w / 2, bounds.l, bounds.r - w);
  return RectD{l, sy > 0 ? ay : ay - h, l + w, sy > 0 ? ay + h : ay};
}

RectD fromPointsAspect(double x0, double y0, double x1, double y1, const RectD& bounds, double minW, double minH,
                       double aspect) {
  if (aspect <= 0) return fromPoints(x0, y0, x1, y1, bounds, minW, minH);
  x0 = std::clamp(x0, bounds.l, bounds.r);
  y0 = std::clamp(y0, bounds.t, bounds.b);
  const double sx = x1 >= x0 ? 1 : -1, sy = y1 >= y0 ? 1 : -1;
  double w = std::max(std::fabs(x1 - x0), std::fabs(y1 - y0) * aspect);
  w = clampWidth(w, sx > 0 ? bounds.r - x0 : x0 - bounds.l, sy > 0 ? bounds.b - y0 : y0 - bounds.t, minW, minH, aspect);
  // Too close to an edge for the minimum size: keep the minimum and shift it inside instead.
  const double minWa = std::min(std::max(minW, minH * aspect), std::min(bounds.w(), bounds.h() * aspect));
  return fitInside(fromAnchor(x0, y0, sx, sy, std::max(w, minWa), aspect), bounds);
}

RectD reshapeAspect(const RectD& r, const RectD& bounds, double aspect) {
  if (aspect <= 0 || r.w() <= 0 || r.h() <= 0) return fitInside(r, bounds);
  double h = std::sqrt(r.w() * r.h() / aspect), w = h * aspect;
  const double scale = std::min({1.0, bounds.w() / w, bounds.h() / h});
  w *= scale;
  h *= scale;
  const double cx = (r.l + r.r) / 2, cy = (r.t + r.b) / 2;
  return fitInside(RectD{cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2}, bounds);
}

}  // namespace p2t
