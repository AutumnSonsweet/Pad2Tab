// Custom-drawn controls for the panel. Each widget lives in the main window's DIP coordinate
// space; the window routes mouse, keyboard and animation ticks to them.
#pragma once
#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "app/gfx.h"
#include "app/theme.h"
#include "core/rect_edit.h"

namespace p2t {

class Host {
 public:
  virtual ~Host() = default;
  virtual void invalidate() = 0;
  virtual void animate() = 0;  // ensure animation ticks are running
  virtual HWND window() const = 0;
  virtual float dipToPx() const = 0;
  virtual Gfx& gfx() = 0;
  virtual const Theme& theme() const = 0;
};

class Widget {
 public:
  virtual ~Widget() = default;
  RectF rc{};
  bool visible = true;
  bool enabled = true;
  bool hover = false, pressed = false, focused = false;
  Host* host = nullptr;
  static inline bool showFocus = false;  // focus rings only after keyboard navigation

  virtual void paint(Gfx& g, const Theme& t) = 0;
  virtual bool focusable() const { return false; }
  virtual bool hit(float x, float y) const { return contains(rc, x, y); }
  virtual void mouseDown(float, float) {}
  virtual void mouseMove(float, float) {}
  virtual void mouseUp(float, float, bool /*inside*/) {}
  virtual void doubleClick(float x, float y) { mouseDown(x, y); }
  virtual bool key(UINT /*vk*/) { return false; }  // key down while focused; true = handled
  virtual bool keyUp(UINT /*vk*/) { return false; }
  virtual bool chr(wchar_t) { return false; }
  virtual bool rightClick(float, float) { return false; }  // right button released; true = handled
  virtual LPCWSTR cursor(float, float) const { return IDC_ARROW; }
  virtual bool tick(float /*dt*/) { return false; }  // true while still animating
  virtual void focusChanged() {}
  virtual void cancel() {}  // Esc or capture lost while interacting
  virtual bool interacting() const { return false; }
  // Takes typed text: gets key repeats and the input method (IME). Other widgets get neither.
  virtual bool textInput() const { return false; }

 protected:
  void invalidate() {
    if (host) host->invalidate();
  }
  void animate() {
    if (host) host->animate();
  }
};

// Animated approach of `v` to `target` (exponential, ~120 ms). Returns true while moving.
bool approach(float& v, float target, float dt, float speed = 18.0f);

void drawFocusRing(Gfx& g, const Theme& t, const RectF& r, float radius);

// Switch; with a label the switch sits at the left of rc and the label follows (both clickable).
// With a detail as well, the label and a muted detail line are stacked next to the switch.
class Toggle : public Widget {
 public:
  bool on = false;
  std::wstring label;
  std::wstring detail;
  std::function<void(bool)> onChange;
  void paint(Gfx& g, const Theme& t) override;
  bool focusable() const override { return true; }
  void mouseUp(float, float, bool inside) override;
  bool key(UINT vk) override;
  bool tick(float dt) override;
  void set(bool v);
  float preferredWidth(Gfx& g) const;

 private:
  RectF switchRect() const;
  float anim_ = 0;
};

class Segmented : public Widget {
 public:
  struct Option {
    std::wstring label;
    wchar_t glyph = 0;
  };
  std::vector<Option> options;
  int selected = 0;
  std::function<void(int)> onChange;
  void paint(Gfx& g, const Theme& t) override;
  bool focusable() const override { return true; }
  void mouseMove(float x, float y) override;
  void mouseUp(float x, float y, bool inside) override;
  bool key(UINT vk) override;
  bool tick(float dt) override;
  void select(int i);

 private:
  int indexAt(float x) const;
  float anim_ = -1;
  int hoverIndex_ = -1;
};

class Button : public Widget {
 public:
  enum class Style { Primary, Secondary, Subtle };
  std::wstring label;
  wchar_t glyph = 0;
  Style style = Style::Secondary;
  std::function<void()> onClick;
  void paint(Gfx& g, const Theme& t) override;
  bool focusable() const override { return true; }
  void mouseUp(float, float, bool inside) override;
  bool key(UINT vk) override;
  float preferredWidth(Gfx& g) const;
};

// Click, then press a key (with modifiers when allowed). Esc cancels.
class KeyField : public Widget {
 public:
  bool allowModifiers = true;
  bool allowMouse = false;  // while recording, a left / right click in the field records that button
  bool allowClear = false;  // while recording, Backspace / Delete records "none" (vk 0)
  uint32_t mods = 0, vk = 0;  // shown value (kMod* bits)
  std::function<void(uint32_t mods, uint32_t vk)> onCapture;
  void paint(Gfx& g, const Theme& t) override;
  bool focusable() const override { return true; }
  void mouseUp(float, float, bool inside) override;
  bool key(UINT vk) override;
  bool keyUp(UINT vk) override;
  void focusChanged() override;
  bool rightClick(float x, float y) override;
  void cancel() override { capturing_ = false; }
  bool interacting() const override { return capturing_; }
  bool capturing() const { return capturing_; }

 private:
  void finishCapture(uint32_t m, uint32_t k);
  bool capturing_ = false;
  uint32_t liveMods_ = 0;
};

class TextField : public Widget {
 public:
  std::wstring text;
  std::wstring placeholder;
  std::function<void(const std::wstring&)> onCommit;
  void paint(Gfx& g, const Theme& t) override;
  bool focusable() const override { return true; }
  void mouseDown(float x, float y) override;
  void mouseMove(float x, float y) override;
  void doubleClick(float, float) override;
  bool key(UINT vk) override;
  bool chr(wchar_t c) override;
  LPCWSTR cursor(float, float) const override { return IDC_IBEAM; }
  bool tick(float dt) override;
  void focusChanged() override;
  bool textInput() const override { return true; }
  void setText(const std::wstring& s);

 private:
  size_t indexAt(float x);
  float caretX(size_t i);
  void insert(const std::wstring& s);
  void eraseSelection();
  void commit();
  void ensureCaretVisible();
  size_t caret_ = 0, anchor_ = 0;
  float scroll_ = 0;
  float blink_ = 0;
  bool dragging_ = false;
  std::wstring committed_;
};

class Dropdown : public Widget {
 public:
  std::vector<std::wstring> items;
  int selected = -1;
  std::wstring placeholder;
  std::function<void(int)> onChange;
  void paint(Gfx& g, const Theme& t) override;
  bool focusable() const override { return true; }
  void mouseUp(float, float, bool inside) override;
  bool key(UINT vk) override;

 private:
  void open();
};

// Maps a model rectangle (world) into a widget area, preserving a display aspect.
struct Xform {
  double ox = 0, oy = 0, sx = 1, sy = 1;  // view = o + model * s
  D2D1_POINT_2F pt(double x, double y) const { return D2D1::Point2F(float(ox + x * sx), float(oy + y * sy)); }
  RectF rect(const RectD& r) const {
    return rectF(float(ox + r.l * sx), float(oy + r.t * sy), float(ox + r.r * sx), float(oy + r.b * sy));
  }
  void toModel(double vx, double vy, double& x, double& y) const {
    x = (vx - ox) / sx;
    y = (vy - oy) / sy;
  }
};

// Preview with one editable rectangle: drag on empty space to draw, drag inside to move, drag an
// edge or corner to resize, Esc cancels the drag.
class RectEditor : public Widget {
 public:
  std::function<RectD()> world;
  std::function<double()> displayAspect;
  std::function<RectD()> getRect;
  std::function<void(const RectD&, bool done)> setRect;
  std::function<RectD(double, double)> boundsAt;
  std::function<void(Gfx&, const Theme&, const Xform&)> paintContent;
  std::function<void(double, double)> onDoubleClick;
  std::function<bool()> editable;
  std::function<double()> lockAspect;  // width / height in model units; 0 = free
  double minW = 0.01, minH = 0.01;
  float margin = 14;

  void paint(Gfx& g, const Theme& t) override;
  void mouseDown(float x, float y) override;
  void mouseMove(float x, float y) override;
  void mouseUp(float, float, bool) override;
  void doubleClick(float x, float y) override;
  LPCWSTR cursor(float x, float y) const override;
  void cancel() override;
  bool interacting() const override { return drag_ != Drag::None; }
  Xform xform() const;

 private:
  enum class Drag { None, Create, Edit };
  bool canEdit() const { return enabled && getRect && (!editable || editable()); }
  void finish(bool commit);
  Drag drag_ = Drag::None;
  Hit hit_ = Hit::None;
  RectD start_{}, bounds_{}, current_{};
  double x0_ = 0, y0_ = 0;
};

}  // namespace p2t
