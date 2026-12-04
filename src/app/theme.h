// Panel colours, light and dark, following the Windows app theme.
#pragma once
#include <windows.h>

#include "app/gfx.h"

namespace p2t {

struct Theme {
  bool dark = false;
  Color bg, sidebar, card, cardBorder, divider;
  Color text, textMuted, textFaint;
  Color control, controlHover, controlPressed, controlBorder, controlBorderFocus;
  Color accent, accentHover, accentPressed, onAccent, accentSoft, accentSoftStrong;
  Color aux, auxSoft, auxText;
  Color success, successSoft, warning, warningSoft, danger, dangerSoft;
  Color surface, surfaceEdge, hatch, monitor, monitorEdge, handle;
  Color toggleOff, toggleOffBorder, knobOff;
  Color focusRing;
};

inline Theme lightTheme() {
  Theme t;
  t.dark = false;
  t.bg = rgb(0xF3F4F7);
  t.sidebar = rgb(0xFBFBFD);
  t.card = rgb(0xFFFFFF);
  t.cardBorder = rgb(0xE3E5EA);
  t.divider = rgb(0xE6E8EC);
  t.text = rgb(0x1B1D23);
  t.textMuted = rgb(0x5D6270);
  t.textFaint = rgb(0x8C91A0);
  t.control = rgb(0xFFFFFF);
  t.controlHover = rgb(0xF5F6F9);
  t.controlPressed = rgb(0xEDEFF3);
  t.controlBorder = rgb(0xD5D8DF);
  t.controlBorderFocus = rgb(0x4F5BF7);
  t.accent = rgb(0x4F5BF7);
  t.accentHover = rgb(0x4350E8);
  t.accentPressed = rgb(0x3843D3);
  t.onAccent = rgb(0xFFFFFF);
  t.accentSoft = rgb(0x4F5BF7, 0.12f);
  t.accentSoftStrong = rgb(0x4F5BF7, 0.20f);
  t.aux = rgb(0xF08A1C);
  t.auxSoft = rgb(0xF08A1C, 0.16f);
  t.auxText = rgb(0xB35F00);
  t.success = rgb(0x1E9E5A);
  t.successSoft = rgb(0x1E9E5A, 0.12f);
  t.warning = rgb(0xC77C02);
  t.warningSoft = rgb(0xE59A06, 0.14f);
  t.danger = rgb(0xD93848);
  t.dangerSoft = rgb(0xD93848, 0.10f);
  t.surface = rgb(0xECEEF2);
  t.surfaceEdge = rgb(0xC9CDD6);
  t.hatch = rgb(0x9AA0AE, 0.35f);
  t.monitor = rgb(0xE9EBF0);
  t.monitorEdge = rgb(0xC5C9D2);
  t.handle = rgb(0xFFFFFF);
  t.toggleOff = rgb(0xFFFFFF);
  t.toggleOffBorder = rgb(0x8C91A0);
  t.knobOff = rgb(0x5D6270);
  t.focusRing = rgb(0x1B1D23);
  return t;
}

inline Theme darkTheme() {
  Theme t;
  t.dark = true;
  t.bg = rgb(0x17181C);
  t.sidebar = rgb(0x1D1F24);
  t.card = rgb(0x22242A);
  t.cardBorder = rgb(0x30333B);
  t.divider = rgb(0x2C2F36);
  t.text = rgb(0xECEDF0);
  t.textMuted = rgb(0xA4A8B3);
  t.textFaint = rgb(0x767B88);
  t.control = rgb(0x2A2D34);
  t.controlHover = rgb(0x31343C);
  t.controlPressed = rgb(0x272A30);
  t.controlBorder = rgb(0x3A3E47);
  t.controlBorderFocus = rgb(0x8C95FF);
  t.accent = rgb(0x7B84FF);
  t.accentHover = rgb(0x8C94FF);
  t.accentPressed = rgb(0x6B74F0);
  t.onAccent = rgb(0x0E1030);
  t.accentSoft = rgb(0x7B84FF, 0.16f);
  t.accentSoftStrong = rgb(0x7B84FF, 0.26f);
  t.aux = rgb(0xFFA347);
  t.auxSoft = rgb(0xFFA347, 0.17f);
  t.auxText = rgb(0xFFB870);
  t.success = rgb(0x3DD68C);
  t.successSoft = rgb(0x3DD68C, 0.14f);
  t.warning = rgb(0xF5B93D);
  t.warningSoft = rgb(0xF5B93D, 0.14f);
  t.danger = rgb(0xFF6B78);
  t.dangerSoft = rgb(0xFF6B78, 0.14f);
  t.surface = rgb(0x2A2D34);
  t.surfaceEdge = rgb(0x464A55);
  t.hatch = rgb(0x8B90A0, 0.28f);
  t.monitor = rgb(0x2B2E36);
  t.monitorEdge = rgb(0x474B57);
  t.handle = rgb(0x17181C);
  t.toggleOff = rgb(0x2A2D34);
  t.toggleOffBorder = rgb(0x8B90A0);
  t.knobOff = rgb(0xC4C7CF);
  t.focusRing = rgb(0xFFFFFF);
  return t;
}

inline bool systemPrefersDark() {
  DWORD v = 1, size = sizeof(v);
  if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                   L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &size) != ERROR_SUCCESS)
    return false;
  return v == 0;
}

}  // namespace p2t
