// The input thread: Raw Input from the touchpad -> frame assembly -> engine -> output.
// The UI never touches this state directly; it posts settings snapshots and reads status copies.
#pragma once
#include <windows.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/engine.h"
#include "core/frame_assembler.h"
#include "core/stats.h"
#include "platform/hid_touchpad.h"
#include "platform/hooks.h"
#include "platform/output.h"

namespace p2t {

struct RuntimeSettings {
  Mode mode = Mode::AimOnly;
  NormRect aim{};
  PixelRect screen{};  // absolute, physical pixels
  PixelRect virtualDesktop{};
  uint32_t hitKeys[2] = {0x5A, 0x58};
  bool auxZone = true;
  uint32_t blockedGestures = kGestureAll;  // GestureGroup bits: what the mouse hook filters
  std::vector<std::wstring> targets;  // lower-case exe names; empty = any app except Pad2Tab
  std::wstring devicePath;            // preferred touchpad; empty = first found
};

struct ServiceStatus {
  bool devicePresent = false;
  TouchpadInfo device{};  // preparsed omitted
  bool enabled = false, paused = false, foregroundOk = false, allowed = false;
  Mode mode = Mode::AimOnly;
  std::wstring foregroundExe;
  std::wstring lastError;
  uint64_t frames = 0, droppedFrames = 0, outputFailures = 0;
  bool mouseHook = false, keyboardHook = false;
  uint64_t suppressedMouse = 0;
};

struct LiveView {
  ContactView contacts[Engine::kMaxTracks];
  size_t count = 0;
  bool hasPoint = false;
  PixelPoint point{};  // last cursor position sent
  uint64_t frames = 0;
};

class InputService {
 public:
  InputService();
  ~InputService();

  // notifyMsg is posted to uiWnd whenever ServiceStatus changes.
  bool start(HWND uiWnd, UINT notifyMsg);
  void stop();

  void applySettings(const RuntimeSettings& s);
  void setEnabled(bool on);
  void setPaused(bool on);  // editing in the panel
  // Release everything (display change, sleep). forget: also drop the tracked fingers (sleep:
  // contact ids start over after resume).
  void resetOutputs(bool forget);

  ServiceStatus status() const;
  void live(LiveView& out) const;

  // Crash path (any thread, lock-free): release every hit key Pad2Tab still holds down.
  void emergencyRelease() { executor_.emergencyRelease(); }

  SampleRing latencyMove;  // raw input received -> SendInput returned, frames that only move
  SampleRing latencyHit;   // same, frames with a key press
  SampleRing reportGap;   // time between consecutive complete frames
  HookService& hooks() { return hooks_; }

 private:
  static LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l);
  static void CALLBACK winEventProc(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);
  void threadMain();
  LRESULT handle(UINT m, WPARAM w, LPARAM l);
  void onRawInput(HRAWINPUT h);
  void onFrame(const Frame& f, int64_t t0);
  void onDeviceChange(WPARAM w, HANDLE device);
  void selectDevice();
  void evaluateForeground(HWND fg);
  void updateAllowed();
  void installSettings(RuntimeSettings* s);
  EngineConfig engineConfig() const;
  bool keysUsed() const;  // Pad2Tab presses hit keys in the current configuration
  void runBatch(OutputBatch& b, int64_t t0, bool measure);
  void publishStatus();
  void setError(const std::wstring& e);

  // --- input-thread state ---
  HWND hwnd_ = nullptr;
  HWINEVENTHOOK fgHook_ = nullptr;
  RuntimeSettings settings_{};
  TouchpadInfo device_{};
  bool devicePresent_ = false;
  FrameAssembler assembler_;
  Engine engine_;
  OutputExecutor executor_;
  OutputBatch batch_{};
  Frame frame_{};
  ParsedReport report_{};
  std::vector<uint8_t> rawBuf_;
  bool enabled_ = false, paused_ = false, fgOk_ = false, allowed_ = false;
  std::wstring fgExe_;
  DWORD fgPid_ = 0;
  HWND fgHwnd_ = nullptr;
  int64_t lastFrameQpc_ = 0;
  uint64_t frames_ = 0, outputFailures_ = 0;
  std::atomic<uint64_t> framesSeen_{0}, droppedSeen_{0};  // mirrors for status() between publishes
  std::wstring lastError_;

  // --- cross-thread ---
  HookService hooks_;
  std::thread thread_;
  std::atomic<HWND> threadHwnd_{nullptr};
  HANDLE ready_ = nullptr;
  HWND uiWnd_ = nullptr;
  UINT notifyMsg_ = 0;
  mutable std::mutex statusLock_;
  ServiceStatus status_{};
  mutable std::mutex liveLock_;
  LiveView live_{};
};

}  // namespace p2t
