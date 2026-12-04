#pragma once
// Windows 11 24H2+ precision-touchpad user settings (SPI_GET/SETTOUCHPADPARAMETERS). The SDK
// headers of older toolchains lack the structure, so it is declared here with explicit bit masks.
#include <windows.h>

#include <cstdint>
#include <string>

namespace p2t {

struct TouchpadParamsRaw {
  UINT versionNumber;
  UINT maxSupportedContacts;
  UINT legacyTouchpadFeatures;
  UINT systemBits;  // detection fields, read-only
  UINT userBits;    // user settings
  UINT sensitivityLevel;
  UINT cursorSpeed;
  UINT feedbackIntensity;
  UINT clickForceSensitivity;
  UINT rightClickZoneWidth;
  UINT rightClickZoneHeight;
};

namespace tpbits {
// systemBits
constexpr UINT kPresent = 1u << 0, kLegacyPresent = 1u << 1, kExternalMouse = 1u << 2, kEnabled = 1u << 3,
               kActive = 1u << 4, kFeedbackSupported = 1u << 5, kClickForceSupported = 1u << 6;
// userBits
constexpr UINT kAllowActiveWithMouse = 1u << 0, kFeedbackEnabled = 1u << 1, kTap = 1u << 2, kTapAndDrag = 1u << 3,
               kTwoFingerTap = 1u << 4, kRightClickZone = 1u << 5, kMouseAccel = 1u << 6, kPan = 1u << 7,
               kZoom = 1u << 8, kScrollReversed = 1u << 9;
}  // namespace tpbits

constexpr UINT kSpiGetTouchpadParameters = 0x00AE;
constexpr UINT kSpiSetTouchpadParameters = 0x00AF;

bool getTouchpadParams(TouchpadParamsRaw& out, DWORD* err = nullptr);
// Applies for the session only (no SPIF_UPDATEINIFILE), so a sign-out also restores the saved value.
bool setTouchpadParams(const TouchpadParamsRaw& p, DWORD* err = nullptr);
bool setTouchpadEnabled(bool enabled, DWORD* err = nullptr);
std::wstring describeTouchpadParams(const TouchpadParamsRaw& p);

}  // namespace p2t
