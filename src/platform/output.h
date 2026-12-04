// Executes an OutputBatch with one SendInput call: cursor moves and hit-key edges reach the system
// input queue together and in order, so a press can never overtake the move before it.
// Lives on the input thread, except emergencyRelease().
#pragma once
#include <windows.h>

#include <atomic>
#include <cstdint>

#include "core/engine.h"

namespace p2t {

class HookService;

// Marks Pad2Tab's own injected events (dwExtraInfo).
constexpr ULONG_PTR kInjectSignature = 0x50325442;  // 'P2TB'

struct OutputResult {
  bool anyOutput = false;
  bool keyPressed = false;
  DWORD error = 0;  // non-zero: SendInput inserted fewer events than requested
};

class OutputExecutor {
 public:
  explicit OutputExecutor(HookService* hooks) : hooks_(hooks) {}

  void setVirtualDesktop(const PixelRect& vd) { vd_ = vd; }
  void setHitKeys(uint32_t vk0, uint32_t vk1);

  // Also re-sends releases that an earlier call could not deliver (see pendingReleases()).
  OutputResult execute(const OutputBatch& batch);

  // A release that SendInput refused (workstation locked, secure desktop or an elevated window in
  // front) leaves the key down for the whole system. Such releases are kept and sent again with
  // the next execute(); call execute() with an empty batch to retry without other output.
  bool pendingReleases() const { return pendingUp_ != 0; }

  // Crash path, any thread, lock-free: releases every hit key Pad2Tab's injection still holds down.
  void emergencyRelease();

 private:
  void fillKey(INPUT& in, int k, bool down) const;
  void addKey(UINT& n, int k, bool down);

  HookService* hooks_;
  PixelRect vd_{};
  uint32_t vk_[kHitKeys]{};
  uint16_t scan_[kHitKeys]{};
  static constexpr size_t kMaxInputs = OutputBatch::kMaxOps + kHitKeys;
  INPUT inputs_[kMaxInputs]{};
  int8_t inputKey_[kMaxInputs]{};  // hit key of inputs_[i], -1 for a move
  bool inputDown_[kMaxInputs]{};   // inputs_[i] presses (else releases) inputKey_[i]
  // Bit k: an injected press of key k reached the system and its release has not.
  std::atomic<uint32_t> down_{0};
  uint32_t pendingUp_ = 0;  // bit k: the release of key k was refused and must be sent again
};

}  // namespace p2t
