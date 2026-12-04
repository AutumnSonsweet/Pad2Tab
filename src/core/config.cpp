#include "core/config.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

#include "core/hotkey_rules.h"

namespace p2t {

NormRect sanitize(const NormRect& in, double minSize) {
  NormRect r = in;
  auto fix = [](double v) { return std::isfinite(v) ? std::clamp(v, 0.0, 1.0) : 0.0; };
  r.left = fix(r.left);
  r.right = fix(r.right);
  r.top = fix(r.top);
  r.bottom = fix(r.bottom);
  if (r.right < r.left) std::swap(r.left, r.right);
  if (r.bottom < r.top) std::swap(r.top, r.bottom);
  if (r.width() < minSize) {
    r.right = std::min(1.0, r.left + minSize);
    r.left = r.right - minSize;
  }
  if (r.height() < minSize) {
    r.bottom = std::min(1.0, r.top + minSize);
    r.top = r.bottom - minSize;
  }
  return r;
}

static std::string fmtDouble(double v) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.6f", v);
  return buf;
}

std::string serializeConfig(const AppConfig& c) {
  std::ostringstream o;
  o << "# Pad2Tab settings (UTF-8). Edit while Pad2Tab is closed.\n";
  o << "[Pad2Tab]\n";
  o << "version=" << c.version << "\n";
  o << "mode=" << (c.mode == Mode::Touch ? "touch" : "aim") << "\n";
  if (c.aimSet)
    o << "aim=" << fmtDouble(c.aim.left) << "," << fmtDouble(c.aim.top) << "," << fmtDouble(c.aim.right) << ","
      << fmtDouble(c.aim.bottom) << "\n";
  if (c.screen.valid()) {
    o << "screenMonitorPath=" << c.screen.monitorPath << "\n";
    o << "screenMonitorName=" << c.screen.monitorName << "\n";
    o << "screenRect=" << c.screen.rel.left << "," << c.screen.rel.top << "," << c.screen.rel.width << ","
      << c.screen.rel.height << "\n";
    o << "screenMonitorSize=" << c.screen.monitorWidth << "," << c.screen.monitorHeight << "\n";
  }
  o << "device=" << c.devicePath << "\n";
  o << "hotkeyMods=" << c.hotkeyMods << "\n";
  o << "hotkeyVk=" << c.hotkeyVk << "\n";
  o << "hitKey1=" << c.hitKeys[0] << "\n";
  o << "hitKey2=" << c.hitKeys[1] << "\n";
  o << "auxZone=" << (c.auxZone ? 1 : 0) << "\n";
  o << "aspectLock=" << (c.aspectLock ? 1 : 0) << "\n";
  o << "gestures=" << c.blockGestures << "\n";
  o << "gesturesWhenOn=" << c.gesturesWhenOn << "\n";
  o << "targetProcess=" << c.targetProcess << "\n";
  if (!c.language.empty()) o << "language=" << c.language << "\n";
  return o.str();
}

static std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
  return s.substr(a, b - a);
}

static bool parseUInt(const std::string& s, uint32_t& out) {
  if (s.empty()) return false;
  char* end = nullptr;
  const unsigned long v = std::strtoul(s.c_str(), &end, 10);
  if (!end || *end != '\0') return false;
  out = uint32_t(v);
  return true;
}

template <size_t N>
static bool parseList(const std::string& s, double (&out)[N]) {
  std::istringstream in(s);
  std::string part;
  size_t i = 0;
  while (std::getline(in, part, ',')) {
    if (i >= N) return false;
    part = trim(part);
    char* end = nullptr;
    const double v = std::strtod(part.c_str(), &end);
    // Also bounds every value well inside int32 (pixel values are converted).
    if (part.empty() || !end || *end != '\0' || !std::isfinite(v) || std::fabs(v) > 1e6) return false;
    out[i++] = v;
  }
  return i == N;
}

AppConfig parseConfig(const std::string& text) {
  AppConfig c;
  std::istringstream in(text);
  std::string line;
  bool first = true;
  int gestures = -1;
  while (std::getline(in, line)) {
    if (first && line.size() >= 3 && (unsigned char)line[0] == 0xEF && (unsigned char)line[1] == 0xBB &&
        (unsigned char)line[2] == 0xBF)
      line = line.substr(3);  // UTF-8 BOM
    first = false;
    line = trim(line);
    if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') continue;
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = trim(line.substr(0, eq));
    const std::string val = trim(line.substr(eq + 1));
    uint32_t u = 0;
    if (key == "version" && parseUInt(val, u)) {
      c.version = int(u);
    } else if (key == "mode") {
      c.mode = val == "touch" ? Mode::Touch : Mode::AimOnly;
    } else if (key == "aim") {
      double v[4];
      if (parseList(val, v)) {
        c.aim = sanitize(NormRect{v[0], v[1], v[2], v[3]}, 0.02);
        c.aimSet = true;
      }
    } else if (key == "screenMonitorPath") {
      c.screen.monitorPath = val;
    } else if (key == "screenMonitorName") {
      c.screen.monitorName = val;
    } else if (key == "screenRect") {
      double v[4];
      if (parseList(val, v) && v[2] >= 1 && v[3] >= 1)
        c.screen.rel = PixelRect{int32_t(v[0]), int32_t(v[1]), int32_t(v[2]), int32_t(v[3])};
    } else if (key == "screenMonitorSize") {
      double v[2];
      if (parseList(val, v) && v[0] >= 1 && v[1] >= 1) {
        c.screen.monitorWidth = int32_t(v[0]);
        c.screen.monitorHeight = int32_t(v[1]);
      }
    } else if (key == "device") {
      c.devicePath = val;
    } else if (key == "hotkeyMods" && parseUInt(val, u)) {
      c.hotkeyMods = u & 0xF;
    } else if (key == "hotkeyVk" && parseUInt(val, u)) {
      c.hotkeyVk = u & 0xFF;
    } else if (key == "hitKey2" && parseUInt(val, u)) {
      c.hitKeys[1] = u & 0xFF;  // 0 = only the first key
    } else if (key == "hitKey1" && parseUInt(val, u) && (u & 0xFF)) {
      c.hitKeys[0] = u & 0xFF;
    } else if (key == "auxZone" && parseUInt(val, u)) {
      c.auxZone = u != 0;
    } else if (key == "aspectLock" && parseUInt(val, u)) {
      c.aspectLock = u != 0;
    } else if (key == "gestures" && parseUInt(val, u)) {
      gestures = int(u & kGestureAll);
    } else if (key == "gesturesWhenOn" && parseUInt(val, u) && (u & kGestureAll)) {
      c.gesturesWhenOn = u & kGestureAll;
    } else if (key == "targetProcess") {
      c.targetProcess = val;
    } else if (key == "language" && (val == "zh" || val == "en")) {
      c.language = val;
    }
  }
  if (gestures >= 0) c.blockGestures = uint32_t(gestures);
  if (c.blockGestures) c.gesturesWhenOn = c.blockGestures;
  c.version = kConfigVersion;
  // A hand-edited file must not make taps press Win, Esc, a media or sleep key.
  const AppConfig defaults;
  if (validateHitKey(c.hitKeys[0], 0, 0) != HitKeyError::None) c.hitKeys[0] = defaults.hitKeys[0];
  if (c.hitKeys[1] != 0 && validateHitKey(c.hitKeys[1], 0, 0) != HitKeyError::None) c.hitKeys[1] = defaults.hitKeys[1];
  if (c.hitKeys[1] != 0 && c.hitKeys[0] == c.hitKeys[1]) c.hitKeys[0] = c.hitKeys[1] == 0x01 ? 0x5A : 0x01;
  return c;
}

}  // namespace p2t
