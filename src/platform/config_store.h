#pragma once
#include <string>

#include "core/config.h"

namespace p2t {

std::wstring configPath();  // %APPDATA%\Pad2Tab\config.ini
bool loadConfig(AppConfig& out);  // false if missing (defaults returned)
bool saveConfig(const AppConfig& c, std::wstring& error);

}  // namespace p2t
