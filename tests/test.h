// Minimal self-registering test harness (no external dependencies).
#pragma once
#include <cstdio>
#include <vector>

namespace t {
struct Case {
  const char* name;
  void (*fn)();
};
std::vector<Case>& registry();
extern int failures;
extern const char* current;
struct Reg {
  Reg(const char* n, void (*f)()) { registry().push_back({n, f}); }
};
}  // namespace t

#define TEST(name)                               \
  static void name();                            \
  static ::t::Reg reg_##name(#name, &name);      \
  static void name()

#define CHECK(c)                                                                              \
  do {                                                                                        \
    if (!(c)) {                                                                               \
      ++::t::failures;                                                                        \
      std::printf("  FAIL %s:%d [%s]: %s\n", __FILE__, __LINE__, ::t::current, #c);           \
    }                                                                                         \
  } while (0)

#define CHECK_EQ(a, b)                                                                                    \
  do {                                                                                                    \
    const long long a_ = (long long)(a), b_ = (long long)(b);                                             \
    if (a_ != b_) {                                                                                       \
      ++::t::failures;                                                                                    \
      std::printf("  FAIL %s:%d [%s]: %s == %s (%lld vs %lld)\n", __FILE__, __LINE__, ::t::current, #a, #b, a_, \
                  b_);                                                                                    \
    }                                                                                                     \
  } while (0)
