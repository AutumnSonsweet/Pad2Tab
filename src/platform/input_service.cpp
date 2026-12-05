#include "platform/input_service.h"

#include <algorithm>
#include <cstddef>

#include "core/hotkey_rules.h"
#include "core/i18n.h"
#include "platform/win_util.h"

namespace p2t {

namespace {
constexpr UINT kMsgSettings = WM_APP + 10;
constexpr UINT kMsgEnable = WM_APP + 11;
constexpr UINT kMsgPause = WM_APP + 12;
constexpr UINT kMsgReset = WM_APP + 13;
constexpr UINT kMsgQuit = WM_APP + 14;
constexpr UINT kMsgKeyPress = WM_APP + 15;  // from the keyboard hook (touch mode)
InputService* g_service = nullptr;

uint32_t toTenthUs(int64_t ticks) {
  const double v = win::qpcToUs(ticks) * 10.0;
  return v < 0 ? 0 : (v > 4.0e9 ? 4000000000u : uint32_t(v));
}
}  // namespace

InputService::InputService() : executor_(&hooks_) {
  rawBuf_.resize(4096);
}

InputService::~InputService() {
  stop();
}

bool InputService::start(HWND uiWnd, UINT notifyMsg) {
  uiWnd_ = uiWnd;
  notifyMsg_ = notifyMsg;
  g_service = this;
  hooks_.start();
  ready_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  thread_ = std::thread([this] { threadMain(); });
  WaitForSingleObject(ready_, 5000);
  CloseHandle(ready_);
  ready_ = nullptr;
  return threadHwnd_.load() != nullptr;
}

void InputService::stop() {
  HWND h = threadHwnd_.load();
  if (h) PostMessageW(h, kMsgQuit, 0, 0);
  if (thread_.joinable()) thread_.join();
  threadHwnd_ = nullptr;
  hooks_.stop();
  g_service = nullptr;
}

void InputService::applySettings(const RuntimeSettings& s) {
  HWND h = threadHwnd_.load();
  if (!h) return;
  auto* copy = new RuntimeSettings(s);
  if (!PostMessageW(h, kMsgSettings, 0, reinterpret_cast<LPARAM>(copy))) delete copy;
}

void InputService::setEnabled(bool on) {
  if (HWND h = threadHwnd_.load()) PostMessageW(h, kMsgEnable, on ? 1 : 0, 0);
}

void InputService::setPaused(bool on) {
  if (HWND h = threadHwnd_.load()) PostMessageW(h, kMsgPause, on ? 1 : 0, 0);
}

void InputService::resetOutputs(bool forget) {
  if (HWND h = threadHwnd_.load()) PostMessageW(h, kMsgReset, forget ? 1 : 0, 0);
}

ServiceStatus InputService::status() const {
  std::lock_guard<std::mutex> g(statusLock_);
  ServiceStatus s = status_;
  s.mouseHook = hooks_.mouseHookInstalled();
  s.keyboardHook = hooks_.keyboardHookInstalled();
  s.suppressedMouse = hooks_.suppressedCount();
  s.frames = framesSeen_.load(std::memory_order_relaxed);
  s.droppedFrames = droppedSeen_.load(std::memory_order_relaxed);
  return s;
}

void InputService::live(LiveView& out) const {
  std::lock_guard<std::mutex> g(liveLock_);
  out = live_;
}

// ---------------------------------------------------------------------------------------------
// Input thread

void InputService::threadMain() {
  win::makeInputThread();
  WNDCLASSW wc{};
  wc.lpfnWndProc = wndProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"Pad2TabInputSink";
  RegisterClassW(&wc);
  hwnd_ = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
  if (!hwnd_) {
    SetEvent(ready_);
    return;
  }
  SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

  RAWINPUTDEVICE rid{};
  rid.usUsagePage = 0x0D;
  rid.usUsage = 0x05;
  rid.dwFlags = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY;
  rid.hwndTarget = hwnd_;
  if (!RegisterRawInputDevices(&rid, 1, sizeof(rid)))
    setError(tr(L"注册触控板 Raw Input 失败：", L"Cannot register for touchpad Raw Input: ") + win::errorText(GetLastError()));

  fgHook_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, winEventProc, 0, 0,
                            WINEVENT_OUTOFCONTEXT);
  selectDevice();
  evaluateForeground(GetForegroundWindow());
  publishStatus();
  threadHwnd_ = hwnd_;
  SetEvent(ready_);

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);

  // Anything handled after kMsgQuit could not output (enabled_ is false), but release once more
  // so nothing can stay held after exit.
  batch_.clear();
  engine_.releaseAll(batch_);
  runBatch(batch_, win::qpcNow(), false);
  if (fgHook_) UnhookWinEvent(fgHook_);
  rid.dwFlags = RIDEV_REMOVE;
  rid.hwndTarget = nullptr;
  RegisterRawInputDevices(&rid, 1, sizeof(rid));
  DestroyWindow(hwnd_);
  hwnd_ = nullptr;
}

LRESULT CALLBACK InputService::wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  auto* self = reinterpret_cast<InputService*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  if (self) return self->handle(m, w, l);
  return DefWindowProcW(h, m, w, l);
}

void CALLBACK InputService::winEventProc(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG, LONG, DWORD, DWORD) {
  if (event == EVENT_SYSTEM_FOREGROUND && g_service) g_service->evaluateForeground(hwnd);
}

LRESULT InputService::handle(UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_INPUT:
      onRawInput(reinterpret_cast<HRAWINPUT>(l));
      return DefWindowProcW(hwnd_, m, w, l);  // lets the system free the input buffer
    case WM_INPUT_DEVICE_CHANGE:
      onDeviceChange(w, reinterpret_cast<HANDLE>(l));
      return 0;
    case kMsgSettings:
      installSettings(reinterpret_cast<RuntimeSettings*>(l));
      return 0;
    case kMsgEnable:
      enabled_ = w != 0;
      lastError_.clear();
      updateAllowed();
      publishStatus();
      return 0;
    case kMsgPause:
      paused_ = w != 0;
      updateAllowed();
      publishStatus();
      return 0;
    case kMsgReset:
      // Display change or suspend: release held keys. After suspend (w = 1) also forget every
      // finger, since contact ids start over after resume.
      batch_.clear();
      engine_.releaseAll(batch_);
      runBatch(batch_, win::qpcNow(), false);
      if (w) {
        engine_.reset();
        assembler_.reset();
      }
      return 0;
    case kMsgKeyPress:
      // The left hand hit on the keyboard: the aim finger gives back its key, as on an aux tap.
      if (allowed_) {
        batch_.clear();
        engine_.handBack(batch_);
        runBatch(batch_, win::qpcNow(), false);
      }
      return 0;
    case kMsgQuit:
      enabled_ = false;
      updateAllowed();  // releases everything and stops the mouse filter
      batch_.clear();
      engine_.releaseAll(batch_);
      runBatch(batch_, win::qpcNow(), false);
      hooks_.setInstalled(false, false);
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd_, m, w, l);
}

void InputService::onRawInput(HRAWINPUT h) {
  const int64_t t0 = win::qpcNow();
  UINT size = UINT(rawBuf_.size());
  if (GetRawInputData(h, RID_INPUT, rawBuf_.data(), &size, sizeof(RAWINPUTHEADER)) == UINT(-1)) {
    UINT need = 0;
    GetRawInputData(h, RID_INPUT, nullptr, &need, sizeof(RAWINPUTHEADER));
    if (need <= rawBuf_.size()) return;
    rawBuf_.resize(need);  // rare, one-time growth
    size = need;
    if (GetRawInputData(h, RID_INPUT, rawBuf_.data(), &size, sizeof(RAWINPUTHEADER)) == UINT(-1)) return;
  }
  const auto* ri = reinterpret_cast<const RAWINPUT*>(rawBuf_.data());
  if (size < sizeof(RAWINPUTHEADER) + offsetof(RAWHID, bRawData)) return;
  if (ri->header.dwType != RIM_TYPEHID || !devicePresent_ || ri->header.hDevice != device_.handle) return;
  const RAWHID& hid = ri->data.hid;
  // Never trust the counts beyond the bytes actually delivered.
  const size_t avail = size - sizeof(RAWINPUTHEADER) - offsetof(RAWHID, bRawData);
  if (hid.dwSizeHid == 0 || size_t(hid.dwCount) * hid.dwSizeHid > avail) return;
  // One message may carry several reports; a frame may also span several messages.
  for (DWORD i = 0; i < hid.dwCount; ++i) {
    const uint8_t* rep = hid.bRawData + size_t(i) * hid.dwSizeHid;
    if (!parseTouchReport(device_, rep, hid.dwSizeHid, report_)) continue;
    if (assembler_.feed(report_, frame_)) onFrame(frame_, t0);
  }
}

void InputService::onFrame(const Frame& f, int64_t t0) {
  ++frames_;
  framesSeen_.store(frames_, std::memory_order_relaxed);
  droppedSeen_.store(assembler_.droppedFrames(), std::memory_order_relaxed);
  if (lastFrameQpc_) reportGap.add(toTenthUs(t0 - lastFrameQpc_));
  lastFrameQpc_ = t0;

  // The foreground event is not raised when the foreground window disappears; re-check cheaply.
  if (HWND fg = GetForegroundWindow(); fg != fgHwnd_) evaluateForeground(fg);

  batch_.clear();
  engine_.process(f, allowed_, batch_, hooks_.physicalMask());
  hooks_.noteFingers(engine_.pointerFingers());
  runBatch(batch_, t0, true);

  // Preview data for the panel; never wait for the UI.
  std::unique_lock<std::mutex> g(liveLock_, std::try_to_lock);
  if (g.owns_lock()) {
    live_.count = engine_.snapshot(live_.contacts, Engine::kMaxTracks);
    live_.frames = frames_;
    live_.hasPoint = engine_.cursor(live_.point);
  }
}

void InputService::runBatch(OutputBatch& b, int64_t t0, bool measure) {
  if (b.empty() && !executor_.pendingReleases()) return;
  const OutputResult r = executor_.execute(b);
  if (measure && r.anyOutput) (r.keyPressed ? latencyHit : latencyMove).add(toTenthUs(win::qpcNow() - t0));
  if (r.error) {
    ++outputFailures_;
    setError(tr(L"SendInput 失败：", L"SendInput failed: ") + win::errorText(r.error) +
             (r.error == ERROR_ACCESS_DENIED ? tr(L"（目标程序可能以管理员权限运行）", L" (the target app may be running as administrator)") : L""));
  }
}

bool InputService::keysUsed() const {
  return settings_.mode == Mode::Touch || engineConfig().mapper.auxZone;
}

EngineConfig InputService::engineConfig() const {
  return EngineConfig{settings_.mode, makeMapper(device_.range, settings_.aim, settings_.screen, settings_.auxZone),
                      settings_.hitKeys[1] ? 2 : 1};
}

void InputService::installSettings(RuntimeSettings* s) {
  const bool deviceChanged = _wcsicmp(s->devicePath.c_str(), settings_.devicePath.c_str()) != 0;
  settings_ = std::move(*s);
  delete s;
  if (deviceChanged) {
    selectDevice();  // also reconfigures the engine
  } else {
    batch_.clear();
    engine_.configure(engineConfig(), batch_);
    runBatch(batch_, win::qpcNow(), false);  // releases with the previous keys
  }
  executor_.setVirtualDesktop(settings_.virtualDesktop);
  executor_.setHitKeys(settings_.hitKeys[0], settings_.hitKeys[1]);
  // Mouse-button hit keys need no keyboard merge (and physical clicks are filtered while touching,
  // unless the player keeps the touchpad's own clicks).
  const bool keys = keysUsed();
  auto kb = [&](uint32_t vk) { return keys && !isMouseButtonVk(vk) ? vk : 0u; };
  hooks_.setHitKeys(kb(settings_.hitKeys[0]), kb(settings_.hitKeys[1]));
  // Only a touch-mode aim finger holds a key it can give back.
  hooks_.setPressTarget(settings_.mode == Mode::Touch ? hwnd_ : nullptr, kMsgKeyPress);
  // Touch mode clicks by itself: the touchpad's own clicks would come on top, so they stay filtered.
  hooks_.setBlockedGroups(settings_.blockedGestures | (settings_.mode == Mode::Touch ? kGestureTaps : 0u));
  hooks_.setInstalled(allowed_, allowed_ && keys);
  evaluateForeground(GetForegroundWindow());
  publishStatus();
}

void InputService::selectDevice() {
  std::vector<TouchpadInfo> list = enumerateTouchpads();
  const TouchpadInfo* pick = nullptr;
  for (const auto& d : list)
    if (!settings_.devicePath.empty() && _wcsicmp(d.path.c_str(), settings_.devicePath.c_str()) == 0) pick = &d;
  if (!pick && !list.empty()) pick = &list.front();

  batch_.clear();
  engine_.releaseAll(batch_);
  runBatch(batch_, win::qpcNow(), false);
  engine_.reset();  // contact ids of another (or re-attached) device mean nothing to old tracks
  assembler_.reset();
  if (pick) {
    device_ = *pick;
    devicePresent_ = true;
  } else {
    device_ = TouchpadInfo{};
    devicePresent_ = false;
  }
  batch_.clear();
  engine_.configure(engineConfig(), batch_);
  runBatch(batch_, win::qpcNow(), false);
  updateAllowed();
  publishStatus();
}

void InputService::onDeviceChange(WPARAM w, HANDLE device) {
  if (w == GIDC_REMOVAL) {
    if (devicePresent_ && device == device_.handle) selectDevice();
  } else if (w == GIDC_ARRIVAL) {
    if (!devicePresent_) {
      selectDevice();
    } else if (!settings_.devicePath.empty() &&
               _wcsicmp(device_.path.c_str(), settings_.devicePath.c_str()) != 0) {
      selectDevice();  // the preferred touchpad came back
    }
  }
}

void InputService::evaluateForeground(HWND fg) {
  fgHwnd_ = fg;
  DWORD pid = 0;
  if (fg) GetWindowThreadProcessId(fg, &pid);
  if (pid != fgPid_) {
    fgPid_ = pid;
    fgExe_ = pid == 0 ? L"" : (pid == GetCurrentProcessId() ? L"pad2tab.exe" : win::processImageName(pid));
  }
  bool ok = false;
  if (pid != 0 && pid != GetCurrentProcessId()) {
    ok = settings_.targets.empty() ||
         std::find(settings_.targets.begin(), settings_.targets.end(), fgExe_) != settings_.targets.end();
  }
  const bool changed = ok != fgOk_;
  fgOk_ = ok;
  updateAllowed();
  // A release refused while the workstation was locked or an elevated window was in front.
  if (executor_.pendingReleases()) {
    batch_.clear();
    runBatch(batch_, win::qpcNow(), false);
  }
  if (changed) publishStatus();
}

void InputService::updateAllowed() {
  const bool a = enabled_ && !paused_ && devicePresent_ && fgOk_;
  if (a == allowed_) return;
  allowed_ = a;
  if (!a) {
    batch_.clear();
    engine_.releaseAll(batch_);
    runBatch(batch_, win::qpcNow(), false);
  }
  // The low-level hooks sit in the path of every mouse and keyboard event in the system: install
  // them only while output runs (target in front), not merely while enabled.
  hooks_.setInstalled(a, a && keysUsed());
  hooks_.setSuppress(a);
  publishStatus();
}

void InputService::setError(const std::wstring& e) {
  if (e == lastError_) return;
  lastError_ = e;
  publishStatus();
}

void InputService::publishStatus() {
  {
    std::lock_guard<std::mutex> g(statusLock_);
    status_.devicePresent = devicePresent_;
    status_.device = device_;
    status_.device.preparsed.clear();
    status_.enabled = enabled_;
    status_.paused = paused_;
    status_.foregroundOk = fgOk_;
    status_.allowed = allowed_;
    status_.mode = settings_.mode;
    status_.foregroundExe = fgExe_;
    status_.lastError = lastError_;
    status_.frames = frames_;
    status_.droppedFrames = assembler_.droppedFrames();
    status_.outputFailures = outputFailures_;
  }
  if (uiWnd_) PostMessageW(uiWnd_, notifyMsg_, 0, 0);
}

}  // namespace p2t
