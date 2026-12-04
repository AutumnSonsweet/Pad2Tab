// Display layout in physical pixels (the process is per-monitor DPI aware v2).
#pragma once
#include <windows.h>

#include <string>
#include <vector>

#include "core/config.h"
#include "core/types.h"

namespace p2t {

struct MonitorInfo {
  HMONITOR handle = nullptr;
  std::wstring name;  // \\.\DISPLAY1
  std::wstring path;  // monitor device interface path (stable identifier)
  PixelRect rect{};
  bool primary = false;
  UINT dpi = 96;
};

std::vector<MonitorInfo> enumerateMonitors();
PixelRect virtualDesktopRect();

// Index of the monitor containing (x, y), else the nearest one; -1 if the list is empty.
int monitorAt(const std::vector<MonitorInfo>& mons, int x, int y);

// Absolute rectangle for a saved anchor (falls back to the primary monitor, full area).
PixelRect resolveAnchor(const ScreenAnchor& a, const std::vector<MonitorInfo>& mons, int* monitorIndex);

// Anchor for an absolute rectangle: the monitor containing its centre.
ScreenAnchor makeAnchor(const PixelRect& abs, const std::vector<MonitorInfo>& mons);

int primaryIndex(const std::vector<MonitorInfo>& mons);

}  // namespace p2t
