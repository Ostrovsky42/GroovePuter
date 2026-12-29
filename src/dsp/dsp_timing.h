#pragma once

#include <array>
#include <cstdint>

namespace DspTiming {
enum Stage { SynthA, SynthB, Dx, Drums, Effects, Other, Total, Count };
using Times = std::array<uint32_t, Count>;

struct Snapshot {
  Times average{};
  Times worst{};  // All rows come from the same slowest block.
};

// One audio block on a single core. Subtraction works across a counter wrap.
// Convert only after the sample loop so sub-microsecond work is counted too.
struct Cycles {
  uint32_t last{};
  Times elapsed{};

  void start(uint32_t now) { last = now; }
  void finish(Stage stage, uint32_t now) {
    elapsed[stage] += now - last;
    last = now;
  }
  Times microseconds(uint32_t mhz) const {
    Times result{};
    if (mhz) {
      for (int i = 0; i < Total; ++i) result[i] = elapsed[i] / mhz;
    }
    return result;
  }
};
}  // namespace DspTiming
