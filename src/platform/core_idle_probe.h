#ifndef GROOVEPUTER_CORE_IDLE_PROBE_H
#define GROOVEPUTER_CORE_IDLE_PROBE_H

#include <atomic>
#include <cstdint>

namespace CoreIdleProbe {
namespace detail {
// One writer, the core 0 tick ISR. Each tick changes just one counter.
// A stable idle count around the busy read gives a coherent pair without
// a lock or a 64-bit atomic. Unsigned differences survive counter wrap.
struct Ticks {
  std::atomic<uint32_t> idle{0};
  std::atomic<uint32_t> busy{0};

  inline __attribute__((always_inline)) void record(bool isIdle) {
    auto& counter = isIdle ? idle : busy;
    counter.store(counter.load(std::memory_order_relaxed) + 1u, std::memory_order_release);
  }

  bool read(uint32_t& idleTicks, uint32_t& totalTicks) const {
    for (int attempt = 0; attempt < 3; ++attempt) {
      const uint32_t before = idle.load(std::memory_order_acquire);
      const uint32_t used = busy.load(std::memory_order_acquire);
      if (before != idle.load(std::memory_order_acquire)) continue;
      idleTicks = before;
      totalTicks = before + used;
      return true;
    }
    return false;
  }
};
}  // namespace detail

// Call begin() from setup after the scheduler starts. A failed snapshot
// leaves both outputs untouched. A zero tick delta has no idle estimate.
#if defined(ESP32) || defined(ESP_PLATFORM)
bool begin();
bool snapshot(uint32_t& idleTicks, uint32_t& totalTicks);
#else
inline bool begin() { return false; }
inline bool snapshot(uint32_t&, uint32_t&) { return false; }
#endif
}  // namespace CoreIdleProbe

#endif  // GROOVEPUTER_CORE_IDLE_PROBE_H
