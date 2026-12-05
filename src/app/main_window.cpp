#include "app/main_window.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <imm.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <wincodec.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cwchar>

#include "app/logo.h"
#include "core/hotkey_rules.h"
#include "core/mapping.h"
#include "core/window_fit.h"
#include "platform/config_store.h"
#include "platform/crash_guard.h"
#include "platform/win_util.h"

namespace p2t {

namespace {

constexpr UINT kMsgStatus = WM_APP + 1;
constexpr UINT kMsgTray = WM_APP + 2;
constexpr UINT_PTR kTimerLive = 1, kTimerInfo = 2, kTimerAnim = 3;
constexpr DWORD kStyle = WS_OVERLAPPEDWINDOW;

// Layout constants (DIPs).
constexpr float kSidebarW = 316;
constexpr float kPad = 20;
constexpr float kFieldH = 32;

namespace glyph {
constexpr wchar_t kTouch = 0xE7C9;
constexpr wchar_t kMonitor = 0xE7F4;
constexpr wchar_t kReset = 0xE72C;
constexpr wchar_t kUndo = 0xE7A7;
constexpr wchar_t kSave = 0xE74E;
constexpr wchar_t kWarning = 0xE7BA;
constexpr wchar_t kSettings = 0xE713;
constexpr wchar_t kGlobe = 0xE774;
}  // namespace glyph

constexpr uint32_t kGroupBits[4] = {kGestureTaps, kGestureScroll, kGestureThreeFinger, kGestureFourFinger};

RectD toRectD(const NormRect& r) { return RectD{r.left, r.top, r.right, r.bottom}; }
RectD toRectD(const PixelRect& r) { return RectD{double(r.left), double(r.top), double(r.right()), double(r.bottom())}; }
PixelRect toPixelRect(const RectD& r) {
  const int32_t l = int32_t(std::lround(r.l)), t = int32_t(std::lround(r.t));
  return PixelRect{l, t, std::max<int32_t>(1, int32_t(std::lround(r.r)) - l),
                   std::max<int32_t>(1, int32_t(std::lround(r.b)) - t)};
}

std::wstring fmt(const wchar_t* f, ...) {
  wchar_t buf[512];
  va_list ap;
  va_start(ap, f);
  vswprintf(buf, 512, f, ap);
  va_end(ap);
  return buf;
}

std::wstring trimW(const std::wstring& s) {
  size_t a = 0, b = s.size();
  while (a < b && iswspace(s[a])) ++a;
  while (b > a && iswspace(s[b - 1])) --b;
  return s.substr(a, b - a);
}

COLORREF toColorRef(Color c) {
  return RGB(int(c.r * 255 + 0.5f), int(c.g * 255 + 0.5f), int(c.b * 255 + 0.5f));
}

// Dark context menus (uxtheme ordinals 135/136, Windows 10 1903+); harmless where missing.
void setMenuTheme(bool dark) {
  static HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!ux) return;
  using SetPreferredAppMode = int(WINAPI*)(int);
  using FlushMenuThemes = void(WINAPI*)();
  auto setMode = reinterpret_cast<SetPreferredAppMode>(GetProcAddress(ux, MAKEINTRESOURCEA(135)));
  auto flush = reinterpret_cast<FlushMenuThemes>(GetProcAddress(ux, MAKEINTRESOURCEA(136)));
  if (setMode) setMode(dark ? 2 : 3);  // ForceDark / ForceLight
  if (flush) flush();
}

UINT monitorDpi(HMONITOR mon) {
  UINT x = 96, y = 96;
  return SUCCEEDED(GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &x, &y)) && x ? x : 96;
}

// The panel's default size and content scale on a monitor (see core/window_fit.h).
PanelFit fitOn(HMONITOR mon, UINT dpi) {
  MONITORINFO mi{sizeof(mi)};
  GetMonitorInfoW(mon, &mi);
  RECT frame{0, 0, 0, 0};
  AdjustWindowRectExForDpi(&frame, kStyle, FALSE, 0, dpi);
  const double s = dpi / 96.0;
  return fitPanel((mi.rcWork.right - mi.rcWork.left) / s, (mi.rcWork.bottom - mi.rcWork.top) / s,
                  (frame.right - frame.left) / s, (frame.bottom - frame.top) / s);
}

// The monitor a window moving to `dpi` is about to land on: the one under the cursor when it has
// that DPI (dragging), else the first with that DPI (keyboard moves), else the window's own.
HMONITOR monitorWithDpi(HWND hwnd, UINT dpi) {
  POINT p;
  GetCursorPos(&p);
  HMONITOR m = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
  if (monitorDpi(m) == dpi) return m;
  struct Search {
    UINT dpi;
    HMONITOR found;
  } search{dpi, nullptr};
  EnumDisplayMonitors(
      nullptr, nullptr,
      [](HMONITOR h, HDC, LPRECT, LPARAM d) -> BOOL {
        auto* q = reinterpret_cast<Search*>(d);
        if (monitorDpi(h) != q->dpi) return TRUE;
        q->found = h;
        return FALSE;
      },
      reinterpret_cast<LPARAM>(&search));
  return search.found ? search.found : MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
}

UINT scaledDpi(UINT dpi, double zoom) { return std::max<UINT>(1, UINT(std::lround(dpi * zoom))); }

}  // namespace

// ---------------------------------------------------------------------------------------------
// Window plumbing

bool MainWindow::create(HINSTANCE inst, int show) {
  inst_ = inst;
  loadConfig(cfg_);
  i18n::set(i18n::parse(cfg_.language, win::systemLanguage()));
  if (!gfx_.init()) {
    MessageBoxW(nullptr, tr(L"无法初始化 Direct2D。", L"Could not initialize Direct2D."), L"Pad2Tab", MB_ICONERROR);
    return false;
  }
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_DBLCLKS;
  wc.lpfnWndProc = proc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.lpszClassName = L"Pad2TabMain";
  wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
  wc.hIconSm = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                             GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
  RegisterClassExW(&wc);

  // Sized for the monitor it opens on (the one with the cursor), centred in its work area. The
  // scale is known before the window exists, so WM_GETMINMAXINFO cannot grow it while creating.
  POINT cursor;
  GetCursorPos(&cursor);
  HMONITOR mon = MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);
  MONITORINFO mi{sizeof(mi)};
  GetMonitorInfoW(mon, &mi);
  const UINT mdpi = monitorDpi(mon);
  const PanelFit fit = fitOn(mon, mdpi);
  setScale(mdpi, fit.zoom);
  RECT r{0, 0, LONG(std::lround(fit.width * uiDpi_ / 96.0)), LONG(std::lround(fit.height * uiDpi_ / 96.0))};
  AdjustWindowRectExForDpi(&r, kStyle, FALSE, 0, mdpi);
  const RECT& wa = mi.rcWork;
  const int w = std::min<int>(r.right - r.left, wa.right - wa.left);
  const int h = std::min<int>(r.bottom - r.top, wa.bottom - wa.top);
  hwnd_ = CreateWindowExW(0, wc.lpszClassName, L"Pad2Tab", kStyle, wa.left + (wa.right - wa.left - w) / 2,
                          wa.top + (wa.bottom - wa.top - h) / 2, w, h, nullptr, nullptr, inst, this);
  if (!hwnd_) return false;
  ShowWindow(hwnd_, show);
  UpdateWindow(hwnd_);
  return true;
}

void MainWindow::onCrash(void* self) {
  // Runs on the crash handler's thread while the rest of the process may be broken: only the
  // lock-free release and the backup file, never the window or the GestureGuard instance.
  static_cast<MainWindow*>(self)->svc_.emergencyRelease();
  GestureGuard::recoverBackup(gestureBackupPath());
}

LRESULT CALLBACK MainWindow::proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_NCCREATE) {
    auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
    auto* self = reinterpret_cast<MainWindow*>(cs->lpCreateParams);
    self->hwnd_ = h;
    SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  auto* self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  return self ? self->handle(m, w, l) : DefWindowProcW(h, m, w, l);
}

void MainWindow::invalidate() {
  if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::animate() {
  if (animating_ || !hwnd_) return;
  if (!offscreen_ && (IsWindowVisible(hwnd_) || IsIconic(hwnd_)) && !inFront()) {
    // Toggled by the hotkey while the game is in front (or the panel sits in the tray): one
    // repaint, no animation frames. (Not while starting up: the window is not shown yet and keeps
    // its first frames as before.)
    for (Widget* w : widgets_) w->tick(1.0f);
    for (Toggle& t : gestureRows_) t.tick(1.0f);
    invalidate();
    return;
  }
  animating_ = true;
  lastAnimQpc_ = win::qpcNow();
  SetTimer(hwnd_, kTimerAnim, 15, nullptr);
}

void MainWindow::onAnimTimer() {
  const int64_t now = win::qpcNow();
  const float dt = std::min(0.1f, float(win::qpcToUs(now - lastAnimQpc_) / 1e6));
  lastAnimQpc_ = now;
  bool any = false;
  for (Widget* w : widgets_) any = w->tick(dt) || any;
  for (Toggle& t : gestureRows_) any = t.tick(dt) || any;
  invalidate();
  if (!any) {
    KillTimer(hwnd_, kTimerAnim);
    animating_ = false;
  }
}

LRESULT MainWindow::handle(UINT m, WPARAM w, LPARAM l) {
  const float s = dipToPx();
  auto X = [&](LPARAM p) { return float(GET_X_LPARAM(p)) / s; };
  auto Y = [&](LPARAM p) { return float(GET_Y_LPARAM(p)) / s; };
  if (m == taskbarCreated_ && taskbarCreated_) {
    trayAdded_ = false;
    addTrayIcon();
    return 0;
  }
  switch (m) {
    case WM_CREATE:
      onCreate();
      return 0;
    case WM_SIZE:
      if (w == SIZE_MINIMIZED) {
        // Minimized: leave the taskbar, the tray icon brings the panel back.
        if (trayAdded_) ShowWindow(hwnd_, SW_HIDE);
        return 0;
      }
      layout();
      invalidate();
      return 0;
    case WM_GETMINMAXINFO: {
      // Room for the panel's minimum layout at the current content scale, plus the frame, but
      // never more than the work area (a very small screen at the lowest content scale).
      auto* mm = reinterpret_cast<MINMAXINFO*>(l);
      RECT r{0, 0, LONG(std::ceil(kPanelMinW * uiDpi_ / 96.0)), LONG(std::ceil(kPanelMinH * uiDpi_ / 96.0))};
      AdjustWindowRectExForDpi(&r, kStyle, FALSE, 0, dpi_);
      LONG w = r.right - r.left, h = r.bottom - r.top;
      MONITORINFO mi{sizeof(mi)};
      if (GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi)) {
        w = std::min(w, mi.rcWork.right - mi.rcWork.left);
        h = std::min(h, mi.rcWork.bottom - mi.rcWork.top);
      }
      mm->ptMinTrackSize = POINT{w, h};
      return 0;
    }
    case WM_GETDPISCALEDSIZE: {
      // Moving to a monitor with another DPI: keep the layout size and take the content scale that
      // suits that monitor.
      const UINT nd = UINT(w);
      const UINT nu = scaledDpi(nd, fitOn(monitorWithDpi(hwnd_, nd), nd).zoom);
      RECT r{0, 0, LONG(std::lround(W_ * nu / 96.0)), LONG(std::lround(H_ * nu / 96.0))};
      AdjustWindowRectExForDpi(&r, kStyle, FALSE, 0, nd);
      auto* sz = reinterpret_cast<SIZE*>(l);
      sz->cx = r.right - r.left;
      sz->cy = r.bottom - r.top;
      return TRUE;
    }
    case WM_DPICHANGED: {
      const UINT nd = HIWORD(w);
      const RECT* r = reinterpret_cast<const RECT*>(l);
      setScale(nd, fitOn(MonitorFromRect(r, MONITOR_DEFAULTTONEAREST), nd).zoom);
      SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
      layout();
      invalidate();
      return 0;
    }
    case kMsgTray:
      // NOTIFYICON_VERSION_4: the event in the low word of lParam, the anchor point in wParam.
      onTray(LOWORD(l), POINT{GET_X_LPARAM(w), GET_Y_LPARAM(w)});
      return 0;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      BeginPaint(hwnd_, &ps);
      paint();
      EndPaint(hwnd_, &ps);
      return 0;
    }
    case WM_SETTINGCHANGE:
      if (l && wcscmp(reinterpret_cast<const wchar_t*>(l), L"ImmersiveColorSet") == 0) {
        applyTheme();
        invalidate();
      }
      break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
      onMouseDown(X(l), Y(l), m == WM_LBUTTONDBLCLK);
      return 0;
    case WM_MOUSEMOVE:
      onMouseMove(X(l), Y(l));
      return 0;
    case WM_LBUTTONUP:
      onMouseUp(X(l), Y(l));
      return 0;
    case WM_RBUTTONUP:
      if (focus_ && focus_->rightClick(X(l), Y(l))) return 0;
      break;
    case WM_MOUSELEAVE:
      trackingLeave_ = false;
      if (hover_ && !captured_) {
        hover_->hover = false;
        hover_ = nullptr;
        invalidate();
      }
      return 0;
    case WM_CAPTURECHANGED:
      if (captured_ && reinterpret_cast<HWND>(l) != hwnd_) {
        Widget* c = captured_;
        captured_ = nullptr;
        c->pressed = false;
        c->cancel();
        invalidate();
      }
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(l) == HTCLIENT) {
        POINT p;
        GetCursorPos(&p);
        ScreenToClient(hwnd_, &p);
        const float x = float(p.x) / s, y = float(p.y) / s;
        Widget* wd = captured_ ? captured_ : widgetAt(x, y);
        SetCursor(LoadCursorW(nullptr, wd ? wd->cursor(x, y) : IDC_ARROW));
        return TRUE;
      }
      break;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
      UINT vk = UINT(w);
      const bool text = focus_ && focus_->textInput();
      if (vk == VK_PROCESSKEY && !text) {  // an IME took the key anyway: recover it from the scan code
        const UINT sc = UINT((l >> 16) & 0xFF) | ((l & (1 << 24)) ? 0xE000u : 0u);
        if (const UINT real = MapVirtualKeyW(sc, MAPVK_VSC_TO_VK_EX)) vk = real;
      }
      // Key repeats only for text: holding Space must not flip a switch over and over, nor re-arm
      // a key field right after it recorded Space.
      const bool repeat = (l & (1 << 30)) != 0;
      if (gesturePanel_ && vk == VK_ESCAPE) {
        closeGesturePanel();
        return 0;
      }
      if (focus_ && (text || !repeat) && focus_->key(vk)) return 0;
      if (vk == VK_TAB) {
        Widget::showFocus = true;
        focusNext((GetKeyState(VK_SHIFT) & 0x8000) != 0);
        return 0;
      }
      if (vk == VK_ESCAPE && captured_ && captured_->interacting()) {
        Widget* c = captured_;
        captured_ = nullptr;
        ReleaseCapture();
        c->pressed = false;
        c->cancel();
        invalidate();
        return 0;
      }
      if (vk == VK_ESCAPE && focus_) {
        setFocus(nullptr);
        return 0;
      }
      break;
    }
    case WM_KEYUP:
    case WM_SYSKEYUP:
      if (focus_ && focus_->keyUp(UINT(w))) return 0;
      break;
    case WM_CHAR:
      if (focus_) focus_->chr(wchar_t(w));
      return 0;
    case WM_SYSCHAR:
      if (focus_ && focus_->interacting()) return 0;  // Alt+key while recording a hotkey: no beep
      break;
    case WM_ACTIVATE:
      if (LOWORD(w) == WA_INACTIVE) {
        setFocus(nullptr);  // commit text, stop recording keys
        if (gesturePanel_) closeGesturePanel();
      }
      else refreshFooter();
      invalidate();
      break;
    case WM_HOTKEY:
      if (int(w) == hotkeyId_) {
        if (hotkey_.capturing()) {
          hotkey_.cancel();  // pressed the current hotkey while recording: keep it
          hotkeyMessage_ = formatHotkey(hotkeyMods_, win::keyName(hotkeyVk_)) + tr(L" 已注册", L" registered");
          invalidate();
        } else if (hitKey1_.capturing() || hitKey2_.capturing()) {
          KeyField& f = hitKey1_.capturing() ? hitKey1_ : hitKey2_;
          onHitKeyCaptured(&f == &hitKey1_ ? 0 : 1, hotkeyVk_);
          f.cancel();
        } else {
          setEnabled(!enabled_);
        }
      }
      return 0;
    case WM_TIMER:
      if (w == kTimerLive) onLiveTimer();
      // Statistics only while the panel is in front: a repaint costs a few ms of CPU and GPU,
      // which a game in front (often on the same integrated GPU) would feel as a hitch.
      if (w == kTimerInfo && inFront()) refreshFooter();
      if (w == kTimerAnim) onAnimTimer();
      return 0;
    case kMsgStatus:
      onServiceStatus();
      return 0;
    case WM_DISPLAYCHANGE: {
      // Compare against the saved region before the monitors change underneath it.
      const bool wasClean = !dirty();
      refreshMonitors();
      svc_.resetOutputs(false);
      if (wasClean) {
        draftScreen_ = savedScreenAbs();
      } else {
        const int i = monitorIndexAt(draftScreen_.left + draftScreen_.width / 2.0,
                                     draftScreen_.top + draftScreen_.height / 2.0);
        const RectD b = i >= 0 ? toRectD(mons_[size_t(i)].rect) : toRectD(vd_);
        draftScreen_ = toPixelRect(fitInside(toRectD(draftScreen_), b));
      }
      pushSettings();
      updatePause();
      invalidate();
      return 0;
    }
    case WM_POWERBROADCAST:
      if (w == PBT_APMSUSPEND) svc_.resetOutputs(true);
      return TRUE;
    case WM_QUERYENDSESSION:
      return TRUE;
    case WM_ENDSESSION:
      if (w) {
        svc_.stop();
        gestures_.release();
      }
      return 0;
    case WM_CLOSE:
      DestroyWindow(hwnd_);
      return 0;
    case WM_DESTROY:
      KillTimer(hwnd_, kTimerLive);
      KillTimer(hwnd_, kTimerInfo);
      KillTimer(hwnd_, kTimerAnim);
      svc_.stop();  // releases held keys and removes hooks
      gestures_.release();
      crash::install(nullptr, nullptr);  // nothing left to clean up, and `this` goes away soon
      if (hotkeyId_) UnregisterHotKey(hwnd_, hotkeyId_);
      if (trayAdded_) {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = hwnd_;
        nid.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        trayAdded_ = false;
      }
      if (trayIcon_) DestroyIcon(trayIcon_);
      trayIcon_ = nullptr;
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd_, m, w, l);
}

void MainWindow::applyTheme() {
  theme_ = systemPrefersDark() ? darkTheme() : lightTheme();
  const BOOL dark = theme_.dark;
  DwmSetWindowAttribute(hwnd_, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
  const COLORREF caption = toColorRef(theme_.sidebar), text = toColorRef(theme_.text);
  DwmSetWindowAttribute(hwnd_, 35 /*DWMWA_CAPTION_COLOR*/, &caption, sizeof(caption));
  DwmSetWindowAttribute(hwnd_, 36 /*DWMWA_TEXT_COLOR*/, &text, sizeof(text));
  setMenuTheme(theme_.dark);
}

void MainWindow::setScale(UINT dpi, double zoom) {
  dpi_ = dpi;
  zoom_ = zoom;
  uiDpi_ = scaledDpi(dpi, zoom);
}

void MainWindow::onCreate() {
  setScale(GetDpiForWindow(hwnd_), zoom_);
  applyTheme();
  refreshMonitors();
  if (offscreen_) {
    if (!off_.defaults) loadConfig(cfg_);
    i18n::set(off_.lang >= 0 ? (off_.lang == 0 ? Lang::Zh : Lang::En) : i18n::parse(cfg_.language, win::systemLanguage()));
    setScale(off_.dpi, 1);
    if (off_.dark >= 0) theme_ = off_.dark ? darkTheme() : lightTheme();
    if (off_.mode >= 0) cfg_.mode = off_.mode == 1 ? Mode::Touch : Mode::AimOnly;
    devices_ = enumerateTouchpads();
    status_.devicePresent = !devices_.empty();
    if (status_.devicePresent) status_.device = devices_.front();
    status_.foregroundOk = true;
    enabled_ = off_.enabled;
    setupWidgets();
    toggle_.on = enabled_;
    toggle_.tick(1.0f);
    gesturePanel_ = off_.gestures;
    hotkeyId_ = 1;
    hotkeyMods_ = cfg_.hotkeyMods;
    hotkeyVk_ = cfg_.hotkeyVk;
    hotkeyMessage_ = formatHotkey(hotkeyMods_, win::keyName(hotkeyVk_)) + tr(L" 已注册", L" registered");
    ensureDefaults();
    draftAim_ = cfg_.aim;
    draftScreen_ = savedScreenAbs();
    refreshDevices();
    updatePause();
    if (off_.demo && status_.devicePresent) {
      const PadRange& r = status_.device.range;
      auto raw = [&](double u, double v) {
        return std::pair<int32_t, int32_t>{int32_t(r.minX + u * (r.maxX - r.minX)), int32_t(r.minY + v * (r.maxY - r.minY))};
      };
      const NormRect& a = draftAim_;
      const auto aim = raw(a.left + a.width() * 0.74, a.top + a.height() * 0.70);
      live_.contacts[0] = ContactView{aim.first, aim.second, Role::Aim, true};
      live_.count = 1;
      if (auxShown()) {
        const auto aux = raw(a.left * 0.5, 0.74);
        live_.contacts[1] = ContactView{aux.first, aux.second, Role::Aux, true};
        live_.count = 2;
      }
      live_.point = mapClamped(makeMapper(r, cfg_.aim, draftScreen_), aim.first, aim.second);
      live_.hasPoint = true;
    }
    footer1_ = footerLine(1);
    footer2_ = footerLine(2);
    return;
  }
  setupWidgets();

  hotkeyOk_ = registerHotkey(cfg_.hotkeyMods, cfg_.hotkeyVk, hotkeyMessage_);
  gestures_.recover();  // a crash may have left the system gestures switched off
  if (!svc_.start(hwnd_, kMsgStatus))
    uiMessage_ = tr(L"输入线程没有启动，读不到触控板。请重新打开 Pad2Tab",
                    L"The input thread did not start, so the touchpad cannot be read. Restart Pad2Tab");
  crash::install(&MainWindow::onCrash, this);
  ensureDefaults();
  draftAim_ = cfg_.aim;
  draftScreen_ = savedScreenAbs();
  pushSettings();
  refreshDevices();
  layout();
  footer1_ = footerLine(1);
  footer2_ = footerLine(2);
  SetTimer(hwnd_, kTimerLive, 33, nullptr);
  SetTimer(hwnd_, kTimerInfo, 500, nullptr);
  taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
  addTrayIcon();
}

void MainWindow::setupWidgets() {
  toggle_.on = false;
  toggle_.onChange = [this](bool v) { setEnabled(v); };

  mode_.selected = cfg_.mode == Mode::Touch ? 1 : 0;
  mode_.onChange = [this](int i) { setMode(i == 1 ? Mode::Touch : Mode::AimOnly); };

  auxToggle_.on = cfg_.auxZone;
  auxToggle_.tick(1.0f);
  auxToggle_.onChange = [this](bool v) { setAuxZone(v); };
  gestureToggle_.onChange = [this](bool v) { setBlockGestures(v ? cfg_.gesturesWhenOn : 0); };
  gestureMore_.glyph = glyph::kSettings;
  gestureMore_.style = Button::Style::Subtle;
  gestureMore_.onClick = [this] {
    if (gesturePanel_) closeGesturePanel();
    else openGesturePanel(Widget::showFocus);
  };
  for (int i = 0; i < 4; ++i) {
    gestureRows_[i].host = this;
    gestureRows_[i].onChange = [this, i](bool v) {
      setBlockGestures(v ? cfg_.blockGestures | kGroupBits[i] : cfg_.blockGestures & ~kGroupBits[i]);
    };
  }
  setTexts();  // also the gesture rows' state
  for (Toggle& t : gestureRows_) t.tick(1.0f);
  gestureToggle_.tick(1.0f);

  hotkey_.allowModifiers = true;
  hotkey_.mods = cfg_.hotkeyMods;
  hotkey_.vk = cfg_.hotkeyVk;
  hotkey_.onCapture = [this](uint32_t mods, uint32_t vk) { onHotkeyCaptured(mods, vk); };

  hitKey1_.allowModifiers = hitKey2_.allowModifiers = false;
  hitKey1_.allowMouse = hitKey2_.allowMouse = true;
  hitKey2_.allowClear = true;
  hitKey1_.vk = cfg_.hitKeys[0];
  hitKey2_.vk = cfg_.hitKeys[1];
  hitKey1_.onCapture = [this](uint32_t, uint32_t vk) { onHitKeyCaptured(0, vk); };
  hitKey2_.onCapture = [this](uint32_t, uint32_t vk) { onHitKeyCaptured(1, vk); };

  target_.setText(win::widen(cfg_.targetProcess));
  target_.onCommit = [this](const std::wstring& s) { applyTarget(s); };

  device_.onChange = [this](int i) {
    if (i >= 0 && size_t(i) < devices_.size()) {
      cfg_.devicePath = win::narrow(devices_[size_t(i)].path);
      device_.selected = i;
      save();
      pushSettings();
    }
  };

  padView_.world = [] { return RectD{0, 0, 1, 1}; };
  padView_.displayAspect = [this] { return padAspect(); };
  padView_.getRect = [this] { return toRectD(draftAim_); };
  padView_.setRect = [this](const RectD& r, bool done) {
    draftAim_ = NormRect{r.l, r.t, r.r, r.b};
    dragging_ = !done;
    editChanged();
  };
  padView_.boundsAt = [](double, double) { return RectD{0, 0, 1, 1}; };
  padView_.lockAspect = [this] { return cfg_.aspectLock ? aimNormAspect() : 0.0; };
  padView_.paintContent = [this](Gfx& g, const Theme& t, const Xform& x) { paintPad(g, t, x); };
  padView_.minW = padView_.minH = 0.05;

  screenView_.world = [this] { return toRectD(vd_); };
  screenView_.getRect = [this] { return toRectD(draftScreen_); };
  screenView_.setRect = [this](const RectD& r, bool done) {
    draftScreen_ = toPixelRect(r);
    dragging_ = !done;
    refitAim();
    editChanged();
  };
  screenView_.boundsAt = [this](double x, double y) {
    const int i = monitorIndexAt(x, y);
    return i >= 0 ? toRectD(mons_[size_t(i)].rect) : toRectD(vd_);
  };
  screenView_.onDoubleClick = [this](double x, double y) {
    const int i = monitorIndexAt(x, y);
    if (i < 0) return;
    draftScreen_ = mons_[size_t(i)].rect;
    refitAim();
    editChanged();
  };
  screenView_.paintContent = [this](Gfx& g, const Theme& t, const Xform& x) { paintScreen(g, t, x); };
  screenView_.minW = screenView_.minH = 32;

  btnReset_.glyph = glyph::kReset;
  btnReset_.style = Button::Style::Subtle;
  btnReset_.onClick = [this] {
    const int i = monitorIndexAt(draftScreen_.left + draftScreen_.width / 2.0, draftScreen_.top + draftScreen_.height / 2.0);
    if (i >= 0) draftScreen_ = mons_[size_t(i)].rect;
    // Whole screen; the aim box takes the pad right of the aux strip (if any).
    const double left = cfg_.auxZone ? 0.35 : 0.0;
    draftAim_ = cfg_.aspectLock && draftScreen_.height > 0
                    ? fitAspect(padMmW(), padMmH(), double(draftScreen_.width) / draftScreen_.height, left)
                    : NormRect{left, 0, 1, 1};
    editChanged();
  };
  aspectToggle_.on = cfg_.aspectLock;
  aspectToggle_.tick(1.0f);
  aspectToggle_.onChange = [this](bool v) { setAspectLock(v); };
  btnRevert_.glyph = glyph::kUndo;
  btnRevert_.style = Button::Style::Secondary;
  btnRevert_.onClick = [this] {
    draftAim_ = cfg_.aim;
    draftScreen_ = savedScreenAbs();
    editChanged();
  };
  btnSave_.glyph = glyph::kSave;
  btnSave_.style = Button::Style::Primary;
  btnSave_.onClick = [this] {
    cfg_.aim = sanitize(draftAim_, 0.02);
    cfg_.aimSet = true;
    cfg_.screen = makeAnchor(draftScreen_, mons_);
    save();
    draftAim_ = cfg_.aim;
    draftScreen_ = savedScreenAbs();
    pushSettings();
    editChanged();
  };

  langBtn_.glyph = glyph::kGlobe;
  langBtn_.style = Button::Style::Subtle;
  langBtn_.onClick = [this] { setLanguage(i18n::current() == Lang::Zh ? Lang::En : Lang::Zh); };

  widgets_ = {&toggle_, &mode_, &auxToggle_, &gestureToggle_, &gestureMore_, &hotkey_, &hitKey1_, &hitKey2_, &target_, &device_,
              &langBtn_, &padView_, &screenView_, &btnReset_, &aspectToggle_, &btnRevert_, &btnSave_};
  for (Widget* w : widgets_) w->host = this;
}

void MainWindow::setTexts() {
  mode_.options = {{tr(L"仅瞄准", L"Aim only"), 0}, {tr(L"触屏模式", L"Touch mode"), 0}};
  auxToggle_.label = tr(L"辅助打击区", L"Tap zone");
  gestureToggle_.label = tr(L"屏蔽手势", L"Block gestures");
  const wchar_t* const rows[4] = {tr(L"点击", L"Taps"), tr(L"双指滚动和缩放", L"Scroll and zoom"),
                                  tr(L"三指手势", L"Three-finger gestures"), tr(L"四指手势", L"Four-finger gestures")};
  for (int i = 0; i < 4; ++i) gestureRows_[i].label = rows[i];
  syncGestureWidgets();  // the rows' details
  target_.placeholder = tr(L"任意程序", L"Any app");
  device_.placeholder = tr(L"未找到精确式触控板", L"No precision touchpad found");
  btnReset_.label = tr(L"重置全区", L"Reset");
  aspectToggle_.label = tr(L"瞄准框锁定屏幕比例", L"Lock aspect ratio");
  btnRevert_.label = tr(L"撤销修改", L"Revert");
  btnSave_.label = tr(L"保存区域", L"Save");
  langBtn_.label = tr(L"English", L"中文");  // the language it switches to
}

void MainWindow::setLanguage(Lang lang) {
  if (lang == i18n::current()) return;
  i18n::set(lang);
  cfg_.language = i18n::code(lang);
  save();
  setTexts();
  if (hotkeyOk_ && hotkeyId_) hotkeyMessage_ = formatHotkey(hotkeyMods_, win::keyName(hotkeyVk_)) + tr(L" 已注册", L" registered");
  refreshDevices();  // the device summaries
  footer1_ = footerLine(1);
  footer2_ = footerLine(2);
  layout();
  updateTray();
  invalidate();
}

// ---------------------------------------------------------------------------------------------
// Layout

void MainWindow::layout() {
  if (offscreen_) {
    W_ = float(off_.width);
    H_ = float(off_.height);
  } else {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const float s = dipToPx();
    W_ = float(rc.right) / s;
    H_ = float(rc.bottom) / s;
  }
  const bool keys = keysShown();

  // Sidebar.
  sidebar_ = rectF(0, 0, kSidebarW, H_);
  const float L = kPad, R = kSidebarW - kPad;
  brand_ = rectF(L, 18, R, 54);
  float y = 70;
  statusCard_ = rectF(L, y, R, y + 84);
  toggle_.rc = rectF(R - 16 - 44, y + 16, R - 16, y + 16 + 22);
  statusTitle_ = rectF(L + 16, y + 12, toggle_.rc.left - 8, y + 40);
  statusDetail_ = rectF(L + 16, y + 42, R - 14, y + 78);
  y = statusCard_.bottom + 20;

  modeLabel_ = rectF(L, y, R, y + 16);
  y += 22;
  mode_.rc = rectF(L, y, R, y + 34);
  y += 42;
  modeDesc_ = rectF(L, y, R, y + 36);
  y += 36 + 8;
  auxToggle_.rc = rectF(L, y, L + auxToggle_.preferredWidth(gfx_), y + 24);
  {
    const float gw = gestureToggle_.preferredWidth(gfx_);
    float gx = std::max(auxToggle_.rc.right + 16, L + (R - L) / 2);
    gx = std::max(auxToggle_.rc.right + 12, std::min(gx, R - 28 - gw));  // the gear stays inside
    gestureToggle_.rc = rectF(gx, y, gx + gw, y + 24);
    gestureMore_.rc = rectF(gestureToggle_.rc.right + 2, y - 2, gestureToggle_.rc.right + 30, y + 26);
  }
  {
    // The gesture panel opens below its button, over the sections underneath.
    const float pl = L - 6, pr = kSidebarW - 6, pt = y + 24 + 10;
    panelTitle_ = rectF(pl + 18, pt + 14, pr - 18, pt + 32);
    panelSub_ = rectF(pl + 18, pt + 33, pr - 18, pt + 50);
    float ry = pt + 60;
    for (Toggle& t : gestureRows_) {
      t.rc = rectF(pl + 18, ry, pr - 18, ry + 44);
      ry += 46;
    }
    panelNote_ = rectF(pl + 18, ry + 2, pr - 18, ry + 20);
    panel_ = rectF(pl, pt, pr, ry + 30);
  }
  y += 24 + 16;

  keysLabel_ = rectF(L, y, R, y + 16);
  y += 22;
  hotkeyLabel_ = rectF(L, y, L + 110, y + kFieldH);
  hotkey_.rc = rectF(R - 168, y, R, y + kFieldH);
  y += kFieldH + 3;
  hotkeyMsg_ = rectF(L, y, R, y + 16);
  y += 20;
  hitKey1_.visible = hitKey2_.visible = keys;
  if (keys) {
    hitLabel_ = rectF(L, y, L + 110, y + kFieldH);
    hitKey1_.rc = rectF(R - 168, y, R - 88, y + kFieldH);
    hitKey2_.rc = rectF(R - 80, y, R, y + kFieldH);
    y += kFieldH + 3;
    hitHint_ = rectF(L, y, R, y + 16);
    y += 20;
  }
  y += 10;
  targetLabel_ = rectF(L, y, R, y + 16);
  y += 22;
  target_.rc = rectF(L, y, R, y + kFieldH);
  y += kFieldH + 3;
  targetHint_ = rectF(L, y, R, y + 16);
  y += 20 + 10;
  deviceLabel_ = rectF(L, y, R, y + 16);
  y += 22;
  device_.rc = rectF(L, y, R, y + kFieldH);
  footerNote_ = rectF(L, H_ - 28, R, H_ - 10);

  // Main area.
  const float ml = kSidebarW + 24, mr = W_ - 24;
  header_ = rectF(ml, 18, mr, 50);
  {
    const float lw = langBtn_.preferredWidth(gfx_);
    langBtn_.rc = rectF(mr - lw, 17, mr, 49);
  }
  y = 60;
  const std::wstring banner = bannerText();
  if (!banner.empty()) {
    banner_ = rectF(ml, y, mr, y + 36);
    y += 46;
  } else {
    banner_ = rectF(0, 0, 0, 0);
  }
  const float footerH = 34, actionsH = 34;
  const float cardsBottom = H_ - 18 - footerH - 12 - actionsH - 14;
  const float colW = (mr - ml - 16) / 2;
  padCard_ = rectF(ml, y, ml + colW, cardsBottom);
  screenCard_ = rectF(ml + colW + 16, y, mr, cardsBottom);
  padCaption_ = rectF(padCard_.left + 16, padCard_.bottom - 44, padCard_.right - 16, padCard_.bottom - 10);
  screenCaption_ = rectF(screenCard_.left + 16, screenCard_.bottom - 44, screenCard_.right - 16, screenCard_.bottom - 10);
  padView_.rc = rectF(padCard_.left + 4, padCard_.top + 44, padCard_.right - 4, padCaption_.top - 2);
  screenView_.rc = rectF(screenCard_.left + 4, screenCard_.top + 44, screenCard_.right - 4, screenCaption_.top - 2);

  y = cardsBottom + 14;
  Gfx& g = gfx_;
  float x = ml;
  btnReset_.rc = rectF(x, y, x + btnReset_.preferredWidth(g), y + actionsH);
  x = btnReset_.rc.right + 16;
  aspectToggle_.rc = rectF(x, y, x + aspectToggle_.preferredWidth(g), y + actionsH);
  x = mr;
  for (Button* b : {&btnSave_, &btnRevert_}) {
    const float bw = std::max(104.0f, b->preferredWidth(g));
    b->rc = rectF(x - bw, y, x, y + actionsH);
    x -= bw + 8;
  }
  dirtyPill_ = rectF(aspectToggle_.rc.right + 12, y, btnRevert_.rc.left - 12, y + actionsH);
  footer_ = rectF(ml, H_ - 18 - footerH, mr, H_ - 18);
}

// ---------------------------------------------------------------------------------------------
// Input routing

Widget* MainWindow::widgetAt(float x, float y) const {
  if (gesturePanel_) {  // the panel is modal: nothing underneath reacts
    for (const Toggle& t : gestureRows_)
      if (t.enabled && t.hit(x, y)) return const_cast<Toggle*>(&t);
    return nullptr;
  }
  for (auto it = widgets_.rbegin(); it != widgets_.rend(); ++it)
    if ((*it)->visible && (*it)->enabled && (*it)->hit(x, y)) return *it;
  return nullptr;
}

void MainWindow::setFocus(Widget* w) {
  if (w == focus_) return;
  Widget* old = focus_;
  focus_ = w;
  if (old) {
    old->focused = false;
    old->focusChanged();
    if (messageUntilBlur_) showMessage(L"");
  }
  if (w) {
    w->focused = true;
    w->focusChanged();
  }
  // The input method only for the text field: with an IME in Chinese mode, recording a key would
  // otherwise get VK_PROCESSKEY and open a composition window.
  if (hwnd_ && !offscreen_) ImmAssociateContextEx(hwnd_, nullptr, w && w->textInput() ? IACE_DEFAULT : 0);
  invalidate();
}

void MainWindow::focusNext(bool backwards) {
  std::vector<Widget*> order;
  if (gesturePanel_) {
    for (Toggle& t : gestureRows_)
      if (t.enabled) order.push_back(&t);
  } else {
    for (Widget* w : widgets_)
      if (w->visible && w->enabled && w->focusable()) order.push_back(w);
  }
  if (order.empty()) return;
  auto it = std::find(order.begin(), order.end(), focus_);
  size_t i = it == order.end() ? (backwards ? order.size() - 1 : 0)
                               : (backwards ? (size_t(it - order.begin()) + order.size() - 1) % order.size()
                                            : (size_t(it - order.begin()) + 1) % order.size());
  setFocus(order[i]);
}

void MainWindow::onMouseDown(float x, float y, bool dbl) {
  SetFocus(hwnd_);
  Widget::showFocus = false;
  if (gesturePanel_ && !contains(panel_, x, y)) {  // a click outside only closes the panel
    closeGesturePanel();
    return;
  }
  Widget* w = widgetAt(x, y);
  setFocus(w && w->focusable() ? w : nullptr);
  if (captured_ && captured_ != w) {  // a lost button-up: end the old interaction first
    captured_->pressed = false;
    captured_->cancel();
  }
  captured_ = nullptr;
  if (!w) return;
  captured_ = w;
  w->pressed = true;
  SetCapture(hwnd_);
  if (dbl)
    w->doubleClick(x, y);
  else
    w->mouseDown(x, y);
  invalidate();
}

void MainWindow::onMouseMove(float x, float y) {
  if (!trackingLeave_) {
    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
    trackingLeave_ = TrackMouseEvent(&tme) != FALSE;
  }
  if (captured_) {
    const bool inside = captured_->hit(x, y);
    if (inside != captured_->hover) {
      captured_->hover = inside;
      invalidate();
    }
    captured_->mouseMove(x, y);
    return;
  }
  Widget* w = widgetAt(x, y);
  if (w != hover_) {
    if (hover_) hover_->hover = false;
    hover_ = w;
    if (w) w->hover = true;
    invalidate();
  }
  if (w) w->mouseMove(x, y);
}

void MainWindow::onMouseUp(float x, float y) {
  if (!captured_) return;
  Widget* c = captured_;
  captured_ = nullptr;  // before ReleaseCapture: WM_CAPTURECHANGED must not cancel
  ReleaseCapture();
  c->pressed = false;
  c->mouseUp(x, y, c->hit(x, y));
  invalidate();
}

// ---------------------------------------------------------------------------------------------
// Behaviour

void MainWindow::setEnabled(bool on) {
  enabled_ = on;
  svc_.setEnabled(on);
  toggle_.set(on);
  updateTray();
  invalidate();
}

void MainWindow::setMode(Mode m) {
  if (m == cfg_.mode) return;
  cfg_.mode = m;
  mode_.select(m == Mode::Touch ? 1 : 0);
  syncGestureWidgets();
  save();
  pushSettings();
  layout();
  invalidate();
}

void MainWindow::setAuxZone(bool on) {
  if (on == cfg_.auxZone) return;
  cfg_.auxZone = on;
  auxToggle_.set(on);
  save();
  pushSettings();
  layout();
  invalidate();
}

void MainWindow::setBlockGestures(uint32_t groups) {
  groups &= kGestureAll;
  if (groups == cfg_.blockGestures) return;
  cfg_.blockGestures = groups;
  if (groups) cfg_.gesturesWhenOn = groups;  // switching off keeps the choice for switching on
  syncGestureWidgets();
  save();
  pushSettings();  // the mouse hook filters the touchpad's clicks and wheel only while blocked
  syncGestures();
  invalidate();
}

// The switch and the panel rows follow the setting. In touch mode Pad2Tab makes the clicks, so
// the touchpad's own clicks are always filtered (input_service): that row shows on and is locked.
void MainWindow::syncGestureWidgets() {
  const uint32_t g = cfg_.blockGestures;
  const bool touch = cfg_.mode == Mode::Touch;
  auto show = [](Toggle& t, bool on) {
    if (t.on != on) t.set(on);
  };
  show(gestureToggle_, g != 0);
  for (int i = 0; i < 4; ++i) show(gestureRows_[i], (g & kGroupBits[i]) != 0 || (i == 0 && touch));
  gestureRows_[0].enabled = !touch;
  gestureRows_[0].detail = touch ? tr(L"触屏模式下始终屏蔽，以免重复点击", L"Always blocked in touch mode")
                                 : tr(L"轻点、双指轻点、轻点拖动、按压", L"Tap, two-finger tap, tap and drag, press");
  gestureRows_[1].detail = tr(L"不屏蔽时可以双指滚动选歌列表", L"Unblock to scroll song lists");
  gestureRows_[2].detail = tr(L"滑动和轻点：切换应用、搜索等", L"Swipes and taps: switch apps, search");
  gestureRows_[3].detail = tr(L"滑动和轻点：切换桌面、通知中心等", L"Swipes and taps: switch desktops");
}

void MainWindow::openGesturePanel(bool keyboard) {
  gesturePanel_ = true;
  syncGestureWidgets();
  setFocus(nullptr);
  if (keyboard) focusNext(false);  // opened with the keyboard: continue there
  invalidate();
}

void MainWindow::closeGesturePanel() {
  if (!gesturePanel_) return;
  gesturePanel_ = false;
  for (Toggle& t : gestureRows_) t.hover = t.pressed = false;
  const bool keyboard = focus_ && Widget::showFocus;
  setFocus(keyboard ? &gestureMore_ : nullptr);
  invalidate();
}

void MainWindow::paintGesturePanel() {
  Gfx& g = gfx_;
  const Theme& t = theme_;
  const float r = 12;
  // A soft shadow, mostly below the card: a few widening, fading layers.
  for (int i = 4; i >= 1; --i) {
    const float d = float(i) * 1.5f;
    g.fillRound(rectF(panel_.left - d, panel_.top - d + 2 + d, panel_.right + d, panel_.bottom + d + 2 + d), r + d,
                Color{0, 0, 0, t.dark ? 0.12f : 0.022f});
  }
  g.fillRound(panel_, r, t.card);
  g.strokeRound(inflate(panel_, -0.5f, -0.5f), r, t.cardBorder, 1);
  g.text(tr(L"输出时屏蔽的手势", L"Gestures blocked during play"), panelTitle_, 13, Weight::Semibold, t.text);
  g.text(tr(L"停用、切出游戏或打开面板时自动恢复", L"Restored when you turn it off or leave the game"), panelSub_, 11.5f, Weight::Regular, t.textMuted);
  for (int i = 1; i < 4; ++i) {
    const RectF& rc = gestureRows_[i].rc;
    g.fill(rectF(rc.left + 48, rc.top - 1.5f, rc.right, rc.top - 0.5f), t.divider);
  }
  for (Toggle& row : gestureRows_) row.paint(g, t);
  g.text(tr(L"触控板自己的光标移动始终屏蔽", L"Touchpad cursor movement is always blocked"), panelNote_, 11.5f, Weight::Regular, t.textFaint);
}

// The system touchpad gestures are off exactly while output is active (enabled, target app in
// front, not editing): switching apps or opening this panel gives them back.
void MainWindow::syncGestures() {
  if (offscreen_) return;
  // Telling Explorer is a cross-process COM call, during which this thread may dispatch messages
  // that land here again: finish the current change, then re-evaluate.
  if (syncingGestures_) {
    gesturesAgain_ = true;
    return;
  }
  syncingGestures_ = true;
  const std::wstring prevBanner = bannerText();
  do {
    gesturesAgain_ = false;
    const uint32_t want = status_.allowed ? cfg_.blockGestures : 0;
    if (!want) gestureError_.clear();  // also after a failed engage, which left nothing engaged
    if (want == gestures_.engagedGroups()) continue;
    if (gestures_.engaged()) {  // off, or other groups: undo first
      gestures_.release();
      gesturesAgain_ = true;
      continue;
    }
    gestures_.engage(want, gestureError_);
  } while (gesturesAgain_);
  syncingGestures_ = false;
  if (bannerText() != prevBanner) layout();
}

void MainWindow::setAspectLock(bool on) {
  if (on == cfg_.aspectLock) return;
  cfg_.aspectLock = on;
  aspectToggle_.set(on);
  save();
  refitAim();  // a draft change: takes effect when the region is saved
  invalidate();
}

bool MainWindow::registerHotkey(uint32_t mods, uint32_t vk, std::wstring& message) {
  const std::wstring name = formatHotkey(mods, win::keyName(vk));
  if (hotkeyId_ && mods == hotkeyMods_ && vk == hotkeyVk_) {
    message = name + tr(L" 已注册", L" registered");
    return true;
  }
  const HotkeyError e = validateHotkey(mods, vk, cfg_.hitKeys[0], cfg_.hitKeys[1]);
  if (e != HotkeyError::None) {
    message = name + tr(L"：", L": ") + describe(e);
    if (hotkeyId_) message += tr(L"；保留 ", L"; keeping ") + formatHotkey(hotkeyMods_, win::keyName(hotkeyVk_));
    return false;
  }
  const int newId = hotkeyId_ == 1 ? 2 : 1;
  UINT modFlags = MOD_NOREPEAT;
  if (mods & kModAlt) modFlags |= MOD_ALT;
  if (mods & kModCtrl) modFlags |= MOD_CONTROL;
  if (mods & kModShift) modFlags |= MOD_SHIFT;
  if (!RegisterHotKey(hwnd_, newId, modFlags, vk)) {
    const DWORD err = GetLastError();
    message = name + (err == ERROR_HOTKEY_ALREADY_REGISTERED
                          ? std::wstring(tr(L" 已被其他程序占用", L" is taken by another app"))
                          : tr(L" 注册失败：", L" could not be registered: ") + win::errorText(err));
    message += hotkeyId_ ? tr(L"，保留 ", L", keeping ") + formatHotkey(hotkeyMods_, win::keyName(hotkeyVk_))
                         : std::wstring(tr(L"，可用开关启停", L", use the switch instead"));
    return false;
  }
  // The new key is live; only now release the old one.
  if (hotkeyId_) UnregisterHotKey(hwnd_, hotkeyId_);
  hotkeyId_ = newId;
  hotkeyMods_ = mods;
  hotkeyVk_ = vk;
  message = name + tr(L" 已注册", L" registered");
  return true;
}

void MainWindow::onHotkeyCaptured(uint32_t mods, uint32_t vk) {
  hotkeyOk_ = registerHotkey(mods, vk, hotkeyMessage_);
  if (hotkeyOk_) {
    cfg_.hotkeyMods = mods;
    cfg_.hotkeyVk = vk;
    save();
  }
  hotkey_.mods = hotkeyId_ ? hotkeyMods_ : cfg_.hotkeyMods;
  hotkey_.vk = hotkeyId_ ? hotkeyVk_ : cfg_.hotkeyVk;
  invalidate();
}

void MainWindow::onHitKeyCaptured(int index, uint32_t vk) {
  uint32_t* keys = cfg_.hitKeys;
  // Picking the other field's key swaps the two; the second key may be empty (one key only).
  HitKeyError e = vk == 0 && index == 1 ? HitKeyError::None : validateHitKey(vk, hotkeyVk_ ? hotkeyVk_ : cfg_.hotkeyVk, 0);
  if (e == HitKeyError::None && vk != 0 && vk == keys[1 - index] && keys[index] == 0) e = HitKeyError::SameAsOtherKey;
  if (e != HitKeyError::None) {
    showMessage(fmt(tr(L"打击键 %d ", L"Hit key %d "), index + 1) + win::keyName(vk) + tr(L"：", L": ") + describe(e), true);
  } else {
    if (messageUntilBlur_) showMessage(L"");
    if (vk != keys[index]) {
      if (vk == keys[1 - index]) keys[1 - index] = keys[index];
      keys[index] = vk;
      save();
      pushSettings();
    }
  }
  hitKey1_.vk = keys[0];
  hitKey2_.vk = keys[1];
  layout();
  invalidate();
}

void MainWindow::applyTarget(const std::wstring& text) {
  const std::string v = win::narrow(trimW(text));
  if (v == cfg_.targetProcess) return;
  cfg_.targetProcess = v;
  save();
  pushSettings();
  invalidate();
}

void MainWindow::save() {
  std::wstring err;
  if (!saveConfig(cfg_, err)) {
    showMessage(err);
  } else if (!saveError_.empty()) {  // the error shown last time is resolved
    if (uiMessage_ == saveError_) showMessage(L"");
    err.clear();
  } else {
    return;
  }
  saveError_ = err;
}

// The banner above the panel: shown until replaced, or for a hit-key error until the key field
// loses focus, so it cannot hide a later runtime error for the rest of the session.
void MainWindow::showMessage(const std::wstring& text, bool untilBlur) {
  uiMessage_ = text;
  messageUntilBlur_ = untilBlur && !text.empty();
  layout();
  invalidate();
}

void MainWindow::pushSettings() {
  RuntimeSettings s;
  s.mode = cfg_.mode;
  s.aim = cfg_.aim;
  s.screen = savedScreenAbs();
  s.virtualDesktop = vd_;
  s.blockedGestures = cfg_.blockGestures;
  s.hitKeys[0] = cfg_.hitKeys[0];
  s.hitKeys[1] = cfg_.hitKeys[1];
  s.auxZone = cfg_.auxZone;
  // "osu!.exe; chrome" -> {"osu!.exe", "chrome.exe"}. Also accepts ',' / '；' / '，' and full paths.
  const std::wstring targets = win::widen(cfg_.targetProcess);
  size_t start = 0;
  while (start <= targets.size()) {
    size_t end = targets.find_first_of(L";,；，", start);
    if (end == std::wstring::npos) end = targets.size();
    std::wstring t = win::lower(trimW(targets.substr(start, end - start)));
    if (const size_t slash = t.find_last_of(L"\\/"); slash != std::wstring::npos) t.erase(0, slash + 1);
    if (!t.empty() && (t.size() < 4 || t.compare(t.size() - 4, 4, L".exe") != 0)) t += L".exe";
    if (!t.empty()) s.targets.push_back(t);
    start = end + 1;
  }
  s.devicePath = win::widen(cfg_.devicePath);
  svc_.applySettings(s);
}

PixelRect MainWindow::savedScreenAbs() const { return resolveAnchor(cfg_.screen, mons_, nullptr); }

bool MainWindow::dirty() const { return !(draftAim_ == cfg_.aim) || !(draftScreen_ == savedScreenAbs()); }

void MainWindow::updatePause() {
  // Editing pauses output; saved settings take effect when saved.
  const bool p = dirty() || dragging_;
  if (p != pausedSent_) {
    pausedSent_ = p;
    svc_.setPaused(p);
  }
  const bool d = dirty();
  btnSave_.enabled = d;
  btnRevert_.enabled = d;
}

void MainWindow::editChanged() {
  updatePause();
  invalidate();
}

double MainWindow::padMmW() const { return status_.device.widthMm > 0 ? status_.device.widthMm : 117; }
double MainWindow::padMmH() const { return status_.device.heightMm > 0 ? status_.device.heightMm : 72; }

double MainWindow::aimNormAspect() const {
  if (draftScreen_.width <= 0 || draftScreen_.height <= 0) return 0;
  return normAspect(padMmW(), padMmH(), double(draftScreen_.width) / draftScreen_.height);
}

void MainWindow::refitAim() {
  const double aspect = cfg_.aspectLock ? aimNormAspect() : 0;
  if (aspect <= 0) return;
  const RectD r = reshapeAspect(toRectD(draftAim_), RectD{0, 0, 1, 1}, aspect);
  const NormRect n{r.l, r.t, r.r, r.b};
  // Already at the aspect: keep it bit-identical so the region does not turn "unsaved".
  if (std::fabs(n.left - draftAim_.left) + std::fabs(n.right - draftAim_.right) + std::fabs(n.top - draftAim_.top) +
          std::fabs(n.bottom - draftAim_.bottom) < 1e-6)
    return;
  draftAim_ = n;
  editChanged();
}

bool MainWindow::auxShown() const { return cfg_.auxZone && draftAim_.left >= kAuxZoneMinWidth; }

bool MainWindow::keysShown() const { return cfg_.mode == Mode::Touch || cfg_.auxZone; }

double MainWindow::padAspect() const {
  const TouchpadInfo& d = status_.device;
  if (d.widthMm > 0 && d.heightMm > 0) return d.widthMm / d.heightMm;
  if (status_.devicePresent) return double(d.range.maxX - d.range.minX) / std::max(1, d.range.maxY - d.range.minY);
  return 117.0 / 72.0;
}

int MainWindow::monitorIndexAt(double x, double y) const {
  return monitorAt(mons_, int(std::floor(x)), int(std::floor(y)));
}

void MainWindow::ensureDefaults() {
  if (cfg_.aimSet) return;
  const PixelRect scr = savedScreenAbs();
  const double aspect = scr.height > 0 ? double(scr.width) / scr.height : 1.5;
  // Default: aux strip on the left (at least 35 % of the pad), aim box with the screen's aspect.
  cfg_.aim = fitAspect(padMmW(), padMmH(), aspect, 0.35);
}

void MainWindow::refreshMonitors() {
  mons_ = enumerateMonitors();
  vd_ = virtualDesktopRect();
}

void MainWindow::refreshDevices() {
  devices_ = enumerateTouchpads();
  device_.items.clear();
  device_.selected = -1;
  for (size_t i = 0; i < devices_.size(); ++i) {
    device_.items.push_back(devices_[i].summary());
    if (devices_[i].path == status_.device.path) device_.selected = int(i);
  }
  if (device_.selected < 0 && !devices_.empty()) device_.selected = 0;
  invalidate();
}

void MainWindow::onServiceStatus() {
  const std::wstring prevPath = status_.device.path;
  const bool prevPresent = status_.devicePresent;
  const std::wstring prevBanner = bannerText();
  status_ = svc_.status();
  if (status_.devicePresent && !cfg_.aimSet) {
    // First run: now that the pad's physical size is known, compute and persist the default box.
    const bool wasClean = !dirty();
    ensureDefaults();
    cfg_.aimSet = true;
    save();
    if (wasClean) draftAim_ = cfg_.aim;
    pushSettings();
  }
  if (status_.device.path != prevPath || status_.devicePresent != prevPresent) refreshDevices();
  syncGestures();
  if (bannerText() != prevBanner) layout();
  updatePause();
  updateTray();
  invalidate();
}

// ---------------------------------------------------------------------------------------------
// Tray

void MainWindow::addTrayIcon() {
  if (offscreen_ || trayAdded_) return;
  if (!trayIcon_) LoadIconMetric(inst_, MAKEINTRESOURCEW(1), LIM_SMALL, &trayIcon_);
  NOTIFYICONDATAW nid{};
  nid.cbSize = sizeof(nid);
  nid.hWnd = hwnd_;
  nid.uID = 1;
  nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
  nid.uCallbackMessage = kMsgTray;
  nid.hIcon = trayIcon_;
  trayTip_.clear();
  trayAdded_ = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
  if (trayAdded_) {
    nid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &nid);
    updateTray();
  } else if (IsIconic(hwnd_) && !IsWindowVisible(hwnd_)) {
    ShowWindow(hwnd_, SW_SHOWMINNOACTIVE);  // hidden in a tray that is gone: back to the taskbar
  }
}

// The tooltip shows the same state as the status card.
void MainWindow::updateTray() {
  if (!trayAdded_) return;
  const std::wstring tip = L"Pad2Tab" + std::wstring(tr(L"：", L": ")) + statusView().title;
  if (tip == trayTip_) return;
  trayTip_ = tip;
  NOTIFYICONDATAW nid{};
  nid.cbSize = sizeof(nid);
  nid.hWnd = hwnd_;
  nid.uID = 1;
  nid.uFlags = NIF_TIP | NIF_SHOWTIP;
  wcsncpy_s(nid.szTip, std::size(nid.szTip), tip.c_str(), _TRUNCATE);
  Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void MainWindow::showPanel() {
  if (IsIconic(hwnd_) || !IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
  SetForegroundWindow(hwnd_);
}

void MainWindow::onTray(UINT event, POINT anchor) {
  if (event == NIN_SELECT || event == NIN_KEYSELECT) {
    showPanel();
    return;
  }
  if (event != WM_CONTEXTMENU) return;
  enum { kOpen = 1, kEnable, kExit };
  HMENU menu = CreatePopupMenu();
  AppendMenuW(menu, MF_STRING, kOpen, tr(L"打开面板", L"Open panel"));
  std::wstring enable = tr(L"启用", L"Enabled");
  if (hotkeyId_) enable += L"\t" + formatHotkey(hotkeyMods_, win::keyName(hotkeyVk_));
  AppendMenuW(menu, MF_STRING | (enabled_ ? MF_CHECKED : 0), kEnable, enable.c_str());
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, kExit, tr(L"退出", L"Exit"));
  SetMenuDefaultItem(menu, kOpen, FALSE);
  // The menu closes on a click elsewhere only while its owner is in front.
  SetForegroundWindow(hwnd_);
  const UINT align = GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
  const int cmd = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | align,
                                   anchor.x, anchor.y, hwnd_, nullptr);
  PostMessageW(hwnd_, WM_NULL, 0, 0);
  DestroyMenu(menu);
  if (cmd == kOpen) showPanel();
  else if (cmd == kEnable) setEnabled(!enabled_);
  else if (cmd == kExit) PostMessageW(hwnd_, WM_CLOSE, 0, 0);
}

bool MainWindow::inFront() const {
  return !IsIconic(hwnd_) && GetForegroundWindow() == hwnd_;
}

void MainWindow::refreshFooter() {
  footer1_ = footerLine(1);
  footer2_ = footerLine(2);
  invalidate();
}

void MainWindow::onLiveTimer() {
  // Live previews only while the panel is in front: never spend GPU time while a game plays.
  if (!inFront()) return;
  LiveView v;
  svc_.live(v);
  if (v.frames == liveFrames_) return;
  liveFrames_ = v.frames;
  live_ = v;
  invalidate();
}

MainWindow::StatusView MainWindow::statusView() const {
  StatusView v;
  const std::wstring hk = hotkeyId_ ? formatHotkey(hotkeyMods_, win::keyName(hotkeyVk_)) : L"";
  const bool tap = cfg_.mode == Mode::Touch;
  if (!status_.devicePresent) {
    v = {tr(L"未找到触控板", L"No touchpad"), tr(L"需要 Windows 精确式触控板", L"Requires a Windows precision touchpad"),
         theme_.danger};
  } else if (!enabled_) {
    v = {tr(L"已停用", L"Off"),
         hk.empty() ? std::wstring(tr(L"打开右侧开关启用", L"Turn on the switch to start"))
                    : tr(L"打开开关或按 ", L"Press ") + hk + tr(L" 启用", L" or turn on the switch"),
         theme_.textFaint};
  } else if (dirty() || dragging_) {
    v = {tr(L"编辑中，输出暂停", L"Paused while editing"), tr(L"保存或撤销区域修改后恢复输出", L"Save or revert your changes to resume"),
         theme_.warning};
  } else if (!status_.foregroundOk) {
    const std::wstring target =
        cfg_.targetProcess.empty() ? std::wstring(tr(L"目标程序", L"The target app")) : win::widen(cfg_.targetProcess);
    std::wstring d = target + tr(L" 不在前台", L" is not in the foreground");
    if (!status_.foregroundExe.empty()) d += tr(L"（当前：", L" (current: ") + status_.foregroundExe + tr(L"）", L")");
    v = {tr(L"等待目标程序", L"Waiting for the target app"), d, theme_.warning};
  } else {
    const std::wstring keys =
        win::keyName(cfg_.hitKeys[0]) + (cfg_.hitKeys[1] ? L" / " + win::keyName(cfg_.hitKeys[1]) : L"");
    const bool aux = cfg_.auxZone && cfg_.aim.left >= kAuxZoneMinWidth;
    v = {tr(L"输出中", L"Active"),
         tap   ? tr(L"触屏模式，打击键：", L"Touch mode. Hit keys: ") + keys
         : aux ? tr(L"仅瞄准，辅助区打击键：", L"Aim only. Tap zone keys: ") + keys
               : std::wstring(tr(L"仅瞄准，用键盘打击", L"Aim only. Hit with the keyboard")),
         theme_.success, true};
  }
  return v;
}

std::wstring MainWindow::bannerText() const {
  if (!uiMessage_.empty()) return uiMessage_;
  return !status_.lastError.empty() ? status_.lastError : gestureError_;
}

std::wstring MainWindow::footerLine(int which) {
  if (which == 1) {
    auto pct = [](SampleRing& r) {
      std::vector<uint32_t> v = r.copy();
      return percentiles(v);
    };
    const Percentiles gap = pct(svc_.reportGap);
    const ServiceStatus st = svc_.status();
    std::wstring line = st.devicePresent ? st.device.summary() : std::wstring(tr(L"无触控板", L"No touchpad"));
    line += fmt(tr(L"，%llu 帧", L", %llu frames"), static_cast<unsigned long long>(st.frames));
    if (gap.n) line += fmt(tr(L"，报告间隔 p50 %.1f / p99 %.1f ms", L", report interval p50 %.1f / p99 %.1f ms"), gap.p50 / 10000.0, gap.p99 / 10000.0);
    if (st.droppedFrames) line += fmt(tr(L"，不完整帧 %llu", L", %llu incomplete frames"), static_cast<unsigned long long>(st.droppedFrames));
    if (st.mouseHook)
      line += fmt(tr(L"，已拦截触控板鼠标事件 %llu", L", %llu touchpad mouse events blocked"), static_cast<unsigned long long>(st.suppressedMouse));
    if (st.outputFailures) line += fmt(tr(L"，输出失败 %llu", L", %llu output failures"), static_cast<unsigned long long>(st.outputFailures));
    return line;
  }
  auto pct = [](SampleRing& r) {
    std::vector<uint32_t> v = r.copy();
    return percentiles(v);
  };
  const Percentiles mv = pct(svc_.latencyMove), hit = pct(svc_.latencyHit);
  std::wstring line = tr(L"软件路径延迟（Raw Input → SendInput 返回）", L"Software latency (Raw Input to SendInput return)");
  if (mv.n)
    line += fmt(tr(L"：移动 p50 %.0f / p95 %.0f / p99 %.0f µs（%zu 次）", L": move p50 %.0f / p95 %.0f / p99 %.0f µs (%zu samples)"), mv.p50 / 10.0, mv.p95 / 10.0, mv.p99 / 10.0, mv.n);
  else if (!hit.n)
    line += tr(L"：暂无样本", L": no samples yet");
  if (hit.n)
    line += fmt(tr(L"，打击 p50 %.0f / p95 %.0f µs（%zu 次）", L", hit p50 %.0f / p95 %.0f µs (%zu samples)"), hit.p50 / 10.0, hit.p95 / 10.0, hit.n);
  return line;
}

// ---------------------------------------------------------------------------------------------
// Painting

void MainWindow::paint() {
  if (offscreen_ || !gfx_.begin(hwnd_, uiDpi_)) return;
  paintBody();
  if (!gfx_.end()) invalidate();  // display driver reset or GPU removed: draw on a new target
}

void MainWindow::paintBody() {
  Gfx& g = gfx_;
  g.clear(theme_.bg);
  paintSidebar();
  paintMain();
  for (Widget* w : widgets_)
    if (w->visible) w->paint(g, theme_);
  if (gesturePanel_) paintGesturePanel();
}

bool MainWindow::renderOffscreen(HINSTANCE inst, const Offscreen& o) {
  inst_ = inst;
  offscreen_ = true;
  off_ = o;
  if (!gfx_.init()) return false;
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = proc;
  wc.hInstance = inst;
  wc.lpszClassName = L"Pad2TabOffscreen";
  RegisterClassExW(&wc);
  hwnd_ = CreateWindowExW(0, wc.lpszClassName, L"", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr, inst, this);
  if (!hwnd_) return false;
  layout();

  Com<IWICImagingFactory> wic;
  CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.put()));
  Com<IWICBitmap> bmp;
  const UINT pw = UINT(MulDiv(o.width, int(o.dpi), 96)), ph = UINT(MulDiv(o.height, int(o.dpi), 96));
  bool ok = false;
  if (wic && SUCCEEDED(wic->CreateBitmap(pw, ph, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, bmp.put()))) {
    Com<ID2D1RenderTarget> rt;
    const auto props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        float(o.dpi), float(o.dpi));
    if (SUCCEEDED(gfx_.factory()->CreateWicBitmapRenderTarget(bmp.get(), props, rt.put()))) {
      gfx_.beginOn(rt.get());
      paintBody();
      gfx_.end();
      ok = savePng(o.png.c_str(), bmp.get());
    }
  }
  DestroyWindow(hwnd_);
  return ok;
}

void MainWindow::paintSidebar() {
  Gfx& g = gfx_;
  const Theme& t = theme_;
  g.fill(sidebar_, t.sidebar);
  g.fill(rectF(sidebar_.right - 1, 0, sidebar_.right, H_), t.divider);

  // Brand.
  const float logo = 34;
  drawLogo(g.rt(), g.factory(), rectF(brand_.left, brand_.top + 1, brand_.left + logo, brand_.top + 1 + logo),
           logo * dipToPx());
  g.text(L"Pad2Tab", rectF(brand_.left + 46, brand_.top - 1, brand_.right, brand_.top + 21), 17, Weight::Semibold, t.text);
  g.text(tr(L"osu! 触控板绝对映射", L"Absolute touchpad mapping for osu!"), rectF(brand_.left + 46, brand_.top + 19, brand_.right, brand_.top + 37), 12,
         Weight::Regular, t.textMuted);

  // Status card.
  const StatusView sv = statusView();
  g.fillRound(statusCard_, 10, t.card);
  g.strokeRound(inflate(statusCard_, -0.5f, -0.5f), 10, t.cardBorder, 1);
  if (sv.live) g.fillRound(rectF(statusCard_.left, statusCard_.top, statusCard_.left + 4, statusCard_.bottom), 2, sv.color);
  const float dotY = (statusTitle_.top + statusTitle_.bottom) / 2;
  if (sv.live) g.fillCircle(statusTitle_.left + 5, dotY, 8, withAlpha(sv.color, 0.22f));
  g.fillCircle(statusTitle_.left + 5, dotY, 4.5f, sv.color);
  g.text(sv.title, rectF(statusTitle_.left + 18, statusTitle_.top, statusTitle_.right, statusTitle_.bottom), 16,
         Weight::Semibold, t.text);
  g.text(sv.detail, statusDetail_, 12.5f, Weight::Regular, t.textMuted, HAlign::Left, VAlign::Top, true);

  auto section = [&](const RectF& r, const wchar_t* s) { g.text(s, r, 12, Weight::Semibold, t.textMuted); };
  section(modeLabel_, tr(L"模式", L"Mode"));
  const bool tap = cfg_.mode == Mode::Touch;
  g.text(tap ? tr(L"在瞄准框落指即点击对应位置，按住可拖滑条。",
                L"Touch the aim box to click the matching spot on screen. Hold to drag sliders.")
             : tr(L"触控板只移动光标，用键盘或辅助打击区打击。",
                  L"The touchpad only moves the cursor. Hit with the keyboard or the tap zone."),
         modeDesc_, 12.5f, Weight::Regular, t.textMuted, HAlign::Left, VAlign::Top, true);

  section(keysLabel_, tr(L"按键", L"Keys"));
  g.text(tr(L"启停快捷键", L"On/off hotkey"), hotkeyLabel_, 13, Weight::Regular, t.text);
  g.text(hotkeyMessage_, hotkeyMsg_, 11.5f, Weight::Regular, hotkeyOk_ ? t.textFaint : t.warning, HAlign::Right);
  if (keysShown()) {
    g.text(tr(L"打击键", L"Hit keys"), hitLabel_, 13, Weight::Regular, t.text);
    const bool rec = hitKey1_.capturing() || hitKey2_.capturing();
    g.text(rec ? tr(L"按键盘键或点鼠标；Del 清空第二个键", L"Press a key or click. Del clears key 2")
               : tr(L"单点用第一个键，手指重叠时两键轮流", L"Taps use key 1; overlapping taps alternate"),
           hitHint_, 11.5f,
           Weight::Regular, t.textFaint, HAlign::Right);
  }
  section(targetLabel_, tr(L"目标程序", L"Target app"));
  g.text(tr(L"如 osu!; chrome，多个用 ; 分隔，留空表示任意程序", L"e.g. osu!; chrome. Leave empty for any app"), targetHint_, 11.5f, Weight::Regular, t.textFaint);
  section(deviceLabel_, tr(L"触控板设备", L"Touchpad"));
  if (footerNote_.top > device_.rc.bottom + 12)
    g.text(tr(L"设置保存在 %APPDATA%\\Pad2Tab", L"Settings are saved in %APPDATA%\\Pad2Tab"), footerNote_, 11, Weight::Regular, t.textFaint);
}

void MainWindow::paintCardHeader(const RectF& card, wchar_t glyph, const std::wstring& title,
                                 const std::vector<std::pair<Color, std::wstring>>& legend, bool hatchLast) {
  Gfx& g = gfx_;
  const Theme& t = theme_;
  g.fillRound(card, 12, t.card);
  g.strokeRound(inflate(card, -0.5f, -0.5f), 12, t.cardBorder, 1);
  float x = card.left + 16;
  if (g.hasIconFont()) {
    g.icon(glyph, rectF(x, card.top + 12, x + 18, card.top + 36), 15, t.textMuted);
    x += 26;
  }
  g.text(title, rectF(x, card.top + 12, card.right - 16, card.top + 36), 14, Weight::Semibold, t.text);
  // Legend, right aligned; dropped when it would run into the title (the preview labels remain).
  float legendW = 0;
  for (const auto& item : legend) legendW += g.measure(item.second, 11.5f, Weight::Regular) + 6 + 10 + 12;
  if (card.right - 16 - legendW < x + g.measure(title, 14, Weight::Semibold) + 12) return;
  float rx = card.right - 16;
  for (size_t i = legend.size(); i-- > 0;) {
    const float tw = g.measure(legend[i].second, 11.5f, Weight::Regular);
    g.text(legend[i].second, rectF(rx - tw, card.top + 12, rx, card.top + 36), 11.5f, Weight::Regular, t.textMuted);
    rx -= tw + 6;
    const RectF sw = rectF(rx - 10, card.top + 19, rx, card.top + 29);
    if (hatchLast && i + 1 == legend.size()) {
      g.fillRound(sw, 2, t.surface);
      g.hatch(sw, legend[i].first, 3, 1);
      g.strokeRound(sw, 2, t.surfaceEdge, 1);
    } else {
      g.fillRound(sw, 2, withAlpha(legend[i].first, 0.25f));
      g.strokeRound(sw, 2, legend[i].first, 1.2f);
    }
    rx -= 10 + 12;
  }
}

void MainWindow::paintMain() {
  Gfx& g = gfx_;
  const Theme& t = theme_;
  const bool tap = cfg_.mode == Mode::Touch;
  const bool d = dirty();

  g.text(tr(L"区域映射", L"Area mapping"), header_, 18, Weight::Semibold, t.text);

  const std::wstring banner = bannerText();
  if (!banner.empty() && height(banner_) > 0) {
    g.fillRound(banner_, 8, t.dangerSoft);
    g.strokeRound(inflate(banner_, -0.5f, -0.5f), 8, withAlpha(t.danger, 0.35f), 1);
    float x = banner_.left + 12;
    if (g.hasIconFont()) {
      g.icon(glyph::kWarning, rectF(x, banner_.top, x + 18, banner_.bottom), 14, t.danger);
      x += 26;
    }
    g.text(banner, rectF(x, banner_.top, banner_.right - 12, banner_.bottom), 12.5f, Weight::Regular, t.text);
  }

  // Cards.
  std::vector<std::pair<Color, std::wstring>> padLegend = {{t.accent, tr(L"瞄准框", L"Aim box")}};
  if (auxShown()) padLegend.push_back({t.aux, tr(L"辅助打击区", L"Tap zone")});
  if (tap) padLegend.push_back({t.hatch, tr(L"忽略", L"Ignored")});
  paintCardHeader(padCard_, glyph::kTouch, tr(L"触控板", L"Touchpad"), padLegend, tap);
  paintCardHeader(screenCard_, glyph::kMonitor, tr(L"屏幕", L"Screen"), {{t.accent, tr(L"目标区", L"Target")}}, false);

  // Captions.
  const NormRect& a = draftAim_;
  const double mmW = padMmW(), mmH = padMmH();
  std::wstring p1 = fmt(tr(L"瞄准框 %.1f × %.1f mm", L"Aim box %.1f × %.1f mm"), a.width() * mmW, a.height() * mmH);
  std::wstring p2 = fmt(tr(L"X %.0f–%.0f%%，Y %.0f–%.0f%%", L"X %.0f–%.0f%%, Y %.0f–%.0f%%"), a.left * 100, a.right * 100, a.top * 100, a.bottom * 100);
  if (auxShown())
    p2 += fmt(tr(L"，辅助区宽 %.1f mm", L", tap zone %.1f mm"), a.left * mmW);
  else if (tap)
    p2 += tr(L"，无辅助区", L", no tap zone");
  g.text(p1, rectF(padCaption_.left, padCaption_.top, padCaption_.right, padCaption_.top + 18), 13, Weight::Semibold, t.text);
  g.text(p2, rectF(padCaption_.left, padCaption_.top + 18, padCaption_.right, padCaption_.bottom), 12, Weight::Regular,
         t.textMuted);

  const PixelRect& sr = draftScreen_;
  const int mi = monitorIndexAt(sr.left + sr.width / 2.0, sr.top + sr.height / 2.0);
  std::wstring s1 = fmt(tr(L"目标 %d × %d px", L"Target %d × %d px"), sr.width, sr.height);
  std::wstring s2 = fmt(tr(L"起点 (%d, %d)", L"Origin (%d, %d)"), sr.left, sr.top);
  if (mi >= 0) s2 += fmt(tr(L"，显示器 %d", L", display %d"), mi + 1);
  const double padA = (a.width() * mmW) / std::max(1e-9, a.height() * mmH);
  const double scrA = double(sr.width) / std::max(1, sr.height);
  const double dev = std::fabs(padA / scrA - 1.0);
  g.text(s1, rectF(screenCaption_.left, screenCaption_.top, screenCaption_.right, screenCaption_.top + 18), 13,
         Weight::Semibold, t.text);
  g.text(s2, rectF(screenCaption_.left, screenCaption_.top + 18, screenCaption_.right, screenCaption_.bottom), 12,
         Weight::Regular, t.textMuted);
  if (dev > 0.02) {
    const std::wstring w = fmt(tr(L"比例偏差 %.0f%%", L"Aspect ratio off by %.0f%%"), dev * 100);
    g.text(w, rectF(screenCaption_.left, screenCaption_.top, screenCaption_.right, screenCaption_.top + 18), 12,
           Weight::Regular, t.warning, HAlign::Right);
  }

  // Unsaved-changes pill between the button groups.
  if (d && width(dirtyPill_) > 140) {
    const std::wstring txt = tr(L"有未保存的修改，输出已暂停", L"Unsaved changes, output paused");
    const float tw = g.measure(txt, 12, Weight::Medium) + 30;
    const RectF pill = rectF(dirtyPill_.right - tw, dirtyPill_.top + 4, dirtyPill_.right, dirtyPill_.bottom - 4);
    if (pill.left > dirtyPill_.left) {
      g.fillRound(pill, height(pill) / 2, t.warningSoft);
      g.fillCircle(pill.left + 13, (pill.top + pill.bottom) / 2, 3.5f, t.warning);
      g.text(txt, rectF(pill.left + 22, pill.top, pill.right - 8, pill.bottom), 12, Weight::Medium, t.text);
    }
  }

  // Footer statistics.
  g.text(footer1_, rectF(footer_.left, footer_.top, footer_.right, footer_.top + 16), 11.5f, Weight::Regular, t.textFaint);
  g.text(footer2_, rectF(footer_.left, footer_.top + 17, footer_.right, footer_.bottom), 11.5f, Weight::Regular, t.textFaint);
}

static void drawHandles(Gfx& g, const Theme& t, const RectF& r) {
  for (const auto& p : {D2D1::Point2F(r.left, r.top), D2D1::Point2F(r.right, r.top), D2D1::Point2F(r.left, r.bottom),
                        D2D1::Point2F(r.right, r.bottom)}) {
    g.fillCircle(p.x, p.y, 5, t.handle);
    g.strokeCircle(p.x, p.y, 5, t.accent, 2);
  }
}

void MainWindow::paintPad(Gfx& g, const Theme& t, const Xform& x) {
  const RectF pr = x.rect(RectD{0, 0, 1, 1});
  const NormRect& a = draftAim_;
  const bool tap = cfg_.mode == Mode::Touch;
  g.fillRound(pr, 10, t.surface);
  const RectF ar = x.rect(toRectD(a));
  const bool aux = auxShown();

  if (tap) {
    // Ignored in touch mode: everything outside the aim box and the aux strip.
    g.pushClip(pr);
    for (const RectD& r : {RectD{a.left, 0, 1, a.top}, RectD{a.left, a.bottom, 1, 1}, RectD{a.right, a.top, 1, a.bottom},
                           RectD{0, 0, aux ? 0 : a.left, 1}})
      if (r.w() > 0 && r.h() > 0) g.hatch(x.rect(r), t.hatch, 7, 1);
    g.popClip();
  }
  if (aux) {
    const RectF zr = inflate(x.rect(RectD{0, 0, a.left, 1}), -3, -3);
    g.fillRound(zr, 7, t.auxSoft);
    g.strokeRound(zr, 7, withAlpha(t.aux, 0.8f), 1.5f);
    const std::wstring label = tr(L"辅助打击区", L"Tap zone");
    const float tw = g.measure(label, 12.5f, Weight::Semibold);
    if (tw + 12 < width(zr)) {
      g.text(label, zr, 12.5f, Weight::Semibold, t.auxText, HAlign::Center);
    } else if (width(zr) > 18) {
      // Narrow strip: vertical label.
      D2D1_MATRIX_3X2_F old;
      g.rt()->GetTransform(&old);
      const D2D1_POINT_2F c = D2D1::Point2F((zr.left + zr.right) / 2, (zr.top + zr.bottom) / 2);
      g.rt()->SetTransform(D2D1::Matrix3x2F::Rotation(-90, c) * old);
      g.text(label, rectF(c.x - height(zr) / 2, c.y - 10, c.x + height(zr) / 2, c.y + 10), 12, Weight::Semibold,
             t.auxText, HAlign::Center);
      g.rt()->SetTransform(old);
    }
  }
  g.strokeRound(inflate(pr, -0.5f, -0.5f), 10, t.surfaceEdge, 1);

  g.fillRound(ar, 6, t.accentSoft);
  g.strokeRound(ar, 6, t.accent, 2);
  const double mmW = padMmW(), mmH = padMmH();
  if (width(ar) > 70 && height(ar) > 40) {
    const RectF top = rectF(ar.left, (ar.top + ar.bottom) / 2 - 18, ar.right, (ar.top + ar.bottom) / 2);
    const RectF bot = rectF(ar.left, (ar.top + ar.bottom) / 2, ar.right, (ar.top + ar.bottom) / 2 + 18);
    g.text(tr(L"瞄准框", L"Aim box"), top, 13, Weight::Semibold, t.accent, HAlign::Center);
    g.text(fmt(L"%.0f × %.0f mm", a.width() * mmW, a.height() * mmH), bot, 12, Weight::Regular, t.accent, HAlign::Center);
  }
  if (!dragging_ || padView_.interacting()) drawHandles(g, t, ar);

  if (!status_.devicePresent) {
    g.text(tr(L"未找到精确式触控板", L"No precision touchpad found"), rectF(pr.left, pr.bottom - 28, pr.right, pr.bottom - 6), 12.5f, Weight::Semibold,
           t.danger, HAlign::Center);
    return;
  }
  const PadRange& range = status_.device.range;
  for (size_t i = 0; i < live_.count; ++i) {
    const ContactView& c = live_.contacts[i];
    const D2D1_POINT_2F p = x.pt(normalizeX(range, c.rawX), normalizeY(range, c.rawY));
    Color col = t.textFaint;
    if (c.role == Role::Aim) col = t.accent;
    if (c.role == Role::Aux) col = t.aux;
    if (c.active) {
      g.fillCircle(p.x, p.y, 15, withAlpha(col, 0.18f));
      g.fillCircle(p.x, p.y, 8, col);
      g.strokeCircle(p.x, p.y, 8, t.card, 2);
    } else {
      g.strokeCircle(p.x, p.y, 8, col, 2);
    }
  }
}

void MainWindow::paintScreen(Gfx& g, const Theme& t, const Xform& x) {
  for (size_t i = 0; i < mons_.size(); ++i) {
    const MonitorInfo& m = mons_[i];
    const RectF r = inflate(x.rect(toRectD(m.rect)), -1.5f, -1.5f);
    g.fillRound(r, 6, t.monitor);
    g.strokeRound(r, 6, t.monitorEdge, 1);
  }
  const RectF tr = x.rect(toRectD(draftScreen_));
  g.fillRound(tr, 4, t.accentSoft);
  g.strokeRound(tr, 4, t.accent, 2);
  for (size_t i = 0; i < mons_.size(); ++i) {
    const MonitorInfo& m = mons_[i];
    const RectF r = inflate(x.rect(toRectD(m.rect)), -10, -8);
    g.text(fmt(p2t::tr(L"%zu：%d × %d，%u%%%ls", L"%zu: %d × %d, %u%%%ls"), i + 1, m.rect.width, m.rect.height,
               m.dpi * 100 / 96, m.primary ? p2t::tr(L"，主屏", L", primary") : L""),
           rectF(r.left, r.top, r.right, r.top + 16), 11.5f, Weight::Medium, t.textMuted);
  }
  if (width(tr) > 60 && height(tr) > 24)
    g.text(fmt(L"%d × %d", draftScreen_.width, draftScreen_.height), tr, 13, Weight::Semibold, t.accent, HAlign::Center);
  if (!dragging_ || screenView_.interacting()) drawHandles(g, t, tr);
  if (live_.hasPoint && !dirty() && !dragging_) {
    const D2D1_POINT_2F p = x.pt(live_.point.x + 0.5, live_.point.y + 0.5);
    g.strokeCircle(p.x, p.y, 7, t.card, 4);
    g.strokeCircle(p.x, p.y, 7, t.danger, 2);
    g.line(p.x - 12, p.y, p.x - 4, p.y, t.danger, 1.5f);
    g.line(p.x + 4, p.y, p.x + 12, p.y, t.danger, 1.5f);
    g.line(p.x, p.y - 12, p.x, p.y - 4, t.danger, 1.5f);
    g.line(p.x, p.y + 4, p.x, p.y + 12, t.danger, 1.5f);
  }
}

}  // namespace p2t
