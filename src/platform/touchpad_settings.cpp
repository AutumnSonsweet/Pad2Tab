#include "platform/touchpad_settings.h"

#include <cstdio>

namespace p2t {

static_assert(sizeof(TouchpadParamsRaw) == 44, "TOUCHPAD_PARAMETERS v1 is 44 bytes");

bool getTouchpadParams(TouchpadParamsRaw& out, DWORD* err) {
  out = TouchpadParamsRaw{};
  out.versionNumber = 1;
  if (!SystemParametersInfoW(kSpiGetTouchpadParameters, sizeof(out), &out, 0)) {
    if (err) *err = GetLastError();
    return false;
  }
  return true;
}

bool setTouchpadParams(const TouchpadParamsRaw& p, DWORD* err) {
  TouchpadParamsRaw copy = p;
  copy.versionNumber = 1;
  if (!SystemParametersInfoW(kSpiSetTouchpadParameters, sizeof(copy), &copy, 0)) {
    if (err) *err = GetLastError();
    return false;
  }
  return true;
}

bool setTouchpadEnabled(bool enabled, DWORD* err) {
  TouchpadParamsRaw p;
  if (!getTouchpadParams(p, err)) return false;
  // The user's on/off switch is reported in the detection word but written through the same
  // structure; set it in both places so either layout interpretation takes effect.
  if (enabled) {
    p.systemBits |= tpbits::kEnabled;
  } else {
    p.systemBits &= ~tpbits::kEnabled;
  }
  return setTouchpadParams(p, err);
}

std::wstring describeTouchpadParams(const TouchpadParamsRaw& p) {
  using namespace tpbits;
  wchar_t buf[512];
  swprintf(buf, 512,
           L"version %u, contacts %u, legacy features 0x%X\n"
           L"present %d, legacy %d, external mouse %d, enabled %d, active %d\n"
           L"allow with mouse %d, tap %d, tap-drag %d, two-finger tap %d, right zone %d, pan %d, zoom %d, "
           L"reversed %d\n"
           L"sensitivity %u, cursor speed %u (raw words 0x%08X 0x%08X)",
           p.versionNumber, p.maxSupportedContacts, p.legacyTouchpadFeatures, !!(p.systemBits & kPresent),
           !!(p.systemBits & kLegacyPresent), !!(p.systemBits & kExternalMouse), !!(p.systemBits & kEnabled),
           !!(p.systemBits & kActive), !!(p.userBits & kAllowActiveWithMouse), !!(p.userBits & kTap),
           !!(p.userBits & kTapAndDrag), !!(p.userBits & kTwoFingerTap), !!(p.userBits & kRightClickZone),
           !!(p.userBits & kPan), !!(p.userBits & kZoom), !!(p.userBits & kScrollReversed), p.sensitivityLevel,
           p.cursorSpeed, p.systemBits, p.userBits);
  return buf;
}

}  // namespace p2t
