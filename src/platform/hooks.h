// Low-level mouse/keyboard hooks on a dedicated thread.
//  * Mouse: while output is active, drops non-injected mouse input that coincides with a finger
//    Windows would track on the touchpad (palms excluded), so the touchpad's own cursor
//    movement, tap-to-click and two-finger scroll cannot fight the mapping. Moves are dropped
//    only while such a finger is down; clicks and wheel also shortly after the lift (tap-to-click
//    and scroll inertia arrive late). An external mouse keeps working whenever no finger is on
//    the touchpad, and a stale finger count expires on its own.
//  * Keyboard (only while output is active and Pad2Tab presses hit keys): merges each physical hit
//    key with the same injected key so the game sees one logical key (see core/key_merge.h), and
//    reports which hit keys are physically held so landings use the other one. A physical press
//    always reaches the game as a new press. In touch mode it also tells the input thread about
//    every new key press (core/press_filter.h), so the aim finger gives back its key.
#pragma once
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>

#include "core/key_merge.h"
#include "core/press_filter.h"
#include "core/types.h"

namespace p2t {

class HookService {
 public:
  static constexpr uint64_t kGraceMs = 350;      // clicks/wheel: tap-to-click arrives after the lift
  static constexpr uint64_t kMoveGraceMs = 40;   // moves: the last synthesized move trails the lift
  static constexpr uint64_t kStaleMs = 250;      // no touchpad frame for this long: count is stale

  bool start();
  void stop();

  // Install/uninstall the hooks (asynchronous; hooks live only while output is active).
  void setInstalled(bool mouse, bool keyboard);
  void setSuppress(bool on) { suppress_.store(on, std::memory_order_relaxed); }
  // GestureGroup bits the player blocks: the touchpad's own clicks (kGestureTaps) and wheel
  // (kGestureScroll) are filtered only while blocked. Its cursor movement is always filtered.
  void setBlockedGroups(uint32_t groups) { blocked_.store(groups, std::memory_order_relaxed); }
  // Called for every touchpad frame with the number of fingers Windows would track (no palms).
  void noteFingers(uint32_t down) {
    const uint64_t now = GetTickCount64();
    fingers_.store(down, std::memory_order_relaxed);
    lastFrameTick_.store(now, std::memory_order_relaxed);
    if (down > 0) lastTouchTick_.store(now, std::memory_order_relaxed);
  }
  // The two hit keys (0 = not used: the key passes untouched).
  void setHitKeys(uint32_t vk0, uint32_t vk1);
  // Bit k = hit key k is held on the physical keyboard.
  uint32_t physicalMask() const { return physMask_.load(std::memory_order_relaxed); }
  // Every new physical key press that counts (core/press_filter.h) posts `msg` to `wnd`;
  // wnd = nullptr: none (only touch mode needs them).
  void setPressTarget(HWND wnd, UINT msg) {
    pressMsg_.store(msg, std::memory_order_relaxed);
    pressWnd_.store(wnd, std::memory_order_relaxed);
  }

  // Hit key edges from the input thread. Return true if the caller must inject the edge.
  bool keyPress(int k);
  bool keyRelease(int k);

  uint64_t suppressedCount() const { return suppressed_.load(std::memory_order_relaxed); }
  bool mouseHookInstalled() const { return mouseOn_.load(std::memory_order_relaxed); }
  bool keyboardHookInstalled() const { return keyboardOn_.load(std::memory_order_relaxed); }
  DWORD lastHookError() const { return hookError_.load(std::memory_order_relaxed); }

 private:
  static LRESULT CALLBACK mouseProc(int code, WPARAM wp, LPARAM lp);
  static LRESULT CALLBACK keyboardProc(int code, WPARAM wp, LPARAM lp);
  void threadMain();
  void apply(bool mouse, bool keyboard);

  std::thread thread_;
  std::atomic<DWORD> threadId_{0};
  HANDLE ready_ = nullptr;
  HHOOK mouseHook_ = nullptr;
  HHOOK keyboardHook_ = nullptr;

  std::atomic<bool> suppress_{false};
  std::atomic<uint32_t> blocked_{kGestureAll};
  std::atomic<uint32_t> fingers_{0};
  std::atomic<uint64_t> lastFrameTick_{0}, lastTouchTick_{0};
  std::atomic<uint32_t> hitVk_[2]{};
  std::atomic<uint32_t> physMask_{0};
  std::atomic<HWND> pressWnd_{nullptr};
  std::atomic<UINT> pressMsg_{0};
  PressFilter presses_;  // hook thread only
  std::atomic<uint64_t> suppressed_{0};
  std::atomic<bool> mouseOn_{false}, keyboardOn_{false};
  std::atomic<DWORD> hookError_{0};

  std::mutex mergeLock_;
  KeyMerge merge_[2];
  void relearn(int k);  // with mergeLock_ held
};

}  // namespace p2t
