// Explorer keeps its own cache of some user settings, including the three-/four-finger touchpad
// gestures, so writing their registry values alone has no effect until Explorer restarts. The
// Settings app tells Explorer to reload a setting through IImmersiveSettingsCache, an undocumented
// interface of the immersive shell (CLSID_ImmersiveShell -> IServiceProvider::QueryService). It has
// been stable since Windows 10 1511, but the setting ids are an internal enum that shifts between
// Windows versions, so callers verify ids with get() before relying on them.
// COM must be initialised on the calling thread.
#pragma once
#include <windows.h>

namespace p2t {

class ShellSettingsCache {
 public:
  ShellSettingsCache() = default;
  ~ShellSettingsCache() { close(); }
  ShellSettingsCache(const ShellSettingsCache&) = delete;
  ShellSettingsCache& operator=(const ShellSettingsCache&) = delete;

  HRESULT open();  // S_OK if the interface is available (Explorer running)
  void close();
  bool isOpen() const { return cache_ != nullptr; }
  HRESULT get(int id, DWORD& value);  // the value Explorer currently uses
  HRESULT changed(int id);            // make Explorer re-read setting `id` from the registry

 private:
  struct Iface;
  Iface* cache_ = nullptr;
};

}  // namespace p2t
