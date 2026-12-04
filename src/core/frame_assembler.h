// Assembles complete touch frames from parsed HID reports (parallel or hybrid reporting).
#pragma once
#include "core/types.h"

namespace p2t {

class FrameAssembler {
 public:
  // Feed one report. Returns true and fills `out` when a complete frame is available.
  // A report that is missing from a frame never counts as a lift: an incomplete frame is
  // dropped as a whole, and the next complete frame carries every contact again.
  bool feed(const ParsedReport& report, Frame& out);
  void reset();

  uint32_t droppedFrames() const { return dropped_; }

 private:
  Frame pending_{};
  uint32_t expected_ = 0;
  bool inFrame_ = false;
  uint32_t dropped_ = 0;
};

}  // namespace p2t
