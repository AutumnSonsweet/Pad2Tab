#include "platform/hooks.h"

#include "platform/output.h"
#include "platform/win_util.h"

namespace p2t {

namespace {
HookService* g_instance = nullptr;
constexpr UINT kMsgApply = WM_APP + 1;
}  // namespace

bool HookService::start() {
  g_instance = this;
  ready_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  thread_ = std::thread([this] { threadMain(); });
  WaitForSingleObject(ready_, 5000);
  CloseHandle(ready_);
  ready_ = nullptr;
  return threadId_.load() != 0;
}

void HookService::stop() {
  const DWORD tid = threadId_.load();
  if (tid) PostThreadMessageW(tid, WM_QUIT, 0, 0);
  if (thread_.joinable()) thread_.join();
  threadId_ = 0;
  g_instance = nullptr;
}

void HookService::setInstalled(bool mouse, bool keyboard) {
  const DWORD tid = threadId_.load();
  if (tid) PostThreadMessageW(tid, kMsgApply, mouse ? 1 : 0, keyboard ? 1 : 0);
}

void HookService::threadMain() {
  // Hook callbacks run on this thread and every mouse or keyboard event in the system waits for
  // them: keep it real-time and unthrottled so the input path is never delayed by us.
  win::makeInputThread();
  MSG msg;
  PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);  // create the message queue
  threadId_ = GetCurrentThreadId();
  SetEvent(ready_);
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (msg.message == kMsgApply) apply(msg.wParam != 0, msg.lParam != 0);
  }
  apply(false, false);
}

void HookService::apply(bool mouse, bool keyboard) {
  HINSTANCE inst = GetModuleHandleW(nullptr);
  if (mouse && !mouseHook_) {
    mouseHook_ = SetWindowsHookExW(WH_MOUSE_LL, mouseProc, inst, 0);
    if (!mouseHook_) hookError_ = GetLastError();
  } else if (!mouse && mouseHook_) {
    UnhookWindowsHookEx(mouseHook_);
    mouseHook_ = nullptr;
  }
  if (keyboard && !keyboardHook_) {
    presses_.reset();  // keys pressed while unhooked: their releases went unseen
    keyboardHook_ = SetWindowsHookExW(WH_KEYBOARD_LL, keyboardProc, inst, 0);
    if (!keyboardHook_) hookError_ = GetLastError();
    // Key events before the hook went unseen: learn the physical state now. A key event racing
    // this waits for our callback, which runs on this thread after we return, so none is lost.
    std::lock_guard<std::mutex> g(mergeLock_);
    for (int k = 0; k < 2; ++k)
      if (!merge_[k].auxHeld()) relearn(k);
  } else if (!keyboard && keyboardHook_) {
    UnhookWindowsHookEx(keyboardHook_);
    keyboardHook_ = nullptr;
    std::lock_guard<std::mutex> g(mergeLock_);
    // Without the hook the physical state is unknown again; only the injected side stays tracked.
    for (KeyMerge& m : merge_)
      if (m.physicalHeld()) m.physicalUp();
    physMask_ = 0;
  }
  mouseOn_ = mouseHook_ != nullptr;
  keyboardOn_ = keyboardHook_ != nullptr;
}

LRESULT CALLBACK HookService::mouseProc(int code, WPARAM wp, LPARAM lp) {
  HookService* self = g_instance;
  if (code == HC_ACTION && self && self->suppress_.load(std::memory_order_relaxed)) {
    const auto* m = reinterpret_cast<const MSLLHOOKSTRUCT*>(lp);
    // Pen/touch-promoted mouse input (including our own injected touches) is never the touchpad.
    const bool promoted = (m->dwExtraInfo & 0xFFFFFF00) == 0xFF515700;
    const uint32_t blocked = self->blocked_.load(std::memory_order_relaxed);
    const bool wheel = wp == WM_MOUSEWHEEL || wp == WM_MOUSEHWHEEL;
    const bool kept = wp != WM_MOUSEMOVE && !(blocked & (wheel ? kGestureScroll : kGestureTaps));
    if (!(m->flags & (LLMHF_INJECTED | LLMHF_LOWER_IL_INJECTED)) && !promoted && !kept) {
      const uint64_t now = GetTickCount64();
      const bool touching = self->fingers_.load(std::memory_order_relaxed) > 0 &&
                            now - self->lastFrameTick_.load(std::memory_order_relaxed) < kStaleMs;
      const uint64_t sinceTouch = now - self->lastTouchTick_.load(std::memory_order_relaxed);
      if (touching || sinceTouch < (wp == WM_MOUSEMOVE ? kMoveGraceMs : kGraceMs)) {
        self->suppressed_.fetch_add(1, std::memory_order_relaxed);
        return 1;
      }
    }
  }
  return CallNextHookEx(nullptr, code, wp, lp);
}

LRESULT CALLBACK HookService::keyboardProc(int code, WPARAM wp, LPARAM lp) {
  HookService* self = g_instance;
  if (code == HC_ACTION && self) {
    const auto* k = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
    if (!(k->flags & (LLKHF_INJECTED | LLKHF_LOWER_IL_INJECTED))) {
      const bool up = (k->flags & LLKHF_UP) != 0;
      // Touch mode: a new press makes the input thread take the aim finger's key back. That
      // release is injected input, which the system queues behind this event (still in the hook
      // chain), so the game sees the press first and a slider the aim finger held goes on.
      if (up) {
        self->presses_.up(k->vkCode);
      } else if (self->presses_.down(k->vkCode)) {
        if (HWND w = self->pressWnd_.load(std::memory_order_relaxed))
          PostMessageW(w, self->pressMsg_.load(std::memory_order_relaxed), 0, 0);
      }
      for (int i = 0; i < 2; ++i) {
        const uint32_t vk = self->hitVk_[i].load(std::memory_order_relaxed);
        if (vk == 0 || k->vkCode != vk) continue;
        bool pass = true, repress = false;
        {
          std::lock_guard<std::mutex> g(self->mergeLock_);
          if (up)
            pass = self->merge_[i].physicalUp();
          else
            repress = self->merge_[i].physicalDown() == KeyMerge::Down::Repress;
          if (up)
            self->physMask_.fetch_and(~(1u << i), std::memory_order_relaxed);
          else
            self->physMask_.fetch_or(1u << i, std::memory_order_relaxed);
        }
        if (repress) {
          // Pad2Tab holds this key, so the game would take the press for a repeat: replace it with
          // an up and a down, a real new press (the merged key stays down for the game).
          INPUT in[2] = {};
          for (int j = 0; j < 2; ++j) {
            in[j].type = INPUT_KEYBOARD;
            in[j].ki.wVk = WORD(k->vkCode);
            in[j].ki.wScan = WORD(k->scanCode);
            in[j].ki.dwFlags = ((k->flags & LLKHF_EXTENDED) ? KEYEVENTF_EXTENDEDKEY : 0) | (j == 0 ? KEYEVENTF_KEYUP : 0);
            in[j].ki.dwExtraInfo = kInjectSignature;
          }
          // If SendInput refused the pair, let the original press through: at worst a repeat.
          if (SendInput(2, in, sizeof(INPUT)) == 2) return 1;
        }
        if (!pass) return 1;
        break;
      }
    }
  }
  return CallNextHookEx(nullptr, code, wp, lp);
}

bool HookService::keyPress(int k) {
  std::lock_guard<std::mutex> g(mergeLock_);
  return merge_[k & 1].auxPress();
}

bool HookService::keyRelease(int k) {
  std::lock_guard<std::mutex> g(mergeLock_);
  return merge_[k & 1].auxRelease();
}

void HookService::relearn(int k) {
  const uint32_t vk = hitVk_[k].load(std::memory_order_relaxed);
  const bool down = vk != 0 && (GetAsyncKeyState(int(vk)) & 0x8000) != 0;
  merge_[k].setPhysical(down);
  if (down)
    physMask_.fetch_or(1u << k, std::memory_order_relaxed);
  else
    physMask_.fetch_and(~(1u << k), std::memory_order_relaxed);
}

void HookService::setHitKeys(uint32_t vk0, uint32_t vk1) {
  const uint32_t vks[2] = {vk0, vk1};
  std::lock_guard<std::mutex> g(mergeLock_);
  for (int k = 0; k < 2; ++k) {
    if (hitVk_[k].exchange(vks[k], std::memory_order_relaxed) == vks[k]) continue;
    // The old key's key-up will no longer match; learn the new key's state instead.
    relearn(k);
  }
}

}  // namespace p2t
