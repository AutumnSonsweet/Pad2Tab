#pragma once
#include <windows.h>

#include <cstdint>
#include <string>

#include "core/i18n.h"

namespace p2t::win {

std::wstring widen(const std::string& utf8);
std::string narrow(const std::wstring& wide);
std::wstring errorText(DWORD err);  // "Error 5: Access is denied."
std::wstring lower(std::wstring s);

int64_t qpcNow();
int64_t qpcFreq();
inline double qpcToUs(int64_t ticks) { return double(ticks) * 1e6 / double(qpcFreq()); }
inline int64_t usToQpc(double us) { return int64_t(us * double(qpcFreq()) / 1e6); }

// Opts the process out of power throttling (EcoQoS). Windows otherwise runs a process whose window
// is in the background on efficiency cores at low clock, which delays touchpad input while the
// game is in front.
// Chinese if the Windows display language is Chinese, else English.
Lang systemLanguage();
void disableProcessThrottling();
// For the threads on the input path (Raw Input, low-level hooks): highest non-realtime priority and
// never throttled, so they wake promptly even when the game keeps every core busy.
void makeInputThread();

// Lower-case executable file name of a process ("osu!.exe"); empty if it cannot be opened.
std::wstring processImageName(DWORD pid);

// Display name of a virtual key ("X", "F9", "Space").
std::wstring keyName(uint32_t vk);

// Scan code (with 0xE0 prefix in the high byte for extended keys) for SendInput.
uint16_t scanCodeOf(uint32_t vk);

}  // namespace p2t::win
