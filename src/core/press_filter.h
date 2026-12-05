// Which physical key presses count as the left hand hitting on the keyboard. In touch mode such a
// press makes the aim finger give back its hit key (Engine::handBack), as an aux tap does: a player
// who hits with the keyboard would otherwise keep the key of the right hand's landing held for as
// long as the finger rests on the pad, and the game would follow sliders with no key pressed.
// Any new key-down counts except Ctrl, Shift, Alt and Win; auto-repeats of a held key are no new
// presses. Pure state; the caller serialises access (the keyboard hook thread).
#pragma once
#include <cstdint>

#include "core/hotkey_rules.h"

namespace p2t {

class PressFilter {
 public:
  // Physical key-down, auto-repeats included. True for a new press that counts.
  bool down(uint32_t vk) {
    if (vk > 0xFF) return false;
    uint64_t& word = held_[vk >> 6];
    const uint64_t bit = uint64_t(1) << (vk & 63);
    const bool fresh = (word & bit) == 0;
    word |= bit;
    return fresh && !isModifierVk(vk);
  }
  void up(uint32_t vk) {
    if (vk <= 0xFF) held_[vk >> 6] &= ~(uint64_t(1) << (vk & 63));
  }
  // Forget the held keys (the hook was not watching): a key already down counts once more.
  void reset() {
    for (uint64_t& w : held_) w = 0;
  }

 private:
  uint64_t held_[4]{};
};

}  // namespace p2t
