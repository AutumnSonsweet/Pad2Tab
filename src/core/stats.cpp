#include "core/stats.h"

#include <algorithm>
#include <cmath>

namespace p2t {

std::vector<uint32_t> SampleRing::copy() const {
  const uint32_t total = next_.load(std::memory_order_relaxed);
  const size_t n = std::min<size_t>(total, kSize);
  std::vector<uint32_t> out;
  out.reserve(n);
  for (size_t i = 0; i < n; ++i) out.push_back(samples_[i].load(std::memory_order_relaxed));
  return out;
}

void SampleRing::clear() {
  next_.store(0, std::memory_order_relaxed);
}

Percentiles percentiles(std::vector<uint32_t>& v) {
  Percentiles p;
  p.n = v.size();
  if (v.empty()) return p;
  std::sort(v.begin(), v.end());
  auto rank = [&](double q) {
    size_t k = size_t(std::ceil(q * double(v.size())));
    if (k == 0) k = 1;
    return v[std::min(k, v.size()) - 1];
  };
  p.p50 = rank(0.50);
  p.p95 = rank(0.95);
  p.p99 = rank(0.99);
  p.max = v.back();
  return p;
}

}  // namespace p2t
