#pragma once

#include <array>
#include <cstdint>

namespace DspTiming {
enum Stage {
  SynthA, SynthB, Dx, Drums, Effects, Other, Total,
  // Detail rows are part of Drums, never added twice to the block.
  Kick, Snare, ClosedHat, OpenHat, MidTom, HighTom, Rim, Clap, Count
};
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
    if (!mhz) return result;
    uint32_t drumCycles = elapsed[Drums];  // shared beginSample()
    for (int i = Kick; i < Count; ++i) {
      drumCycles += elapsed[i];
      result[i] = elapsed[i] / mhz;
    }
    for (int i = 0; i < Total; ++i) result[i] = elapsed[i] / mhz;
    result[Drums] = drumCycles / mhz;
    return result;
  }
};
}  // namespace DspTiming
