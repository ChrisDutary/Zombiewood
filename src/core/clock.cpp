#include "core/clock.h"

#include <atomic>
#include <chrono>

namespace zw::clock {
namespace {
std::atomic<std::int64_t> g_offset_us{0};
}

void SetWallOffset(std::int64_t seconds) { g_offset_us.store(seconds * 1000000, std::memory_order_relaxed); }
std::int64_t WallOffset() { return g_offset_us.load(std::memory_order_relaxed) / 1000000; }

std::int64_t WallNowUs() {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  return std::chrono::duration_cast<std::chrono::microseconds>(now).count() + g_offset_us.load(std::memory_order_relaxed);
}

}  // namespace zw::clock
