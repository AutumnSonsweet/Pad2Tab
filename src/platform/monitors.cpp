#include "platform/monitors.h"

#include <shellscalingapi.h>

#include <algorithm>
#include <climits>

#include "platform/win_util.h"

namespace p2t {

static BOOL CALLBACK enumProc(HMONITOR h, HDC, LPRECT, LPARAM lp) {
  auto* out = reinterpret_cast<std::vector<MonitorInfo>*>(lp);
  MONITORINFOEXW mi{};
  mi.cbSize = sizeof(mi);
  if (!GetMonitorInfoW(h, &mi)) return TRUE;
  MonitorInfo m;
  m.handle = h;
  m.name = mi.szDevice;
  m.rect = PixelRect{mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top};
  m.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
  UINT dx = 96, dy = 96;
  if (SUCCEEDED(GetDpiForMonitor(h, MDT_EFFECTIVE_DPI, &dx, &dy))) m.dpi = dx;
  DISPLAY_DEVICEW dd{};
  dd.cb = sizeof(dd);
  if (EnumDisplayDevicesW(mi.szDevice, 0, &dd, EDD_GET_DEVICE_INTERFACE_NAME)) m.path = dd.DeviceID;
  out->push_back(std::move(m));
  return TRUE;
}

std::vector<MonitorInfo> enumerateMonitors() {
  std::vector<MonitorInfo> out;
  EnumDisplayMonitors(nullptr, nullptr, enumProc, reinterpret_cast<LPARAM>(&out));
  // Stable order: primary first, then left-to-right, top-to-bottom.
  std::stable_sort(out.begin(), out.end(), [](const MonitorInfo& a, const MonitorInfo& b) {
    if (a.primary != b.primary) return a.primary;
    if (a.rect.left != b.rect.left) return a.rect.left < b.rect.left;
    return a.rect.top < b.rect.top;
  });
  return out;
}

PixelRect virtualDesktopRect() {
  return PixelRect{GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
                   GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN)};
}

int primaryIndex(const std::vector<MonitorInfo>& mons) {
  for (size_t i = 0; i < mons.size(); ++i)
    if (mons[i].primary) return int(i);
  return mons.empty() ? -1 : 0;
}

int monitorAt(const std::vector<MonitorInfo>& mons, int x, int y) {
  int best = -1;
  long long bestD = LLONG_MAX;
  for (size_t i = 0; i < mons.size(); ++i) {
    const PixelRect& r = mons[i].rect;
    if (r.contains(x, y)) return int(i);
    const long long dx = x < r.left ? r.left - x : (x >= r.right() ? x - r.right() + 1 : 0);
    const long long dy = y < r.top ? r.top - y : (y >= r.bottom() ? y - r.bottom() + 1 : 0);
    const long long d = dx * dx + dy * dy;
    if (d < bestD) {
      bestD = d;
      best = int(i);
    }
  }
  return best;
}

PixelRect resolveAnchor(const ScreenAnchor& a, const std::vector<MonitorInfo>& mons, int* monitorIndex) {
  int idx = -1;
  if (!a.monitorPath.empty()) {
    const std::wstring p = win::widen(a.monitorPath);
    for (size_t i = 0; i < mons.size() && idx < 0; ++i)
      if (_wcsicmp(mons[i].path.c_str(), p.c_str()) == 0) idx = int(i);
  }
  if (idx < 0 && !a.monitorName.empty()) {
    const std::wstring n = win::widen(a.monitorName);
    for (size_t i = 0; i < mons.size() && idx < 0; ++i)
      if (_wcsicmp(mons[i].name.c_str(), n.c_str()) == 0) idx = int(i);
  }
  const bool found = idx >= 0;
  if (!found) idx = primaryIndex(mons);
  if (monitorIndex) *monitorIndex = idx;
  if (idx < 0) return PixelRect{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
  const PixelRect& m = mons[size_t(idx)].rect;
  if (!found || !a.valid()) return m;

  PixelRect rel = a.rel;
  if (a.monitorWidth != m.width || a.monitorHeight != m.height) {
    // Resolution changed: keep the same relative area.
    const double sx = double(m.width) / a.monitorWidth, sy = double(m.height) / a.monitorHeight;
    rel = PixelRect{int32_t(rel.left * sx + 0.5), int32_t(rel.top * sy + 0.5), int32_t(rel.width * sx + 0.5),
                    int32_t(rel.height * sy + 0.5)};
  }
  rel.width = std::clamp(rel.width, 1, m.width);
  rel.height = std::clamp(rel.height, 1, m.height);
  rel.left = std::clamp(rel.left, 0, m.width - rel.width);
  rel.top = std::clamp(rel.top, 0, m.height - rel.height);
  return PixelRect{m.left + rel.left, m.top + rel.top, rel.width, rel.height};
}

ScreenAnchor makeAnchor(const PixelRect& abs, const std::vector<MonitorInfo>& mons) {
  ScreenAnchor a;
  const int idx = monitorAt(mons, abs.left + abs.width / 2, abs.top + abs.height / 2);
  if (idx < 0) return a;
  const MonitorInfo& m = mons[size_t(idx)];
  a.monitorPath = win::narrow(m.path);
  a.monitorName = win::narrow(m.name);
  a.monitorWidth = m.rect.width;
  a.monitorHeight = m.rect.height;
  PixelRect rel{abs.left - m.rect.left, abs.top - m.rect.top, abs.width, abs.height};
  rel.width = std::clamp(rel.width, 1, m.rect.width);
  rel.height = std::clamp(rel.height, 1, m.rect.height);
  rel.left = std::clamp(rel.left, 0, m.rect.width - rel.width);
  rel.top = std::clamp(rel.top, 0, m.rect.height - rel.height);
  a.rel = rel;
  return a;
}

}  // namespace p2t
