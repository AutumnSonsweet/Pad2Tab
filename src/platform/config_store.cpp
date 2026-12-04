#include "platform/config_store.h"

#include <windows.h>

#include "core/i18n.h"
#include "platform/win_util.h"

namespace p2t {

std::wstring configPath() {
  wchar_t buf[MAX_PATH];
  const DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
  std::wstring dir = (n > 0 && n < MAX_PATH) ? std::wstring(buf, n) : L".";
  return dir + L"\\Pad2Tab\\config.ini";
}

bool loadConfig(AppConfig& out) {
  out = AppConfig{};
  HANDLE f = CreateFileW(configPath().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  LARGE_INTEGER size{};
  GetFileSizeEx(f, &size);
  std::string text;
  if (size.QuadPart > 0 && size.QuadPart < (1 << 20)) {
    text.resize(size_t(size.QuadPart));
    DWORD read = 0;
    if (!ReadFile(f, text.data(), DWORD(text.size()), &read, nullptr)) read = 0;
    text.resize(read);
  }
  CloseHandle(f);
  out = parseConfig(text);
  return true;
}

bool saveConfig(const AppConfig& c, std::wstring& error) {
  const std::wstring path = configPath();
  const std::wstring dir = path.substr(0, path.find_last_of(L'\\'));
  CreateDirectoryW(dir.c_str(), nullptr);
  const std::wstring tmp = path + L".tmp";
  HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f == INVALID_HANDLE_VALUE) {
    error = tr(L"无法写入 ", L"Cannot write ") + tmp + L": " + win::errorText(GetLastError());
    return false;
  }
  const std::string text = serializeConfig(c);
  DWORD written = 0;
  const BOOL ok = WriteFile(f, text.data(), DWORD(text.size()), &written, nullptr) && written == text.size();
  FlushFileBuffers(f);
  CloseHandle(f);
  if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    error = tr(L"保存设置失败：", L"Could not save the settings: ") + win::errorText(GetLastError());
    DeleteFileW(tmp.c_str());
    return false;
  }
  return true;
}

}  // namespace p2t
