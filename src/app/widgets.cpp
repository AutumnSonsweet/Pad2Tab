#include "app/widgets.h"

#include <algorithm>
#include <cmath>

#include "core/hotkey_rules.h"
#include "core/i18n.h"
#include "platform/win_util.h"

namespace p2t {

namespace glyph {
constexpr wchar_t kChevronDown = 0xE70D;
constexpr wchar_t kKeyboard = 0xE765;
}  // namespace glyph

bool approach(float& v, float target, float dt, float speed) {
  const float d = target - v;
  if (std::fabs(d) < 0.002f) {
    v = target;
    return false;
  }
  v += d * std::min(1.0f, dt * speed);
  return true;
}

void drawFocusRing(Gfx& g, const Theme& t, const RectF& r, float radius) {
  if (!Widget::showFocus) return;
  g.strokeRound(inflate(r, 3, 3), radius + 3, t.focusRing, 1.5f);
}

static Color controlFill(const Theme& t, const Widget& w) {
  if (!w.enabled) return t.control;
  if (w.pressed) return t.controlPressed;
  if (w.hover) return t.controlHover;
  return t.control;
}

// ---------------------------------------------------------------------------------------------
// Toggle

void Toggle::set(bool v) {
  on = v;
  animate();
  invalidate();
}

bool Toggle::tick(float dt) { return approach(anim_, on ? 1.0f : 0.0f, dt); }

RectF Toggle::switchRect() const {
  if (label.empty() && detail.empty()) return rc;
  const float cy = (rc.top + rc.bottom) / 2;
  return rectF(rc.left, cy - 10, rc.left + 38, cy + 10);
}

float Toggle::preferredWidth(Gfx& g) const {
  return label.empty() ? width(rc) : 38 + 10 + g.measure(label, 13, Weight::Regular) + 2;
}

void Toggle::paint(Gfx& g, const Theme& t) {
  const RectF sr = switchRect();
  const float h = height(sr), w = width(sr), r = h / 2;
  const float a = anim_;
  const Color fill = mix(t.toggleOff, hover ? t.accentHover : t.accent, a);
  g.fillRound(sr, r, enabled ? fill : withAlpha(fill, 0.4f));  // disabled: the same state, faded
  if (a < 0.999f) g.strokeRound(inflate(sr, -0.5f, -0.5f), r - 0.5f, withAlpha(t.toggleOffBorder, 1 - a), 1.0f);
  const float knob = (pressed ? 0.62f : hover ? 0.56f : 0.50f) * h * 0.5f + a * h * 0.08f;
  const float cx = sr.left + r + (w - 2 * r) * a;
  g.fillCircle(cx, sr.top + r, knob, mix(t.knobOff, t.onAccent, a));
  if (!label.empty() && detail.empty())
    g.text(label, rectF(sr.right + 10, rc.top, rc.right, rc.bottom), 13, Weight::Regular, enabled ? t.text : t.textFaint);
  if (!label.empty() && !detail.empty()) {
    const float cy = (rc.top + rc.bottom) / 2;
    g.text(label, rectF(sr.right + 12, cy - 19, rc.right, cy), 13, Weight::Regular, enabled ? t.text : t.textFaint,
           HAlign::Left, VAlign::Bottom);
    g.text(detail, rectF(sr.right + 12, cy + 2, rc.right, cy + 20), 11.5f, Weight::Regular,
           enabled ? t.textMuted : t.textFaint, HAlign::Left, VAlign::Top);
  }
  if (focused) drawFocusRing(g, t, sr, r);
}

void Toggle::mouseUp(float, float, bool inside) {
  if (inside && enabled && onChange) onChange(!on);
}

bool Toggle::key(UINT vk) {
  if (vk == VK_SPACE || vk == VK_RETURN) {
    if (enabled && onChange) onChange(!on);
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------------------------
// Segmented

int Segmented::indexAt(float x) const {
  if (options.empty()) return -1;
  const float w = width(rc) / float(options.size());
  return std::clamp(int((x - rc.left) / w), 0, int(options.size()) - 1);
}

void Segmented::select(int i) {
  selected = i;
  animate();
  invalidate();
}

bool Segmented::tick(float dt) {
  if (anim_ < 0) anim_ = float(selected);
  return approach(anim_, float(selected), dt);
}

void Segmented::paint(Gfx& g, const Theme& t) {
  if (options.empty()) return;
  if (anim_ < 0) anim_ = float(selected);
  const float r = 8;
  g.fillRound(rc, r, t.control);
  g.strokeRound(inflate(rc, -0.5f, -0.5f), r, t.controlBorder, 1);
  const float w = width(rc) / float(options.size());
  const RectF pill = rectF(rc.left + 3 + anim_ * w, rc.top + 3, rc.left + (anim_ + 1) * w - 3, rc.bottom - 3);
  g.fillRound(pill, r - 2.5f, t.accent);
  for (size_t i = 0; i < options.size(); ++i) {
    const RectF cell = rectF(rc.left + float(i) * w, rc.top, rc.left + float(i + 1) * w, rc.bottom);
    const float sel = std::max(0.0f, 1.0f - std::fabs(anim_ - float(i)));
    if (int(i) == hoverIndex_ && int(i) != selected && hover) {
      g.fillRound(inflate(cell, -3, -3), r - 2.5f, withAlpha(t.text, 0.05f));
    }
    const Color c = mix(t.text, t.onAccent, sel);
    const std::wstring& label = options[i].label;
    const float tw = g.measure(label, 13, Weight::Semibold);
    float x = (cell.left + cell.right - tw) / 2;
    if (options[i].glyph && g.hasIconFont()) {
      x += 10;
      g.icon(options[i].glyph, rectF(x - 24, cell.top, x - 4, cell.bottom), 14, c);
    }
    g.text(label, rectF(x, cell.top, cell.right - 2, cell.bottom), 13, Weight::Semibold, c);
  }
  if (focused) drawFocusRing(g, t, rc, r);
}

void Segmented::mouseMove(float x, float) {
  const int i = indexAt(x);
  if (i != hoverIndex_) {
    hoverIndex_ = i;
    invalidate();
  }
}

void Segmented::mouseUp(float x, float, bool inside) {
  const int i = indexAt(x);
  if (inside && enabled && i >= 0 && i != selected && onChange) onChange(i);
}

bool Segmented::key(UINT vk) {
  int i = selected;
  if (vk == VK_LEFT) i = std::max(0, i - 1);
  else if (vk == VK_RIGHT) i = std::min(int(options.size()) - 1, i + 1);
  else return false;
  if (i != selected && onChange) onChange(i);
  return true;
}

// ---------------------------------------------------------------------------------------------
// Button

float Button::preferredWidth(Gfx& g) const {
  if (label.empty()) return 28;  // icon only
  return g.measure(label, 13, Weight::Semibold) + 32 + (glyph && g.hasIconFont() ? 22 : 0);
}

void Button::paint(Gfx& g, const Theme& t) {
  const float r = 6;
  Color fill, fg, border{0, 0, 0, 0};
  switch (style) {
    case Style::Primary:
      fill = !enabled ? t.controlPressed : pressed ? t.accentPressed : hover ? t.accentHover : t.accent;
      fg = enabled ? t.onAccent : t.textFaint;
      break;
    case Style::Secondary:
      fill = controlFill(t, *this);
      fg = enabled ? t.text : t.textFaint;
      border = t.controlBorder;
      break;
    case Style::Subtle:
      fill = !enabled ? Color{0, 0, 0, 0} : pressed ? withAlpha(t.text, 0.08f) : hover ? withAlpha(t.text, 0.05f)
                                                                                        : Color{0, 0, 0, 0};
      fg = enabled ? t.text : t.textFaint;
      break;
  }
  g.fillRound(rc, r, fill);
  if (border.a > 0) g.strokeRound(inflate(rc, -0.5f, -0.5f), r, border, 1);
  const float tw = g.measure(label, 13, Weight::Semibold);
  const bool withGlyph = glyph && g.hasIconFont();
  const float total = label.empty() ? (withGlyph ? 16.0f : 0.0f) : tw + (withGlyph ? 22 : 0);
  float x = (rc.left + rc.right - total) / 2;
  if (withGlyph) {
    g.icon(glyph, rectF(x, rc.top, x + 16, rc.bottom), 14, style == Style::Primary ? fg : enabled ? t.textMuted : fg);
    x += 22;
  }
  g.text(label, rectF(x, rc.top, rc.right, rc.bottom), 13, Weight::Semibold, fg);
  if (focused) drawFocusRing(g, t, rc, r);
}

void Button::mouseUp(float, float, bool inside) {
  if (inside && enabled && onClick) onClick();
}

bool Button::key(UINT vk) {
  if (vk == VK_SPACE || vk == VK_RETURN) {
    if (enabled && onClick) onClick();
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------------------------
// KeyField

static uint32_t heldModifiers() {
  uint32_t m = 0;
  if (GetKeyState(VK_CONTROL) & 0x8000) m |= kModCtrl;
  if (GetKeyState(VK_SHIFT) & 0x8000) m |= kModShift;
  if (GetKeyState(VK_MENU) & 0x8000) m |= kModAlt;
  if ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) m |= kModWin;
  return m;
}

static std::vector<std::wstring> keyChips(uint32_t mods, uint32_t vk, bool partial) {
  std::vector<std::wstring> v;
  if (mods & kModCtrl) v.push_back(L"Ctrl");
  if (mods & kModShift) v.push_back(L"Shift");
  if (mods & kModAlt) v.push_back(L"Alt");
  if (mods & kModWin) v.push_back(L"Win");
  if (vk == VK_LBUTTON) v.push_back(tr(L"左键", L"LMB"));  // short forms fit the narrow hit key fields
  else if (vk == VK_RBUTTON) v.push_back(tr(L"右键", L"RMB"));
  else if (vk == VK_MBUTTON) v.push_back(tr(L"中键", L"MMB"));
  else if (vk) v.push_back(win::keyName(vk));
  else if (partial) v.push_back(L"…");
  return v;
}

void KeyField::paint(Gfx& g, const Theme& t) {
  const float r = 6;
  g.fillRound(rc, r, controlFill(t, *this));
  if (capturing_) {
    g.strokeRound(inflate(rc, -1, -1), r - 1, t.controlBorderFocus, 2);
  } else {
    g.strokeRound(inflate(rc, -0.5f, -0.5f), r, t.controlBorder, 1);
  }
  const RectF inner = inflate(rc, -8, -5);
  if (capturing_ && liveMods_ == 0) {
    g.text(allowModifiers ? tr(L"按下组合键…", L"Press keys…") : width(rc) < 130 ? tr(L"按键…", L"Press…") : tr(L"按下一个键…", L"Press a key…"),
           inflate(rc, -10, 0), 12.5f,
           Weight::Regular, t.accent);
  } else {
    const auto chips = capturing_ ? keyChips(liveMods_, 0, true) : keyChips(mods, vk, false);
    float x = inner.left;
    for (size_t i = 0; i < chips.size(); ++i) {
      const float tw = g.measure(chips[i], 12, Weight::Semibold);
      const RectF chip = rectF(x, inner.top, std::min(inner.right - 18, x + tw + 14), inner.bottom);
      if (chip.right <= chip.left) break;
      g.fillRound(chip, 4, t.dark ? withAlpha(t.text, 0.08f) : withAlpha(t.text, 0.06f));
      g.strokeRound(inflate(chip, -0.5f, -0.5f), 4, withAlpha(t.text, 0.12f), 1);
      g.text(chips[i], chip, 12, Weight::Semibold, capturing_ ? t.accent : t.text, HAlign::Center);
      x = chip.right + 4;
    }
    if (chips.empty()) g.text(allowClear ? tr(L"无", L"None") : tr(L"未设置", L"Not set"), inner, 12.5f, Weight::Regular, t.textFaint);
  }
  if (g.hasIconFont())
    g.icon(glyph::kKeyboard, rectF(rc.right - 26, rc.top, rc.right - 6, rc.bottom), 14,
           capturing_ ? t.accent : t.textFaint);
  if (focused && !capturing_) drawFocusRing(g, t, rc, r);
}

void KeyField::finishCapture(uint32_t m, uint32_t k) {
  capturing_ = false;
  liveMods_ = 0;
  invalidate();
  if (onCapture) onCapture(m, k);
}

bool KeyField::rightClick(float x, float y) {
  if (!capturing_ || !allowMouse || !hit(x, y)) return false;
  finishCapture(0, VK_RBUTTON);
  return true;
}

void KeyField::mouseUp(float, float, bool inside) {
  if (!inside || !enabled) return;
  if (capturing_ && allowMouse) {
    finishCapture(0, VK_LBUTTON);  // the second click while recording is the left button itself
    return;
  }
  capturing_ = !capturing_;
  liveMods_ = 0;
  invalidate();
}

bool KeyField::key(UINT k) {
  if (!capturing_) {
    if (k == VK_SPACE || k == VK_RETURN) {
      capturing_ = true;
      liveMods_ = 0;
      invalidate();
      return true;
    }
    return false;
  }
  if (k == VK_ESCAPE) {
    capturing_ = false;
    invalidate();
    return true;
  }
  if (allowClear && (k == VK_BACK || k == VK_DELETE)) {
    finishCapture(0, 0);
    return true;
  }
  if (isModifierVk(k)) {
    liveMods_ = allowModifiers ? heldModifiers() : 0;
    invalidate();
    return true;
  }
  finishCapture(allowModifiers ? heldModifiers() : 0, k);
  return true;
}

bool KeyField::keyUp(UINT k) {
  if (!capturing_) return false;
  if (isModifierVk(k)) {
    liveMods_ = allowModifiers ? heldModifiers() : 0;
    invalidate();
  }
  return true;
}

void KeyField::focusChanged() {
  if (!focused && capturing_) {
    capturing_ = false;
    invalidate();
  }
}

// ---------------------------------------------------------------------------------------------
// TextField

void TextField::setText(const std::wstring& s) {
  text = committed_ = s;
  caret_ = anchor_ = std::min(caret_, text.size());
  scroll_ = 0;
  invalidate();
}

float TextField::caretX(size_t i) {
  if (!host || i == 0) return 0;
  return host->gfx().measure(text.substr(0, i), 13, Weight::Regular);
}

size_t TextField::indexAt(float x) {
  const float local = x - (rc.left + 10) + scroll_;
  size_t best = 0;
  float bestD = 1e9f;
  for (size_t i = 0; i <= text.size(); ++i) {
    const float d = std::fabs(caretX(i) - local);
    if (d < bestD) {
      bestD = d;
      best = i;
    }
  }
  return best;
}

void TextField::ensureCaretVisible() {
  const float visible = width(rc) - 20;
  const float cx = caretX(caret_);
  if (cx - scroll_ > visible) scroll_ = cx - visible;
  if (cx - scroll_ < 0) scroll_ = cx;
  if (scroll_ < 0) scroll_ = 0;
}

void TextField::paint(Gfx& g, const Theme& t) {
  const float r = 6;
  g.fillRound(rc, r, focused ? t.control : controlFill(t, *this));
  g.strokeRound(inflate(rc, -0.5f, -0.5f), r, t.controlBorder, 1);
  if (focused) {
    // Fluent-style accent underline.
    g.pushClip(rc);
    g.fillRound(rectF(rc.left, rc.bottom - 2, rc.right, rc.bottom + 4), 2, t.controlBorderFocus);
    g.popClip();
  }
  const RectF inner = rectF(rc.left + 10, rc.top, rc.right - 10, rc.bottom);
  g.pushClip(inner);
  if (text.empty() && !focused) {
    g.text(placeholder, inner, 13, Weight::Regular, t.textFaint);
  } else {
    const float x0 = inner.left - scroll_;
    if (focused && caret_ != anchor_) {
      const size_t a = std::min(caret_, anchor_), b = std::max(caret_, anchor_);
      g.fill(rectF(x0 + caretX(a), rc.top + 6, x0 + caretX(b), rc.bottom - 6), t.accentSoftStrong);
    }
    g.text(text, rectF(x0, rc.top, x0 + 4000, rc.bottom), 13, Weight::Regular, t.text);
    if (focused && blink_ < 0.53f) {
      const float cx = std::round(x0 + caretX(caret_)) + 0.5f;
      g.line(cx, rc.top + 8, cx, rc.bottom - 8, t.text, 1.2f);
    }
  }
  g.popClip();
}

bool TextField::tick(float dt) {
  if (!focused) return false;
  const bool before = blink_ < 0.53f;
  blink_ += dt;
  if (blink_ >= 1.06f) blink_ = 0;
  if ((blink_ < 0.53f) != before) invalidate();
  return true;
}

void TextField::focusChanged() {
  blink_ = 0;
  if (focused) {
    committed_ = text;
    anchor_ = 0;
    caret_ = text.size();
    ensureCaretVisible();
    animate();
  } else {
    commit();
    anchor_ = caret_;
    scroll_ = 0;
  }
  invalidate();
}

void TextField::commit() {
  if (text != committed_) {
    committed_ = text;
    if (onCommit) onCommit(text);
  }
}

void TextField::mouseDown(float x, float) {
  caret_ = indexAt(x);
  if (!(GetKeyState(VK_SHIFT) & 0x8000)) anchor_ = caret_;
  dragging_ = true;
  blink_ = 0;
  invalidate();
}

void TextField::mouseMove(float x, float) {
  if (!dragging_ || !pressed) return;
  const size_t c = indexAt(x);
  if (c != caret_) {
    caret_ = c;
    ensureCaretVisible();
    invalidate();
  }
}

void TextField::doubleClick(float, float) {
  anchor_ = 0;
  caret_ = text.size();
  invalidate();
}

void TextField::eraseSelection() {
  if (caret_ == anchor_) return;
  const size_t a = std::min(caret_, anchor_), b = std::max(caret_, anchor_);
  text.erase(a, b - a);
  caret_ = anchor_ = a;
}

void TextField::insert(const std::wstring& s) {
  eraseSelection();
  std::wstring clean;
  for (wchar_t c : s)
    if (c >= 0x20 && c != 0x7F) clean += c;
  if (text.size() + clean.size() > 256) clean.resize(256 - std::min<size_t>(256, text.size()));
  text.insert(caret_, clean);
  caret_ += clean.size();
  anchor_ = caret_;
}

bool TextField::chr(wchar_t c) {
  if (c < 0x20 || c == 0x7F) return c == 0x08 || c == 0x0D || c == 0x1B;  // handled in key()
  insert(std::wstring(1, c));
  blink_ = 0;
  ensureCaretVisible();
  invalidate();
  return true;
}

bool TextField::key(UINT vk) {
  const bool shift = GetKeyState(VK_SHIFT) & 0x8000, ctrl = GetKeyState(VK_CONTROL) & 0x8000;
  auto moveTo = [&](size_t i) {
    caret_ = std::min(i, text.size());
    if (!shift) anchor_ = caret_;
  };
  switch (vk) {
    case VK_LEFT:
      if (!shift && caret_ != anchor_) moveTo(std::min(caret_, anchor_));
      else moveTo(caret_ > 0 ? caret_ - 1 : 0);
      break;
    case VK_RIGHT:
      if (!shift && caret_ != anchor_) moveTo(std::max(caret_, anchor_));
      else moveTo(caret_ + 1);
      break;
    case VK_HOME: moveTo(0); break;
    case VK_END: moveTo(text.size()); break;
    case VK_BACK:
      if (caret_ == anchor_ && caret_ > 0) anchor_ = caret_ - 1;
      eraseSelection();
      break;
    case VK_DELETE:
      if (caret_ == anchor_ && caret_ < text.size()) anchor_ = caret_ + 1;
      eraseSelection();
      break;
    case VK_RETURN:
      commit();
      break;
    case VK_ESCAPE:
      text = committed_;
      caret_ = anchor_ = text.size();
      break;
    case 'A':
      if (!ctrl) return false;
      anchor_ = 0;
      caret_ = text.size();
      break;
    case 'C':
    case 'X':
      if (!ctrl) return false;
      if (caret_ != anchor_ && OpenClipboard(host ? host->window() : nullptr)) {
        const size_t a = std::min(caret_, anchor_), b = std::max(caret_, anchor_);
        const std::wstring sel = text.substr(a, b - a);
        EmptyClipboard();
        if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (sel.size() + 1) * sizeof(wchar_t))) {
          memcpy(GlobalLock(mem), sel.c_str(), (sel.size() + 1) * sizeof(wchar_t));
          GlobalUnlock(mem);
          if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem);
        }
        CloseClipboard();
        if (vk == 'X') eraseSelection();
      }
      break;
    case 'V':
      if (!ctrl) return false;
      if (OpenClipboard(host ? host->window() : nullptr)) {
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
          if (const auto* p = static_cast<const wchar_t*>(GlobalLock(h))) {
            insert(p);
            GlobalUnlock(h);
          }
        }
        CloseClipboard();
      }
      break;
    default:
      return false;
  }
  blink_ = 0;
  ensureCaretVisible();
  invalidate();
  return true;
}

// ---------------------------------------------------------------------------------------------
// Dropdown

void Dropdown::paint(Gfx& g, const Theme& t) {
  const float r = 6;
  g.fillRound(rc, r, controlFill(t, *this));
  g.strokeRound(inflate(rc, -0.5f, -0.5f), r, t.controlBorder, 1);
  const bool has = selected >= 0 && size_t(selected) < items.size();
  g.text(has ? items[size_t(selected)] : placeholder, rectF(rc.left + 10, rc.top, rc.right - 30, rc.bottom), 13,
         Weight::Regular, has ? t.text : t.textFaint);
  if (g.hasIconFont())
    g.icon(glyph::kChevronDown, rectF(rc.right - 28, rc.top, rc.right - 8, rc.bottom), 11, t.textMuted);
  if (focused) drawFocusRing(g, t, rc, r);
}

void Dropdown::open() {
  if (!host || items.empty()) return;
  // The menu runs a modal loop in which the list may be refreshed (a device plugged in or out):
  // map the choice back by its text, not by its position in the old list.
  const std::vector<std::wstring> shown = items;
  HMENU menu = CreatePopupMenu();
  for (size_t i = 0; i < items.size(); ++i)
    AppendMenuW(menu, MF_STRING | (int(i) == selected ? MF_CHECKED : 0), UINT_PTR(i + 1), items[i].c_str());
  const float s = host->dipToPx();
  POINT p{LONG(rc.left * s), LONG(rc.bottom * s + 2)};
  ClientToScreen(host->window(), &p);
  const int cmd = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY, p.x, p.y,
                                   host->window(), nullptr);
  DestroyMenu(menu);
  if (cmd <= 0 || size_t(cmd) > shown.size()) return;
  const auto it = std::find(items.begin(), items.end(), shown[size_t(cmd - 1)]);
  const int i = it == items.end() ? -1 : int(it - items.begin());
  if (i >= 0 && i != selected && onChange) onChange(i);
}

void Dropdown::mouseUp(float, float, bool inside) {
  if (inside && enabled) open();
}

bool Dropdown::key(UINT vk) {
  if (vk == VK_SPACE || vk == VK_RETURN || vk == VK_F4) {
    open();
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------------------------
// RectEditor

Xform RectEditor::xform() const {
  const double availW = std::max(1.0, double(width(rc)) - 2 * margin);
  const double availH = std::max(1.0, double(height(rc)) - 2 * margin);
  const RectD w = world ? world() : RectD{0, 0, 1, 1};
  double aspect = displayAspect ? displayAspect() : 0;
  if (aspect <= 0) aspect = w.w() / std::max(1e-9, w.h());
  double dw = availW, dh = availW / aspect;
  if (dh > availH) {
    dh = availH;
    dw = availH * aspect;
  }
  Xform x;
  x.sx = dw / std::max(1e-9, w.w());
  x.sy = dh / std::max(1e-9, w.h());
  x.ox = rc.left + margin + (availW - dw) / 2 - w.l * x.sx;
  x.oy = rc.top + margin + (availH - dh) / 2 - w.t * x.sy;
  return x;
}

void RectEditor::paint(Gfx& g, const Theme& t) {
  g.pushClip(rc);
  if (paintContent) paintContent(g, t, xform());
  g.popClip();
}

static RectD viewRect(const Xform& x, const RectD& r) {
  const RectF v = x.rect(r);
  return RectD{v.left, v.top, v.right, v.bottom};
}

LPCWSTR RectEditor::cursor(float px, float py) const {
  if (!canEdit()) return IDC_ARROW;
  Hit h = hit_;
  if (drag_ == Drag::None) h = hitTest(viewRect(xform(), getRect()), px, py, 7);
  if (drag_ == Drag::Create) return IDC_CROSS;
  switch (h) {
    case Hit::L: case Hit::R: return IDC_SIZEWE;
    case Hit::T: case Hit::B: return IDC_SIZENS;
    case Hit::TL: case Hit::BR: return IDC_SIZENWSE;
    case Hit::TR: case Hit::BL: return IDC_SIZENESW;
    case Hit::Inside: return IDC_SIZEALL;
    default: return IDC_CROSS;
  }
}

void RectEditor::mouseDown(float px, float py) {
  if (!canEdit()) return;
  const Xform x = xform();
  x.toModel(px, py, x0_, y0_);
  start_ = current_ = getRect();
  hit_ = hitTest(viewRect(x, start_), px, py, 7);
  const RectD w = world ? world() : RectD{0, 0, 1, 1};
  if (hit_ == Hit::None) {
    drag_ = Drag::Create;
    bounds_ = boundsAt ? boundsAt(x0_, y0_) : w;
  } else {
    drag_ = Drag::Edit;
    bounds_ = boundsAt ? boundsAt((start_.l + start_.r) / 2, (start_.t + start_.b) / 2) : w;
  }
  if (setRect) setRect(current_, false);
}

void RectEditor::mouseMove(float px, float py) {
  if (drag_ == Drag::None) return;
  double mx, my;
  xform().toModel(px, py, mx, my);
  const double aspect = lockAspect ? lockAspect() : 0;
  if (drag_ == Drag::Create) {
    current_ = fromPointsAspect(x0_, y0_, mx, my, bounds_, minW, minH, aspect);
  } else if (hit_ == Hit::Inside) {
    const RectD moved{start_.l + mx - x0_, start_.t + my - y0_, start_.r + mx - x0_, start_.b + my - y0_};
    // Moving may carry the rectangle into another area (another monitor).
    const RectD b = boundsAt ? boundsAt((moved.l + moved.r) / 2, (moved.t + moved.b) / 2) : bounds_;
    current_ = fitInside(moved, b);
  } else {
    current_ = applyDragAspect(hit_, start_, mx - x0_, my - y0_, bounds_, minW, minH, aspect);
  }
  if (setRect) setRect(current_, false);
  invalidate();
}

void RectEditor::finish(bool commit) {
  if (drag_ == Drag::None) return;
  drag_ = Drag::None;
  if (setRect) setRect(commit ? current_ : start_, true);
  invalidate();
}

void RectEditor::mouseUp(float, float, bool) { finish(true); }
void RectEditor::cancel() { finish(false); }

void RectEditor::doubleClick(float px, float py) {
  if (!canEdit() || !onDoubleClick) return;
  double mx, my;
  xform().toModel(px, py, mx, my);
  onDoubleClick(mx, my);
  invalidate();
}

}  // namespace p2t
