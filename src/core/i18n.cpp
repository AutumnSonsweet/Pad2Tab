#include "core/i18n.h"

#include <atomic>

namespace p2t::i18n {

namespace {
// Read by the input and hook threads when they build error text; written by the UI thread.
std::atomic<int> g_lang{int(Lang::En)};
}  // namespace

Lang current() { return Lang(g_lang.load(std::memory_order_relaxed)); }

void set(Lang lang) { g_lang.store(int(lang), std::memory_order_relaxed); }

Lang parse(const std::string& value, Lang fallback) {
  if (value == "zh") return Lang::Zh;
  if (value == "en") return Lang::En;
  return fallback;
}

const char* code(Lang lang) { return lang == Lang::Zh ? "zh" : "en"; }

}  // namespace p2t::i18n
