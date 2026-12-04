#include <cstring>

#include "test.h"

namespace t {
std::vector<Case>& registry() {
  static std::vector<Case> r;
  return r;
}
int failures = 0;
const char* current = "";
}  // namespace t

int main(int argc, char** argv) {
  const char* filter = argc > 1 ? argv[1] : nullptr;
  int run = 0;
  for (const auto& c : t::registry()) {
    if (filter && !std::strstr(c.name, filter)) continue;
    t::current = c.name;
    const int before = t::failures;
    c.fn();
    ++run;
    std::printf("%s %s\n", t::failures == before ? "ok  " : "FAIL", c.name);
  }
  std::printf("\n%d tests, %d failed checks\n", run, t::failures);
  return t::failures == 0 ? 0 : 1;
}
