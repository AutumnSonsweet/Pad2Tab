#include "core/hotkey_rules.h"

#include "core/i18n.h"

namespace p2t {

namespace vk {
constexpr uint32_t Tab = 0x09, Shift = 0x10, Control = 0x11, Menu = 0x12,
                   Pause = 0x13, Capital = 0x14, Escape = 0x1B, Space = 0x20, Delete = 0x2E, LWin = 0x5B,
                   RWin = 0x5C, Apps = 0x5D, F4 = 0x73, F12 = 0x7B, LShift = 0xA0, RShift = 0xA1,
                   LControl = 0xA2, RControl = 0xA3, LMenu = 0xA4, RMenu = 0xA5, NumLock = 0x90,
                   Scroll = 0x91, Snapshot = 0x2C;
}

bool isModifierVk(uint32_t v) {
  switch (v) {
    case vk::Shift: case vk::Control: case vk::Menu: case vk::LWin: case vk::RWin:
    case vk::LShift: case vk::RShift: case vk::LControl: case vk::RControl: case vk::LMenu: case vk::RMenu:
      return true;
    default:
      return false;
  }
}

bool isMouseButtonVk(uint32_t v) { return v == 0x01 || v == 0x02 || v == 0x04; }

HotkeyError validateHotkey(uint32_t mods, uint32_t v, uint32_t hitKey1, uint32_t hitKey2) {
  if (v == 0) return HotkeyError::NoKey;
  if (isModifierVk(v)) return HotkeyError::ModifierOnly;
  if (!(mods & (kModCtrl | kModAlt | kModWin))) return HotkeyError::NeedsModifier;
  if (v == vk::F12) return HotkeyError::Reserved;  // reserved for debuggers by RegisterHotKey
  const bool ctrl = mods & kModCtrl, alt = mods & kModAlt, win = mods & kModWin;
  if (alt && (v == vk::Tab || v == vk::Escape || v == vk::F4 || v == vk::Space)) return HotkeyError::Reserved;
  if (ctrl && v == vk::Escape) return HotkeyError::Reserved;
  if (ctrl && alt && v == vk::Delete) return HotkeyError::Reserved;
  if (win) return HotkeyError::Reserved;  // Win+key combinations belong to the shell
  if (v == vk::Snapshot || v == vk::Capital || v == vk::NumLock || v == vk::Scroll) return HotkeyError::Reserved;
  if ((hitKey1 != 0 && v == hitKey1) || (hitKey2 != 0 && v == hitKey2)) return HotkeyError::SameAsHitKey;
  return HotkeyError::None;
}

HitKeyError validateHitKey(uint32_t v, uint32_t hotkeyVk, uint32_t otherHitKey) {
  if (v == 0) return HitKeyError::NoKey;
  if (v > 0xFE || isModifierVk(v)) return HitKeyError::ModifierOrSystem;
  // Ctrl+Break and the X buttons (not injectable as plain keys), sleep, and the browser, volume,
  // media and launch keys: pressing them on every tap would act on the whole system.
  if (v < 0x08 && !isMouseButtonVk(v)) return HitKeyError::ModifierOrSystem;
  if (v == 0x5F || (v >= 0xA6 && v <= 0xB7)) return HitKeyError::ModifierOrSystem;
  switch (v) {
    case vk::Escape: case vk::Tab: case vk::F12: case vk::Apps: case vk::Snapshot:
    case vk::Capital: case vk::NumLock: case vk::Scroll: case vk::Pause:
      return HitKeyError::ModifierOrSystem;
    default:
      break;
  }
  if (hotkeyVk != 0 && v == hotkeyVk) return HitKeyError::SameAsHotkey;
  if (otherHitKey != 0 && v == otherHitKey) return HitKeyError::SameAsOtherKey;
  return HitKeyError::None;
}

const wchar_t* describe(HotkeyError e) {
  switch (e) {
    case HotkeyError::None: return L"";
    case HotkeyError::NoKey: return tr(L"请先按下一个快捷键组合", L"Press a key combination first");
    case HotkeyError::ModifierOnly: return tr(L"不能只用修饰键", L"Add a key besides Ctrl, Alt or Shift");
    case HotkeyError::NeedsModifier: return tr(L"需要包含 Ctrl 或 Alt，单独的键和 Shift+键会和打字或游戏按键冲突",
                                               L"Include Ctrl or Alt. A plain key or Shift+key clashes with typing and game keys");
    case HotkeyError::Reserved: return tr(L"这个组合被系统占用（F12、Alt+Tab、Win 组合等）", L"Reserved by Windows (F12, Alt+Tab, Win key combinations)");
    case HotkeyError::SameAsHitKey: return tr(L"和打击键是同一个键", L"Same key as a hit key");
  }
  return L"";
}

const wchar_t* describe(HitKeyError e) {
  switch (e) {
    case HitKeyError::None: return L"";
    case HitKeyError::NoKey: return tr(L"请按一个键", L"Press a key");
    case HitKeyError::ModifierOrSystem: return tr(L"不能用修饰键或 Esc、Tab、F12 等系统键", L"Modifier keys and system keys such as Esc, Tab and F12 cannot be used");
    case HitKeyError::SameAsHotkey: return tr(L"和启停快捷键是同一个键", L"Same key as the on/off hotkey");
    case HitKeyError::SameAsOtherKey: return tr(L"和另一个打击键相同", L"Same as the other hit key");
  }
  return L"";
}

std::wstring formatHotkey(uint32_t mods, const std::wstring& keyName) {
  std::wstring s;
  if (mods & kModCtrl) s += L"Ctrl+";
  if (mods & kModShift) s += L"Shift+";
  if (mods & kModAlt) s += L"Alt+";
  if (mods & kModWin) s += L"Win+";
  s += keyName.empty() ? L"?" : keyName;
  return s;
}

}  // namespace p2t
