// Lock-free sample ring for latency / report-interval statistics. The writer (input thread) never
// blocks or allocates; readers copy and compute percentiles at their own pace.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace p2t {

class SampleRing {
 public:
  static constexpr size_t kSize = 8192;
  void add(uint32_t v) {
    const uint32_t i = next_.fetch_add(1, std::memory_order_relaxed);
    samples_[i % kSize].store(v, std::memory_order_relaxed);
  }
  // Copy of the most recent samples (up to kSize).
  std::vector<uint32_t> copy() const;
  uint32_t total() const { return next_.load(std::memory_order_relaxed); }
  void clear();

 private:
  std::atomic<uint32_t> next_{0};
  std::atomic<uint32_t> samples_[kSize]{};
};

struct Percentiles {
  size_t n = 0;
  uint32_t p50 = 0, p95 = 0, p99 = 0, max = 0;
};

// Nearest-rank percentiles; sorts its argument.
Percentiles percentiles(std::vector<uint32_t>& v);

}  // namespace p2t
