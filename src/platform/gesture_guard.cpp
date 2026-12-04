#include "platform/gesture_guard.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>

#include "core/i18n.h"
#include "platform/config_store.h"
#include "platform/shell_settings.h"
#include "platform/touchpad_settings.h"
#include "platform/win_util.h"

namespace p2t {

namespace {

constexpr const wchar_t* kKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\PrecisionTouchPad";

// The SPI bits of the selected groups: taps (tap to click, tap and drag, two-finger right click),
// scrolling (two-finger scroll, pinch zoom).
UINT spiBits(uint32_t groups) {
  UINT b = 0;
  if (groups & kGestureTaps) b |= tpbits::kTap | tpbits::kTapAndDrag | tpbits::kTwoFingerTap;
  if (groups & kGestureScroll) b |= tpbits::kPan | tpbits::kZoom;
  return b;
}

// Whether registry value i (GestureGuard::kRegNames order) belongs to the selected groups.
bool regSelected(int i, uint32_t groups) {
  return (groups & (i % 2 == 0 ? kGestureThreeFinger : kGestureFourFinger)) != 0;
}
// Explorer cache id of ThreeFingerTapEnabled: Windows 11 22H2+ (measured on 26300), 21H2, Windows 10.
constexpr int kKnownBases[] = {0x0F, 0x0E, 0x09};
constexpr int kScanFirst = 0x05, kScanLast = 0x24;

bool readDword(const wchar_t* name, DWORD& out) {
  DWORD size = sizeof(out);
  return RegGetValueW(HKEY_CURRENT_USER, kKey, name, RRF_RT_REG_DWORD, nullptr, &out, &size) == ERROR_SUCCESS;
}

bool shellMatches(ShellSettingsCache& c, int base, const DWORD want[GestureGuard::kRegValues]) {
  for (int k = 0; k < GestureGuard::kRegValues; ++k) {
    DWORD v = 0;
    if (FAILED(c.get(base + k, v)) || v != want[k]) return false;
  }
  return true;
}

// The four gesture settings sit at consecutive cache ids whose position shifts between Windows
// versions: find them by their current values, trying the known positions first.
int findShellBase(ShellSettingsCache& c, const DWORD want[GestureGuard::kRegValues]) {
  for (int b : kKnownBases)
    if (shellMatches(c, b, want)) return b;
  for (int b = kScanFirst; b <= kScanLast; ++b)
    if (shellMatches(c, b, want)) return b;
  return -1;
}

void notifyShell(ShellSettingsCache& c, int base) {
  for (int k = 0; k < GestureGuard::kRegValues; ++k) c.changed(base + k);
}

// Puts back the user's values, but only where the value is still the 0 that engage() wrote.
void restoreRegistry(const GestureGuard::Saved& s) {
  for (int i = 0; i < GestureGuard::kRegValues; ++i) {
    if (!regSelected(i, s.groups)) continue;  // never touched
    const wchar_t* name = GestureGuard::kRegNames[i];
    DWORD cur = 0;
    if (!readDword(name, cur) || cur != 0) continue;  // changed since: the user's choice now
    if (!s.present[i])
      RegDeleteKeyValueW(HKEY_CURRENT_USER, kKey, name);
    else if (s.value[i] != 0)
      RegSetKeyValueW(HKEY_CURRENT_USER, kKey, name, REG_DWORD, &s.value[i], sizeof(DWORD));
  }
}

void writeRegistry(const GestureGuard::Saved& s) {
  for (int i = 0; i < GestureGuard::kRegValues; ++i) {
    const wchar_t* name = GestureGuard::kRegNames[i];
    DWORD cur = 0;
    const bool has = readDword(name, cur);
    if (s.present[i]) {
      if (!has || cur != s.value[i]) RegSetKeyValueW(HKEY_CURRENT_USER, kKey, name, REG_DWORD, &s.value[i], sizeof(DWORD));
    } else if (has) {
      RegDeleteKeyValueW(HKEY_CURRENT_USER, kKey, name);
    }
  }
}

}  // namespace

const wchar_t* const GestureGuard::kRegNames[kRegValues] = {L"ThreeFingerTapEnabled", L"FourFingerTapEnabled",
                                                            L"ThreeFingerSlideEnabled", L"FourFingerSlideEnabled"};
// Search, notification centre, switch apps, switch desktops.
const DWORD GestureGuard::kRegDefaults[kRegValues] = {1, 2, 1, 2};

std::wstring gestureBackupPath() {
  const std::wstring cfg = configPath();
  return cfg.substr(0, cfg.find_last_of(L'\\')) + L"\\gestures-backup.ini";
}

void GestureGuard::readCurrent(Saved& s) {
  s = Saved{};
  TouchpadParamsRaw p;
  if (getTouchpadParams(p)) {
    s.spi = true;
    s.userBits = p.userBits;
  }
  for (int i = 0; i < kRegValues; ++i) s.present[i] = readDword(kRegNames[i], s.value[i]);
}

bool GestureGuard::readShell(int base, DWORD out[kRegValues]) {
  if (base < 0) return false;
  ShellSettingsCache c;
  if (FAILED(c.open())) return false;
  for (int k = 0; k < kRegValues; ++k)
    if (FAILED(c.get(base + k, out[k]))) return false;
  return true;
}

std::wstring GestureGuard::describe(const Saved& s) {
  using namespace tpbits;
  wchar_t buf[400];
  if (s.spi)
    swprintf(buf, 400, L"tap %d, tap-drag %d, two-finger tap %d, two-finger scroll %d, pinch zoom %d",
             !!(s.userBits & kTap), !!(s.userBits & kTapAndDrag), !!(s.userBits & kTwoFingerTap),
             !!(s.userBits & kPan), !!(s.userBits & kZoom));
  else
    swprintf(buf, 400, L"touchpad parameters unavailable");
  std::wstring out = buf;
  for (int i = 0; i < kRegValues; ++i) {
    out += L"\n";
    out += kRegNames[i];
    out += s.present[i] ? L" = " + std::to_wstring(s.value[i])
                        : L" (not set: Windows default " + std::to_wstring(kRegDefaults[i]) + L")";
  }
  return out;
}

bool GestureGuard::writeBackup(const Saved& s, std::wstring& error) const {
  std::string text = "# Pad2Tab: the user's touchpad gesture settings while Pad2Tab has them switched off.\n";
  text += "# Restored and deleted automatically. Do not edit.\n";
  text += s.spi ? "spi=" + std::to_string(s.userBits) + "\n" : "spi=-\n";
  for (int i = 0; i < kRegValues; ++i)
    text += win::narrow(kRegNames[i]) + "=" + (s.present[i] ? std::to_string(s.value[i]) : std::string("-")) + "\n";
  text += "shellBase=" + (s.shellBase >= 0 ? std::to_string(s.shellBase) : std::string("-")) + "\n";
  text += "groups=" + std::to_string(s.groups) + "\n";

  const std::wstring dir = path_.substr(0, path_.find_last_of(L'\\'));
  CreateDirectoryW(dir.c_str(), nullptr);
  const std::wstring tmp = path_ + L".tmp";
  HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f == INVALID_HANDLE_VALUE) {
    error = tr(L"无法写入手势备份：", L"Cannot write the gesture backup: ") + win::errorText(GetLastError());
    return false;
  }
  DWORD written = 0;
  const bool ok = WriteFile(f, text.data(), DWORD(text.size()), &written, nullptr) && written == text.size() &&
                  FlushFileBuffers(f);
  const DWORD err = GetLastError();
  CloseHandle(f);
  if (!ok || !MoveFileExW(tmp.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    error = tr(L"无法写入手势备份：", L"Cannot write the gesture backup: ") + win::errorText(ok ? GetLastError() : err);
    DeleteFileW(tmp.c_str());
    return false;
  }
  return true;
}

bool GestureGuard::readBackup(const std::wstring& path, Saved& s) {
  s = Saved{};
  HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  char buf[2048];
  DWORD read = 0;
  if (!ReadFile(f, buf, sizeof(buf) - 1, &read, nullptr)) read = 0;
  CloseHandle(f);
  buf[read] = 0;
  bool any = false;
  for (char* line = buf; line && *line;) {
    char* next = std::strchr(line, '\n');
    if (next) *next++ = 0;
    char* eq = std::strchr(line, '=');
    if (eq && line[0] != '#') {
      *eq = 0;
      const std::string key = line, val = eq + 1;
      const bool set = !val.empty() && val[0] != '-' && val[0] != '\r';
      const DWORD v = set ? DWORD(std::strtoul(val.c_str(), nullptr, 10)) : 0;
      if (key == "spi") {
        s.spi = set;
        s.userBits = v;
        any = true;
      } else if (key == "shellBase") {
        s.shellBase = set ? int(v) : -1;
      } else if (key == "groups" && set) {
        s.groups = v & kGestureAll;  // a backup without this line covers all groups
      }
      for (int i = 0; i < kRegValues; ++i)
        if (key == win::narrow(kRegNames[i])) {
          s.present[i] = set;
          s.value[i] = v;
        }
    }
    line = next;
  }
  return any;
}

void GestureGuard::restore(const Saved& s) {
  if (s.spi) {
    TouchpadParamsRaw p;
    if (getTouchpadParams(p)) {
      // engage() only switches settings off, so restoring only switches the user's ones back on.
      const UINT bits = p.userBits | (s.userBits & spiBits(s.groups));
      if (bits != p.userBits) {
        p.userBits = bits;
        setTouchpadParams(p);
      }
    }
  }
  if (s.shellBase < 0) return;  // the registry part was never applied
  restoreRegistry(s);
  ShellSettingsCache c;
  if (SUCCEEDED(c.open())) notifyShell(c, s.shellBase);
  // Without Explorer (restarting) there is nothing to tell: it reads the registry when it starts.
}

bool GestureGuard::recover() {
  return !engaged_ && recoverBackup(path_);
}

bool GestureGuard::recoverBackup(const std::wstring& path) {
  if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
  Saved s;
  const bool ok = readBackup(path, s);
  if (ok) restore(s);
  DeleteFileW(path.c_str());
  return ok;
}

bool GestureGuard::engage(uint32_t groups, std::wstring& error) {
  error.clear();
  if (engaged_ || engaging_) return engaged_;
  groups &= kGestureAll;
  if (!groups) return false;
  // The calls into Explorer below may dispatch messages on this thread, and a handler there (end
  // of session, window destroyed) may call release() before this returns. release() then undoes
  // whatever is already changed and sets cancelled_; this stops before changing anything more.
  struct Busy {
    bool& flag;
    explicit Busy(bool& f) : flag(f) { flag = true; }
    ~Busy() { flag = false; }
  } busy(engaging_);
  cancelled_ = false;
  readCurrent(saved_);
  saved_.groups = groups;
  const bool regWanted = (groups & (kGestureThreeFinger | kGestureFourFinger)) != 0;

  // Locate the gestures in Explorer's cache before changing anything: without a confirmed
  // position Explorer could not be told to apply the change, nor later to undo it.
  ShellSettingsCache shell;
  if (regWanted && SUCCEEDED(shell.open())) {
    DWORD want[kRegValues];
    for (int i = 0; i < kRegValues; ++i) want[i] = saved_.effective(i);
    saved_.shellBase = findShellBase(shell, want);
  }
  if (cancelled_) return false;
  if (!writeBackup(saved_, error)) return false;
  engaged_ = true;

  if (saved_.spi && (saved_.userBits & spiBits(groups))) {
    TouchpadParamsRaw p;
    DWORD err = 0;
    bool ok = getTouchpadParams(p, &err);
    if (ok) {
      p.userBits &= ~spiBits(groups);
      ok = setTouchpadParams(p, &err);
    }
    if (!ok) error = tr(L"无法关闭轻点或双指滚动/缩放：", L"Cannot turn off taps or two-finger scroll/zoom: ") + win::errorText(err);
  }

  if (!regWanted) return true;
  if (saved_.shellBase < 0) {
    if (error.empty())
      error = tr(L"无法即时关闭三指/四指手势，可以在系统设置的触摸板手势里设为“无”",
                 L"Cannot turn off three- and four-finger gestures. Set them to Nothing in Settings > Touchpad");
    return true;
  }
  Saved off = saved_;
  for (int i = 0; i < kRegValues; ++i)
    if (regSelected(i, groups)) {
      off.present[i] = true;
      off.value[i] = 0;
    }
  writeRegistry(off);
  notifyShell(shell, saved_.shellBase);
  if (cancelled_) return false;  // already restored by release()
  DWORD now[kRegValues];
  bool applied = true;
  for (int k = 0; k < kRegValues; ++k)
    if (regSelected(k, groups)) applied = applied && SUCCEEDED(shell.get(saved_.shellBase + k, now[k])) && now[k] == 0;
  if (!applied && error.empty())
    error = tr(L"三指/四指手势没有即时关闭，可以在系统设置的触摸板手势里设为“无”",
               L"Three- and four-finger gestures did not turn off. Set them to Nothing in Settings > Touchpad");
  return true;
}

void GestureGuard::release() {
  if (engaging_) cancelled_ = true;
  if (!engaged_) return;
  restore(saved_);
  DeleteFileW(path_.c_str());
  engaged_ = false;
}

}  // namespace p2t
