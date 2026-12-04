// Precision touchpad discovery and HID report parsing (usage page 0x0D, usage 0x05).
#pragma once
#include <windows.h>

#include <string>
#include <vector>

#include "core/types.h"

namespace p2t {

struct TouchpadSlot {
  USHORT link = 0;  // HID link collection of this finger
  bool hasConfidence = false;
};

struct TouchpadInfo {
  HANDLE handle = nullptr;  // raw input device handle (valid while attached)
  std::wstring path;        // RIDI_DEVICENAME
  uint32_t vendorId = 0, productId = 0, version = 0;
  std::vector<uint8_t> preparsed;  // RIDI_PREPARSEDDATA, cached for the device's lifetime
  PadRange range{};
  double widthMm = 0, heightMm = 0;  // from the descriptor's physical extents (0 if absent)
  TouchpadSlot slots[kMaxSlots]{};
  uint32_t slotCount = 0;
  bool hasContactCount = false;
  USHORT contactCountLink = 0;
  bool hasScanTime = false;
  USHORT scanTimeLink = 0;
  UCHAR touchReportId = 0;
  USHORT inputReportBytes = 0;

  std::wstring shortName() const;  // "VID 2808 PID 0106"
  std::wstring summary() const;    // one line for the UI
};

// Fill the descriptor-derived fields of `info` from preparsed data (works on a saved blob too).
bool analyzePreparsed(const uint8_t* data, size_t size, TouchpadInfo& info, std::wstring& error);

// Read name, ids and preparsed data of one raw input device and analyse it.
bool readTouchpad(HANDLE device, TouchpadInfo& info, std::wstring& error);

// All attached precision touchpads.
std::vector<TouchpadInfo> enumerateTouchpads();

// Parse one input report. Returns false for reports that are not touch reports of this device.
// Only the slots that can belong to the frame are decoded.
bool parseTouchReport(const TouchpadInfo& info, const uint8_t* report, ULONG length, ParsedReport& out);

}  // namespace p2t
