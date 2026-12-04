#include "platform/hid_touchpad.h"

// clang-format off
#include <hidsdi.h>
#include <hidpi.h>
// clang-format on

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/i18n.h"

namespace p2t {

namespace {

constexpr USAGE kPageGeneric = 0x01, kPageDigitizer = 0x0D;
constexpr USAGE kUsageX = 0x30, kUsageY = 0x31;
constexpr USAGE kUsageTouchPad = 0x05, kUsageTip = 0x42, kUsageConfidence = 0x47, kUsageContactId = 0x51,
                kUsageContactCount = 0x54, kUsageScanTime = 0x56;

template <class Cap>
bool capHas(const Cap& c, USAGE page, USAGE usage) {
  if (c.UsagePage != page) return false;
  if (c.IsRange) return usage >= c.Range.UsageMin && usage <= c.Range.UsageMax;
  return c.NotRange.Usage == usage;
}

double physicalMm(const HIDP_VALUE_CAPS& c) {
  const double span = double(c.PhysicalMax) - double(c.PhysicalMin);
  if (span <= 0) return 0;
  int exp = int(c.UnitsExp & 0xF);
  if (exp >= 8) exp -= 16;
  const ULONG system = c.Units & 0xF;
  const ULONG lengthExp = (c.Units >> 4) & 0xF;
  if (lengthExp != 1) return 0;
  const double v = span * std::pow(10.0, exp);
  if (system == 1) return v * 10.0;   // SI linear: centimetres
  if (system == 3) return v * 25.4;   // English linear: inches
  return 0;
}

int32_t logicalMax(const HIDP_VALUE_CAPS& c) {
  // Descriptors with an unsigned 16-bit maximum can come back sign-extended.
  if (c.LogicalMax < c.LogicalMin && c.BitSize > 0 && c.BitSize < 32) return int32_t((1u << c.BitSize) - 1);
  return int32_t(c.LogicalMax);
}

}  // namespace

std::wstring TouchpadInfo::shortName() const {
  wchar_t buf[64];
  swprintf(buf, 64, L"VID %04X PID %04X", vendorId, productId);
  return buf;
}

std::wstring TouchpadInfo::summary() const {
  wchar_t buf[256];
  swprintf(buf, 256, tr(L"%ls，X %d–%d，Y %d–%d，%.0f × %.0f mm，每次报告 %u 指%ls", L"%ls, X %d–%d, Y %d–%d, %.0f × %.0f mm, %u fingers per report%ls"), shortName().c_str(), range.minX,
           range.maxX, range.minY, range.maxY, widthMm, heightMm, slotCount,
           hasContactCount ? L"" : tr(L"，无 Contact Count", L", no Contact Count"));
  return buf;
}

bool analyzePreparsed(const uint8_t* data, size_t size, TouchpadInfo& info, std::wstring& error) {
  if (!data || size == 0) {
    error = tr(L"没有 HID 描述符数据", L"No HID descriptor data");
    return false;
  }
  auto pp = reinterpret_cast<PHIDP_PREPARSED_DATA>(const_cast<uint8_t*>(data));
  HIDP_CAPS caps{};
  if (HidP_GetCaps(pp, &caps) != HIDP_STATUS_SUCCESS) {
    error = tr(L"HidP_GetCaps 失败", L"HidP_GetCaps failed");
    return false;
  }
  if (caps.UsagePage != kPageDigitizer || caps.Usage != kUsageTouchPad) {
    error = tr(L"不是精确式触控板集合", L"Not a precision touchpad collection");
    return false;
  }
  info.inputReportBytes = caps.InputReportByteLength;

  std::vector<HIDP_VALUE_CAPS> vcaps(caps.NumberInputValueCaps);
  USHORT nv = caps.NumberInputValueCaps;
  if (nv && HidP_GetValueCaps(HidP_Input, vcaps.data(), &nv, pp) != HIDP_STATUS_SUCCESS) {
    error = tr(L"HidP_GetValueCaps 失败", L"HidP_GetValueCaps failed");
    return false;
  }
  vcaps.resize(nv);
  std::vector<HIDP_BUTTON_CAPS> bcaps(caps.NumberInputButtonCaps);
  USHORT nb = caps.NumberInputButtonCaps;
  if (nb && HidP_GetButtonCaps(HidP_Input, bcaps.data(), &nb, pp) != HIDP_STATUS_SUCCESS) {
    error = tr(L"HidP_GetButtonCaps 失败", L"HidP_GetButtonCaps failed");
    return false;
  }
  bcaps.resize(nb);

  info.slotCount = 0;
  info.hasContactCount = info.hasScanTime = false;
  std::vector<USHORT> links;
  for (const auto& c : vcaps) {
    if (capHas(c, kPageDigitizer, kUsageContactId)) {
      if (std::find(links.begin(), links.end(), c.LinkCollection) == links.end()) links.push_back(c.LinkCollection);
      info.touchReportId = c.ReportID;
    }
    if (capHas(c, kPageDigitizer, kUsageContactCount)) {
      info.hasContactCount = true;
      info.contactCountLink = c.LinkCollection;
    }
    if (capHas(c, kPageDigitizer, kUsageScanTime)) {
      info.hasScanTime = true;
      info.scanTimeLink = c.LinkCollection;
    }
  }
  std::sort(links.begin(), links.end());  // finger collections appear in report order

  bool haveRange = false;
  for (USHORT link : links) {
    if (info.slotCount >= kMaxSlots) break;
    const HIDP_VALUE_CAPS* cx = nullptr;
    const HIDP_VALUE_CAPS* cy = nullptr;
    for (const auto& c : vcaps) {
      if (c.LinkCollection != link) continue;
      if (capHas(c, kPageGeneric, kUsageX)) cx = &c;
      if (capHas(c, kPageGeneric, kUsageY)) cy = &c;
    }
    bool tip = false, conf = false;
    for (const auto& b : bcaps) {
      if (b.LinkCollection != link) continue;
      tip = tip || capHas(b, kPageDigitizer, kUsageTip);
      conf = conf || capHas(b, kPageDigitizer, kUsageConfidence);
    }
    if (!cx || !cy || !tip) continue;
    if (!haveRange) {
      info.range = PadRange{int32_t(cx->LogicalMin), logicalMax(*cx), int32_t(cy->LogicalMin), logicalMax(*cy)};
      info.widthMm = physicalMm(*cx);
      info.heightMm = physicalMm(*cy);
      haveRange = true;
    }
    info.slots[info.slotCount++] = TouchpadSlot{link, conf};
  }
  if (info.slotCount == 0 || info.range.maxX <= info.range.minX || info.range.maxY <= info.range.minY) {
    error = tr(L"描述符里没有可用的手指集合（X/Y/Tip/Contact ID）", L"No usable finger collection in the descriptor (X/Y/Tip/Contact ID)");
    return false;
  }
  return true;
}

bool readTouchpad(HANDLE device, TouchpadInfo& info, std::wstring& error) {
  info = TouchpadInfo{};
  info.handle = device;
  RID_DEVICE_INFO di{};
  di.cbSize = sizeof(di);
  UINT sz = sizeof(di);
  if (GetRawInputDeviceInfoW(device, RIDI_DEVICEINFO, &di, &sz) == UINT(-1) || di.dwType != RIM_TYPEHID) {
    error = tr(L"读取设备信息失败", L"Cannot read the device info");
    return false;
  }
  info.vendorId = di.hid.dwVendorId;
  info.productId = di.hid.dwProductId;
  info.version = di.hid.dwVersionNumber;

  UINT chars = 0;
  GetRawInputDeviceInfoW(device, RIDI_DEVICENAME, nullptr, &chars);
  if (chars) {
    std::wstring name(chars, L'\0');
    if (GetRawInputDeviceInfoW(device, RIDI_DEVICENAME, name.data(), &chars) != UINT(-1)) {
      name.resize(wcslen(name.c_str()));
      info.path = name;
    }
  }

  UINT bytes = 0;
  GetRawInputDeviceInfoW(device, RIDI_PREPARSEDDATA, nullptr, &bytes);
  if (!bytes) {
    error = tr(L"读取 HID 描述符失败", L"Cannot read the HID descriptor");
    return false;
  }
  info.preparsed.resize(bytes);
  if (GetRawInputDeviceInfoW(device, RIDI_PREPARSEDDATA, info.preparsed.data(), &bytes) == UINT(-1)) {
    error = tr(L"读取 HID 描述符失败", L"Cannot read the HID descriptor");
    return false;
  }
  return analyzePreparsed(info.preparsed.data(), info.preparsed.size(), info, error);
}

std::vector<TouchpadInfo> enumerateTouchpads() {
  std::vector<TouchpadInfo> out;
  std::vector<RAWINPUTDEVICELIST> list;
  UINT count = 0;
  for (int attempt = 0; attempt < 4; ++attempt) {  // a device may arrive between the two calls
    if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0 || count == 0) return out;
    list.resize(count + 4);
    UINT cap = UINT(list.size());
    count = GetRawInputDeviceList(list.data(), &cap, sizeof(RAWINPUTDEVICELIST));
    if (count != UINT(-1)) break;
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) return out;
  }
  if (count == UINT(-1)) return out;
  for (UINT i = 0; i < count; ++i) {
    if (list[i].dwType != RIM_TYPEHID) continue;
    RID_DEVICE_INFO di{};
    di.cbSize = sizeof(di);
    UINT sz = sizeof(di);
    if (GetRawInputDeviceInfoW(list[i].hDevice, RIDI_DEVICEINFO, &di, &sz) == UINT(-1)) continue;
    if (di.hid.usUsagePage != kPageDigitizer || di.hid.usUsage != kUsageTouchPad) continue;
    TouchpadInfo info;
    std::wstring err;
    if (readTouchpad(list[i].hDevice, info, err)) out.push_back(std::move(info));
  }
  return out;
}

bool parseTouchReport(const TouchpadInfo& info, const uint8_t* report, ULONG length, ParsedReport& out) {
  out.slotCount = 0;
  out.hasContactCount = out.hasScanTime = false;
  out.contactCount = out.scanTime = 0;
  if (!report || length == 0 || info.preparsed.empty()) return false;
  if (info.touchReportId != 0 && report[0] != info.touchReportId) return false;

  auto pp = reinterpret_cast<PHIDP_PREPARSED_DATA>(const_cast<uint8_t*>(info.preparsed.data()));
  auto rep = reinterpret_cast<PCHAR>(const_cast<uint8_t*>(report));
  ULONG v = 0;
  if (info.hasContactCount) {
    if (HidP_GetUsageValue(HidP_Input, kPageDigitizer, info.contactCountLink, kUsageContactCount, &v, pp, rep,
                           length) != HIDP_STATUS_SUCCESS)
      return false;
    out.hasContactCount = true;
    out.contactCount = v;
  }
  if (info.hasScanTime &&
      HidP_GetUsageValue(HidP_Input, kPageDigitizer, info.scanTimeLink, kUsageScanTime, &v, pp, rep, length) ==
          HIDP_STATUS_SUCCESS) {
    out.hasScanTime = true;
    out.scanTime = v;
  }

  uint32_t want = info.slotCount;
  if (out.hasContactCount && out.contactCount > 0) want = std::min<uint32_t>(want, out.contactCount);
  for (uint32_t i = 0; i < want; ++i) {
    const TouchpadSlot& s = info.slots[i];
    ContactSample c;
    if (HidP_GetUsageValue(HidP_Input, kPageDigitizer, s.link, kUsageContactId, &v, pp, rep, length) !=
        HIDP_STATUS_SUCCESS)
      return false;
    c.id = v;
    if (HidP_GetUsageValue(HidP_Input, kPageGeneric, s.link, kUsageX, &v, pp, rep, length) != HIDP_STATUS_SUCCESS)
      return false;
    c.x = int32_t(v);
    if (HidP_GetUsageValue(HidP_Input, kPageGeneric, s.link, kUsageY, &v, pp, rep, length) != HIDP_STATUS_SUCCESS)
      return false;
    c.y = int32_t(v);
    USAGE usages[16];
    ULONG n = ULONG(std::size(usages));
    c.tip = false;
    c.confidence = !s.hasConfidence;
    if (HidP_GetUsages(HidP_Input, kPageDigitizer, s.link, usages, &n, pp, rep, length) == HIDP_STATUS_SUCCESS) {
      for (ULONG k = 0; k < n; ++k) {
        if (usages[k] == kUsageTip) c.tip = true;
        if (usages[k] == kUsageConfidence) c.confidence = true;
      }
    }
    out.slots[out.slotCount++] = c;
  }
  return true;
}

}  // namespace p2t
