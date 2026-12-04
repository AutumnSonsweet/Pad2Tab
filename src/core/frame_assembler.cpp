#include "core/frame_assembler.h"

#include <algorithm>

namespace p2t {

void FrameAssembler::reset() {
  pending_.count = 0;
  expected_ = 0;
  inFrame_ = false;
}

static void appendUnique(Frame& f, const ContactSample& c) {
  for (uint32_t i = 0; i < f.count; ++i)
    if (f.contacts[i].id == c.id) return;  // duplicate id within one frame: keep the first
  if (f.count < kMaxContacts) f.contacts[f.count++] = c;
}

bool FrameAssembler::feed(const ParsedReport& r, Frame& out) {
  if (!r.hasContactCount) {
    // Descriptor without Contact Count: treat every report as a frame of its touching slots.
    // Lifts are then detected by absence.
    out.count = 0;
    out.scanTime = r.scanTime;
    for (uint32_t i = 0; i < r.slotCount; ++i)
      if (r.slots[i].tip) appendUnique(out, r.slots[i]);
    return true;
  }

  if (r.contactCount > 0) {
    if (inFrame_) ++dropped_;  // previous frame never completed
    inFrame_ = true;
    expected_ = std::min<uint32_t>(r.contactCount, kMaxContacts);
    pending_.count = 0;
    pending_.scanTime = r.scanTime;
  } else {
    // Continuation report of a hybrid frame. Without an open frame there is nothing to attach
    // to, unless the report touches nothing at all: then the surface is empty, and an empty
    // frame lets every tracked finger lift (recovers from a lost lift report).
    if (!inFrame_) {
      for (uint32_t i = 0; i < r.slotCount; ++i)
        if (r.slots[i].tip) return false;
      out.count = 0;
      out.scanTime = r.scanTime;
      return true;
    }
    if (r.hasScanTime && r.scanTime != pending_.scanTime) {
      ++dropped_;
      reset();
      return false;
    }
  }

  const uint32_t need = expected_ > pending_.count ? expected_ - pending_.count : 0;
  const uint32_t take = std::min(need, r.slotCount);
  const uint32_t before = pending_.count;
  for (uint32_t i = 0; i < take; ++i) appendUnique(pending_, r.slots[i]);
  // Count consumed slots even when a duplicate was discarded, so a frame always completes.
  expected_ -= (take - (pending_.count - before));

  if (pending_.count >= expected_) {
    out = pending_;
    inFrame_ = false;
    pending_.count = 0;
    return true;
  }
  return false;
}

}  // namespace p2t
