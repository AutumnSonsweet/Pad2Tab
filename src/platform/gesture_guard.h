// Switches off the Windows touchpad gestures that fight the game while output is active, and puts
// the user's settings back afterwards. Works per GestureGroup (core/types.h):
//  - tap to click, tap and drag, two-finger tap, two-finger scroll and pinch zoom through
//    SPI_SETTOUCHPADPARAMETERS (Windows 11 24H2+), for the session only;
//  - three- and four-finger taps and swipes through their PrecisionTouchPad values under HKCU.
//    Explorer caches those, so it is told to re-read them through IImmersiveSettingsCache (see
//    shell_settings.h), and the cache is read back to confirm. If the cache ids cannot be found,
//    the registry is left alone and engage() reports it.
// The user's values are written to a backup file before anything changes, so recover() undoes a
// crash: at the next start, or from the crash handler (recoverBackup). Only the settings listed
// here are touched, and a value is only put back while it still has the value engage() gave it:
// a setting the user changed in the meantime is left alone. Call on a thread with COM initialised.
#pragma once
#include <windows.h>

#include <string>

#include "core/types.h"

namespace p2t {

std::wstring gestureBackupPath();  // %APPDATA%\Pad2Tab\gestures-backup.ini

class GestureGuard {
 public:
  // In the order of Explorer's settings-cache ids (consecutive). 0 = "Nothing" for each.
  static constexpr int kRegValues = 4;
  static const wchar_t* const kRegNames[kRegValues];
  static const DWORD kRegDefaults[kRegValues];  // Windows' value when the registry has none

  struct Saved {
    bool spi = false;  // userBits holds the user's SPI settings
    UINT userBits = 0;
    bool present[kRegValues]{};
    DWORD value[kRegValues]{};
    int shellBase = -1;  // Explorer cache id of kRegNames[0], -1 = registry part not applied
    uint32_t groups = kGestureAll;  // the GestureGroup bits engage() switched off
    DWORD effective(int i) const { return present[i] ? value[i] : kRegDefaults[i]; }
  };

  explicit GestureGuard(std::wstring backupPath) : path_(std::move(backupPath)) {}
  ~GestureGuard() { release(); }
  GestureGuard(const GestureGuard&) = delete;
  GestureGuard& operator=(const GestureGuard&) = delete;

  // Restore and delete a backup left behind by a crash. Call once at startup, before engage().
  // Returns true if settings were restored.
  bool recover();
  // The same from any thread, without an instance (crash handler). COM must be initialised.
  static bool recoverBackup(const std::wstring& path);
  // Switch the gestures of `groups` off. No-op while engaged. Returns false (and changes nothing)
  // if `groups` is empty or the backup cannot be written; `error` also reports parts that could
  // not be switched off. A release() from a message handler that runs during engage() wins:
  // engage() returns false.
  bool engage(uint32_t groups, std::wstring& error);
  void release();  // no-op while not engaged
  bool engaged() const { return engaged_; }
  uint32_t engagedGroups() const { return engaged_ ? saved_.groups : 0; }
  int shellBase() const { return saved_.shellBase; }

  static void readCurrent(Saved& s);
  static std::wstring describe(const Saved& s);
  // What Explorer currently uses for the four gestures (false if unavailable or ids unknown).
  static bool readShell(int base, DWORD out[kRegValues]);

 private:
  bool writeBackup(const Saved& s, std::wstring& error) const;
  static bool readBackup(const std::wstring& path, Saved& s);
  static void restore(const Saved& s);

  std::wstring path_;
  bool engaged_ = false;
  bool engaging_ = false;
  bool cancelled_ = false;  // release() was called while engage() was running
  Saved saved_{};
};

}  // namespace p2t
