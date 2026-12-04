#include "platform/win_util.h"

#include <cwctype>

namespace p2t::win {

std::wstring widen(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
  return w;
}

std::string narrow(const std::wstring& w) {
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(size_t(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}

std::wstring errorText(DWORD err) {
  wchar_t* msg = nullptr;
  const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
  // In English, the system's English text where it is installed; otherwise the user's language.
  if (i18n::current() == Lang::En)
    FormatMessageW(flags, nullptr, err, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), reinterpret_cast<wchar_t*>(&msg), 0,
                   nullptr);
  if (!msg) FormatMessageW(flags, nullptr, err, 0, reinterpret_cast<wchar_t*>(&msg), 0, nullptr);
  std::wstring text = tr(L"错误 ", L"Error ") + std::to_wstring(err);
  if (msg) {
    std::wstring m = msg;
    LocalFree(msg);
    while (!m.empty() && (m.back() == L'\n' || m.back() == L'\r' || m.back() == L' ')) m.pop_back();
    text += tr(L"：", L": ") + m;
  }
  return text;
}

std::wstring lower(std::wstring s) {
  for (auto& c : s) c = wchar_t(std::towlower(c));
  return s;
}

Lang systemLanguage() {
  return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE ? Lang::Zh : Lang::En;
}

void disableProcessThrottling() {
  PROCESS_POWER_THROTTLING_STATE s{};
  s.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
  s.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
  s.StateMask = 0;  // controlled and off: high QoS whatever the window state
  SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &s, sizeof(s));
}

void makeInputThread() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
  THREAD_POWER_THROTTLING_STATE s{};
  s.Version = THREAD_POWER_THROTTLING_CURRENT_VERSION;
  s.ControlMask = THREAD_POWER_THROTTLING_EXECUTION_SPEED;
  s.StateMask = 0;
  SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &s, sizeof(s));
}

int64_t qpcFreq() {
  static const int64_t f = [] {
    LARGE_INTEGER v;
    QueryPerformanceFrequency(&v);
    return int64_t(v.QuadPart);
  }();
  return f;
}

int64_t qpcNow() {
  LARGE_INTEGER v;
  QueryPerformanceCounter(&v);
  return v.QuadPart;
}

std::wstring processImageName(DWORD pid) {
  HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!h) return {};
  wchar_t buf[MAX_PATH * 2];
  DWORD len = DWORD(std::size(buf));
  std::wstring name;
  if (QueryFullProcessImageNameW(h, 0, buf, &len)) {
    std::wstring full(buf, len);
    const size_t slash = full.find_last_of(L"\\/");
    name = lower(slash == std::wstring::npos ? full : full.substr(slash + 1));
  }
  CloseHandle(h);
  return name;
}

uint16_t scanCodeOf(uint32_t vk) {
  return uint16_t(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX));
}

std::wstring keyName(uint32_t vk) {
  if (vk == 0) return L"";
  if (vk == VK_LBUTTON) return tr(L"鼠标左键", L"Left mouse button");
  if (vk == VK_RBUTTON) return tr(L"鼠标右键", L"Right mouse button");
  if (vk == VK_MBUTTON) return tr(L"鼠标中键", L"Middle mouse button");
  const uint16_t sc = scanCodeOf(vk);
  LONG lparam = LONG(sc & 0xFF) << 16;
  if ((sc & 0xFF00) == 0xE000) lparam |= 1 << 24;
  // Keys whose scan code alone is ambiguous with the numeric keypad.
  switch (vk) {
    case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_DIVIDE:
      lparam |= 1 << 24;
      break;
    default:
      break;
  }
  wchar_t buf[64];
  const int n = GetKeyNameTextW(lparam, buf, int(std::size(buf)));
  if (n > 0) return std::wstring(buf, size_t(n));
  wchar_t hex[16];
  wsprintfW(hex, L"VK 0x%02X", vk);
  return hex;
}

}  // namespace p2t::win
