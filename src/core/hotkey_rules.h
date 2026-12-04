// Validation and naming of the global toggle hotkey and the two hit keys. Pure (virtual-key numbers).
#pragma once
#include <cstdint>
#include <string>

namespace p2t {

// Same bit values as RegisterHotKey's MOD_* flags.
constexpr uint32_t kModAlt = 0x1, kModCtrl = 0x2, kModShift = 0x4, kModWin = 0x8;

enum class HotkeyError {
  None,
  NoKey,
  ModifierOnly,    // only Ctrl/Shift/Alt/Win
  NeedsModifier,   // bare key or Shift+key would collide with typing / gameplay keys
  Reserved,        // F12 and system combinations
  SameAsHitKey,    // shares its main key with a hit key
};

HotkeyError validateHotkey(uint32_t mods, uint32_t vk, uint32_t hitKey1, uint32_t hitKey2);

enum class HitKeyError {
  None,
  NoKey,
  ModifierOrSystem,  // modifiers, Win, Esc, Tab, F12 ...
  SameAsHotkey,
  SameAsOtherKey,    // both hit keys must differ
};

HitKeyError validateHitKey(uint32_t vk, uint32_t hotkeyVk, uint32_t otherHitKey);

const wchar_t* describe(HotkeyError e);
const wchar_t* describe(HitKeyError e);

bool isModifierVk(uint32_t vk);
bool isMouseButtonVk(uint32_t vk);  // VK_LBUTTON / VK_RBUTTON / VK_MBUTTON: hit keys may be clicks

// "Ctrl+Shift+F9" style text; keyName is the display name of the main key.
std::wstring formatHotkey(uint32_t mods, const std::wstring& keyName);

}  // namespace p2t
