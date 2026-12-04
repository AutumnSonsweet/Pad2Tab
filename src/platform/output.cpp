#include "platform/output.h"

#include "core/hotkey_rules.h"
#include "core/mapping.h"
#include "platform/hooks.h"
#include "platform/win_util.h"

namespace p2t {

void OutputExecutor::setHitKeys(uint32_t vk0, uint32_t vk1) {
  vk_[0] = vk0;
  vk_[1] = vk1;
  for (int k = 0; k < kHitKeys; ++k) scan_[k] = win::scanCodeOf(vk_[k]);
}

void OutputExecutor::fillKey(INPUT& in, int k, bool down) const {
  in = INPUT{};
  const uint32_t vk = vk_[k];
  if (isMouseButtonVk(vk)) {
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = vk == VK_LBUTTON ? (down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP)
                    : vk == VK_RBUTTON ? (down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP)
                                       : (down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP);
    in.mi.dwExtraInfo = kInjectSignature;
    return;
  }
  in.type = INPUT_KEYBOARD;
  in.ki.wVk = WORD(vk);
  in.ki.wScan = WORD(scan_[k] & 0xFF);
  in.ki.dwFlags = (down ? 0 : KEYEVENTF_KEYUP) | ((scan_[k] & 0xFF00) == 0xE000 ? KEYEVENTF_EXTENDEDKEY : 0);
  in.ki.dwExtraInfo = kInjectSignature;
}

void OutputExecutor::addKey(UINT& n, int k, bool down) {
  fillKey(inputs_[n], k, down);
  inputKey_[n] = int8_t(k);
  inputDown_[n] = down;
  ++n;
}

OutputResult OutputExecutor::execute(const OutputBatch& b) {
  OutputResult r;
  UINT n = 0;
  uint32_t down = down_.load(std::memory_order_relaxed);

  // Releases refused earlier go first. If the physical key is held now, its own release will
  // reach the game instead.
  if (pendingUp_) {
    const uint32_t phys = hooks_ ? hooks_->physicalMask() : 0;
    for (int k = 0; k < kHitKeys; ++k) {
      const uint32_t bit = 1u << k;
      if (!(pendingUp_ & bit)) continue;
      if ((phys & bit) || vk_[k] == 0) {
        pendingUp_ &= ~bit;
        down &= ~bit;
        continue;
      }
      addKey(n, k, false);
    }
  }

  for (uint32_t i = 0; i < b.opCount; ++i) {
    const Op& op = b.ops[i];
    if (op.type == OpType::Move) {
      INPUT& in = inputs_[n];
      in = INPUT{};
      in.type = INPUT_MOUSE;
      in.mi.dx = toAbsoluteCoord(op.pt.x, vd_.left, vd_.width);
      in.mi.dy = toAbsoluteCoord(op.pt.y, vd_.top, vd_.height);
      in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | MOUSEEVENTF_MOVE_NOCOALESCE;
      in.mi.dwExtraInfo = kInjectSignature;
      inputKey_[n++] = -1;
      continue;
    }
    const int k = op.key & 1;
    const bool isDown = op.type == OpType::KeyDown;
    if (isDown) r.keyPressed = true;
    // A physical press of the same key already holds it for the game (see core/key_merge.h).
    const bool inject = hooks_ ? (isDown ? hooks_->keyPress(k) : hooks_->keyRelease(k)) : true;
    if (!isDown) pendingUp_ &= ~(1u << k);  // superseded by this release
    if (!inject || vk_[k] == 0) {
      // A release left to the physical key: its key-up will release the key for the game.
      if (!isDown) down &= ~(1u << k);
      continue;
    }
    addKey(n, k, isDown);
  }

  if (n == 0) {
    down_.store(down, std::memory_order_relaxed);
    return r;
  }
  r.anyOutput = true;
  SetLastError(0);
  const UINT sent = SendInput(n, inputs_, sizeof(INPUT));
  if (sent != n) {
    // UIPI blocks input to more privileged windows without setting an error code.
    r.error = GetLastError();
    if (r.error == 0) r.error = ERROR_ACCESS_DENIED;
  }
  for (UINT i = 0; i < n; ++i) {
    const int k = inputKey_[i];
    if (k < 0) continue;
    const uint32_t bit = 1u << k;
    const bool isDown = inputDown_[i];
    if (i < sent) {
      down = isDown ? (down | bit) : (down & ~bit);
      pendingUp_ &= ~bit;
    } else if (!isDown && (down & bit)) {
      pendingUp_ |= bit;  // still down for the system: send the release again later
    }
  }
  down_.store(down, std::memory_order_relaxed);
  return r;
}

void OutputExecutor::emergencyRelease() {
  const uint32_t down = down_.exchange(0);
  INPUT in[kHitKeys];
  UINT n = 0;
  for (int k = 0; k < kHitKeys; ++k)
    if ((down & (1u << k)) && vk_[k] != 0) fillKey(in[n++], k, false);
  if (n) SendInput(n, in, sizeof(INPUT));
}

}  // namespace p2t
