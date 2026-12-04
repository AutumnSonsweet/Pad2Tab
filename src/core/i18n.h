// UI language. Chinese or English, chosen at startup (the system UI language unless the user
// picked one) and switchable from the panel. User-visible text picks its form with tr(zh, en) at
// the moment it is built, so text built earlier keeps its language until it is rebuilt.
#pragma once
#include <string>

namespace p2t {

enum class Lang : int { Zh, En };

namespace i18n {
Lang current();
void set(Lang lang);
// Config value: "zh", "en", or "" (follow the system).
Lang parse(const std::string& value, Lang fallback);
const char* code(Lang lang);
}  // namespace i18n

inline const wchar_t* tr(const wchar_t* zh, const wchar_t* en) { return i18n::current() == Lang::Zh ? zh : en; }

}  // namespace p2t
