#include "core/window_fit.h"

#include <algorithm>

namespace p2t {

namespace {
// The size the panel was designed at, and how far it grows on large screens.
constexpr double kDesignW = 1100, kDesignH = 680;
constexpr double kMaxW = 1440, kMaxH = 900;
// On a large screen the window takes about this share of the work area...
constexpr double kShare = 0.72;
// ...and on a small one at most this share: the content shrinks before the window grows past it.
constexpr double kFitShare = 0.86;
// Keep a panel-like shape when the work area is very wide or tall.
constexpr double kMinAspect = 1.45, kMaxAspect = 1.75;
}  // namespace

PanelFit fitPanel(double workW, double workH, double frameW, double frameH) {
  // Preferred layout size at the system scale: a share of the screen, between the designed size
  // and the largest useful one.
  double w = kShare * workW - frameW, h = kShare * workH - frameH;
  w = std::min(w, h * kMaxAspect);
  h = std::min(h, w / kMinAspect);
  w = std::clamp(w, kDesignW, kMaxW);
  h = std::clamp(h, kDesignH, kMaxH);

  // The largest client area the window may take, in DIPs of the monitor.
  const double availW = std::max(1.0, kFitShare * workW - frameW);
  const double availH = std::max(1.0, kFitShare * workH - frameH);

  // First give up the extra room down to the panel's minimum; only then draw the content smaller.
  PanelFit f;
  f.zoom = std::clamp(std::min(availW / kPanelMinW, availH / kPanelMinH), kPanelMinZoom, 1.0);
  f.width = std::min(w, availW / f.zoom);
  f.height = std::min(h, availH / f.zoom);
  return f;
}

}  // namespace p2t
