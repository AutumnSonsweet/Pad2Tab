// Default size of the panel window for a monitor. Pure arithmetic in DIPs of that monitor (its
// pixels divided by its scale factor), so it can be tested without a screen.
#pragma once

namespace p2t {

struct PanelFit {
  // Client size in layout units: the DIPs the panel lays itself out in.
  double width = 0, height = 0;
  // UI scale on top of the monitor's scale factor (<= 1). Below 1 when the work area is too small
  // for the panel at the system scale: then the content is drawn smaller, so the window still
  // leaves some room around it instead of covering the whole screen.
  double zoom = 1;
};

// The panel needs about this much room (layout units): the sidebar's controls stack to this height.
constexpr double kPanelMinW = 880, kPanelMinH = 644;
// Never draw the content smaller than this share of the system scale.
constexpr double kPanelMinZoom = 0.8;

// workW/workH: the monitor's work area; frameW/frameH: what the window frame adds to the client
// area. All in DIPs of the monitor.
PanelFit fitPanel(double workW, double workH, double frameW, double frameH);

}  // namespace p2t
