// The settings panel: a custom-drawn (Direct2D) window with the enable switch, mode, keys, target
// app, device, and the two region previews. The panel only edits configuration; the input
// thread consumes settings snapshots.
#pragma once
#include <windows.h>

#include <string>
#include <vector>

#include "app/gfx.h"
#include "app/theme.h"
#include "app/widgets.h"
#include "core/config.h"
#include "core/i18n.h"
#include "platform/gesture_guard.h"
#include "platform/input_service.h"
#include "platform/monitors.h"

namespace p2t {

class MainWindow : public Host {
 public:
  bool create(HINSTANCE inst, int show);

  // Renders the panel into a PNG without showing a window or starting input (docs, UI checks).
  struct Offscreen {
    std::wstring png;
    int width = 1100, height = 680;  // DIPs
    UINT dpi = 96;
    int dark = -1;  // -1 = follow system
    int mode = -1;  // -1 = saved, 0 = aim only, 1 = tap hit
    bool enabled = false;
    bool demo = false;  // sample contacts in the previews
    bool defaults = false;  // built-in settings instead of the user's config.ini
    bool gestures = false;  // gesture panel open
    int lang = -1;  // -1 = saved or system, 0 = Chinese, 1 = English
  };
  bool renderOffscreen(HINSTANCE inst, const Offscreen& o);
  HWND hwnd() const { return hwnd_; }

  // Host
  void invalidate() override;
  void animate() override;
  HWND window() const override { return hwnd_; }
  float dipToPx() const override { return float(uiDpi_) / 96.0f; }
  Gfx& gfx() override { return gfx_; }
  const Theme& theme() const override { return theme_; }

 private:
  static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l);
  static void onCrash(void* self);  // crash handler thread: release keys, restore gestures
  LRESULT handle(UINT m, WPARAM w, LPARAM l);

  void onCreate();
  void setScale(UINT dpi, double zoom);
  void setupWidgets();
  void setTexts();  // labels in the current language
  void layout();
  void applyTheme();
  void paint();
  void paintBody();
  void paintSidebar();
  void paintMain();
  void paintPad(Gfx& g, const Theme& t, const Xform& x);
  void paintScreen(Gfx& g, const Theme& t, const Xform& x);
  void paintCardHeader(const RectF& card, wchar_t glyph, const std::wstring& title,
                       const std::vector<std::pair<Color, std::wstring>>& legend, bool hatchLast);

  // input routing
  Widget* widgetAt(float x, float y) const;
  void setFocus(Widget* w);
  void focusNext(bool backwards);
  void onMouseDown(float x, float y, bool dbl);
  void onMouseMove(float x, float y);
  void onMouseUp(float x, float y);
  void onAnimTimer();

  // behaviour
  void onServiceStatus();
  // Notification-area icon: the window minimizes to it instead of the taskbar.
  void addTrayIcon();
  void updateTray();
  void onTray(UINT event, POINT anchor);
  void showPanel();
  void onLiveTimer();
  bool inFront() const;
  void refreshFooter();
  void refreshDevices();
  void refreshMonitors();
  void setEnabled(bool on);
  void setMode(Mode m);
  void setAuxZone(bool on);
  void setAspectLock(bool on);
  void setLanguage(Lang lang);
  void setBlockGestures(uint32_t groups);
  void syncGestureWidgets();
  void openGesturePanel(bool keyboard);
  void closeGesturePanel();
  void paintGesturePanel();
  void syncGestures();
  bool registerHotkey(uint32_t mods, uint32_t vk, std::wstring& message);
  void onHotkeyCaptured(uint32_t mods, uint32_t vk);
  void onHitKeyCaptured(int index, uint32_t vk);
  void applyTarget(const std::wstring& text);
  void save();
  void showMessage(const std::wstring& text, bool untilBlur = false);
  void pushSettings();
  bool dirty() const;
  void updatePause();
  void editChanged();
  void ensureDefaults();
  PixelRect savedScreenAbs() const;
  double padAspect() const;
  double padMmW() const;
  double padMmH() const;
  double aimNormAspect() const;  // aim box aspect (pad-normalised units) matching the target
  void refitAim();               // aspect lock: reshape the draft aim box to the target's aspect
  bool keysShown() const;        // Pad2Tab presses hit keys in the current mode / aux setting
  bool auxShown() const;         // the aux strip exists for the draft aim box
  int monitorIndexAt(double x, double y) const;

  struct StatusView {
    std::wstring title, detail;
    Color color;
    bool live = false;
  };
  StatusView statusView() const;
  std::wstring bannerText() const;
  std::wstring footerLine(int which);

  HWND hwnd_ = nullptr;
  HINSTANCE inst_ = nullptr;
  bool offscreen_ = false;
  Offscreen off_{};
  UINT dpi_ = 96;    // the monitor's DPI (window frame)
  double zoom_ = 1;  // content scale on top of it, below 1 on screens too small for the panel
  UINT uiDpi_ = 96;  // dpi_ * zoom_: what the content is drawn and laid out at
  Gfx gfx_;
  Theme theme_ = lightTheme();
  float W_ = 0, H_ = 0;  // client size in DIPs

  // widgets
  Toggle toggle_, auxToggle_, gestureToggle_, aspectToggle_;
  Button gestureMore_;  // opens the gesture panel
  // Gesture panel: a card over the window with one switch per GestureGroup, closed by Esc or a
  // click outside it.
  bool gesturePanel_ = false;
  Toggle gestureRows_[4];
  RectF panel_, panelTitle_, panelSub_, panelNote_;
  Segmented mode_;
  KeyField hotkey_, hitKey1_, hitKey2_;
  TextField target_;
  Dropdown device_;
  RectEditor padView_, screenView_;
  Button btnReset_, btnRevert_, btnSave_;
  Button langBtn_;  // switches between Chinese and English
  std::vector<Widget*> widgets_;  // tab order
  Widget* hover_ = nullptr;
  Widget* captured_ = nullptr;
  Widget* focus_ = nullptr;
  bool trackingLeave_ = false;
  bool animating_ = false;
  int64_t lastAnimQpc_ = 0;

  // layout (DIPs)
  RectF sidebar_{}, brand_{}, statusCard_{}, statusTitle_{}, statusDetail_{};
  RectF modeLabel_{}, modeDesc_{}, keysLabel_{}, hotkeyLabel_{}, hotkeyMsg_{}, hitLabel_{}, hitHint_{};
  RectF targetLabel_{}, targetHint_{}, deviceLabel_{}, footerNote_{};
  RectF header_{}, banner_{}, padCard_{}, screenCard_{}, padCaption_{}, screenCaption_{}, footer_{}, dirtyPill_{};

  // state
  InputService svc_;
  AppConfig cfg_{};
  NormRect draftAim_{};
  PixelRect draftScreen_{};
  std::vector<MonitorInfo> mons_;
  PixelRect vd_{};
  std::vector<TouchpadInfo> devices_;
  ServiceStatus status_{};
  LiveView live_{};
  uint64_t liveFrames_ = 0;
  bool enabled_ = false;
  bool pausedSent_ = false;
  bool dragging_ = false;
  int hotkeyId_ = 0;  // 0 = none registered, else 1 or 2
  uint32_t hotkeyMods_ = 0, hotkeyVk_ = 0;
  std::wstring hotkeyMessage_;
  bool hotkeyOk_ = true;
  std::wstring uiMessage_;
  bool messageUntilBlur_ = false;
  std::wstring saveError_;  // the last failed save's message, until a save succeeds
  GestureGuard gestures_{gestureBackupPath()};
  std::wstring gestureError_;
  bool syncingGestures_ = false, gesturesAgain_ = false;
  std::wstring footer1_, footer2_;

  // tray
  UINT taskbarCreated_ = 0;  // Explorer (re)started: the icon must be added again
  bool trayAdded_ = false;
  HICON trayIcon_ = nullptr;
  std::wstring trayTip_;
};

}  // namespace p2t
