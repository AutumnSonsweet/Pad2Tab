// Shared plain data types. No Win32 dependency: everything in src/core is unit-testable.
#pragma once
#include <cstddef>
#include <cstdint>

namespace p2t {

constexpr size_t kMaxContacts = 10;  // contacts per assembled frame
constexpr size_t kMaxSlots = 10;     // finger collections per HID report

enum class Mode : uint8_t {
  AimOnly = 0,  // absolute cursor only; hits come from the physical keyboard or the aux strip
  Touch = 1,    // touch mode: a landing in the aim box moves the cursor there and presses a hit key
};

// The touchpad's own behaviour that is switched off while output is active, in the groups of
// Windows' touchpad settings. A blocked group is switched off in Windows and its mouse events are
// filtered; a kept group works as usual (the touchpad's own cursor movement is always filtered).
enum GestureGroup : uint32_t {
  kGestureTaps = 1,         // tap to click, two-finger tap, tap and drag, and pressing the pad
  kGestureScroll = 2,       // two-finger scroll and pinch zoom
  kGestureThreeFinger = 4,  // three-finger swipes and tap
  kGestureFourFinger = 8,   // four-finger swipes and tap
  kGestureAll = 15,
};

// Logical coordinate range reported by the touchpad (inclusive).
struct PadRange {
  int32_t minX = 0, maxX = 1, minY = 0, maxY = 1;
  bool operator==(const PadRange&) const = default;
};

// Rectangle in pad-normalized space, 0..1 on both axes (0 = logical min, 1 = logical max).
struct NormRect {
  double left = 0, top = 0, right = 1, bottom = 1;
  double width() const { return right - left; }
  double height() const { return bottom - top; }
  bool operator==(const NormRect&) const = default;
};

// Rectangle in physical pixels, virtual-desktop coordinates. right()/bottom() are exclusive.
struct PixelRect {
  int32_t left = 0, top = 0, width = 0, height = 0;
  int32_t right() const { return left + width; }
  int32_t bottom() const { return top + height; }
  bool contains(int32_t x, int32_t y) const { return x >= left && x < right() && y >= top && y < bottom(); }
  bool empty() const { return width <= 0 || height <= 0; }
  bool operator==(const PixelRect&) const = default;
};

struct PixelPoint {
  int32_t x = 0, y = 0;
  bool operator==(const PixelPoint&) const = default;
};

// One finger collection as read from one HID input report.
struct ContactSample {
  uint32_t id = 0;
  bool tip = false;
  bool confidence = true;
  int32_t x = 0, y = 0;
};

// One parsed HID input report. In hybrid reporting a frame spans several reports:
// the first carries the frame's total contact count, the following ones carry 0.
struct ParsedReport {
  ContactSample slots[kMaxSlots];
  uint32_t slotCount = 0;
  bool hasContactCount = false;
  uint32_t contactCount = 0;
  bool hasScanTime = false;
  uint32_t scanTime = 0;
};

// A complete input frame: every contact the device currently reports.
struct Frame {
  ContactSample contacts[kMaxContacts];
  uint32_t count = 0;
  uint32_t scanTime = 0;
};

}  // namespace p2t
