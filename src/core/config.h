// Persistent settings and their text (INI-like, UTF-8) serialisation. Pure.
#pragma once
#include <cstdint>
#include <string>

#include "core/types.h"

namespace p2t {

// Target rectangle stored relative to the monitor it belongs to, so it follows that monitor when
// the desktop layout changes. Identified by device interface path, then GDI name.
struct ScreenAnchor {
  std::string monitorPath;   // \\?\DISPLAY#... (EnumDisplayDevices EDD_GET_DEVICE_INTERFACE_NAME)
  std::string monitorName;   // \\.\DISPLAY1
  PixelRect rel{};           // relative to the monitor's top-left, physical pixels
  int32_t monitorWidth = 0;  // monitor size when saved (rescale if the resolution changed)
  int32_t monitorHeight = 0;
  bool valid() const { return !rel.empty() && monitorWidth > 0 && monitorHeight > 0; }
};

constexpr int kConfigVersion = 1;

struct AppConfig {
  int version = kConfigVersion;
  Mode mode = Mode::AimOnly;
  bool aimSet = false;  // false: compute a default from the device once it is known
  NormRect aim{};
  ScreenAnchor screen{};
  std::string devicePath;        // raw input device name of the chosen touchpad
  uint32_t hotkeyMods = 0x2 | 0x4;  // Ctrl+Shift
  uint32_t hotkeyVk = 0x78;         // F9
  // The game's two hit actions. A landing uses the first whenever it is free, the second only
  // while the first is held; [1] = 0: one key. Default left mouse button + X: a tap is a click
  // everywhere (menus too) and both are hit actions in osu!.
  uint32_t hitKeys[2] = {0x01, 0x58};
  bool auxZone = true;        // left-hand strip left of the aim box
  bool aspectLock = false;    // keep the aim box at the target's aspect ratio
  uint32_t blockGestures = kGestureAll;  // GestureGroup bits blocked while output is active
  uint32_t gesturesWhenOn = kGestureAll;  // the groups the switch turns back on (never 0)
  std::string targetProcess = "osu!.exe";  // ';'-separated; empty = any app except Pad2Tab
  std::string language;  // "zh" or "en"; empty = follow the system UI language
};

std::string serializeConfig(const AppConfig& c);
// Unknown keys are ignored, malformed values keep their defaults.
AppConfig parseConfig(const std::string& text);

// Clamp/repair a normalised rectangle (ordering, range, minimum size).
NormRect sanitize(const NormRect& r, double minSize);

}  // namespace p2t
