#pragma once

#include <array>
#include <cstdint>

enum class RenderMode : uint8_t { Serial, Dual, Detail };

namespace DspTiming {
enum Stage {
  SynthA, SynthB, Dx, Drums, Effects, Other, Total,
  // Detail rows are part of Drums, never added twice to the block.
  Kick, Snare, ClosedHat, OpenHat, MidTom, HighTom, Rim, Clap,
  // CPU0 runs concurrently. JoinWait is already part of Drums on CPU1.
  CoreDrums, JoinWait, ParallelFrames, Count
};
using Times = std::array<uint32_t, Count>;

struct Snapshot {
  RenderMode mode = RenderMode::Serial;
  uint32_t idleTicks = 0;
  uint32_t totalTicks = 0;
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
    for (int i = Kick; i <= Clap; ++i) {
      drumCycles += elapsed[i];
      result[i] = elapsed[i] / mhz;
    }
    for (int i = 0; i < Total; ++i) result[i] = elapsed[i] / mhz;
    result[Drums] = drumCycles / mhz;
    result[CoreDrums] = elapsed[CoreDrums] / mhz;
    result[JoinWait] = elapsed[JoinWait] / mhz;
    return result;
  }
};
}  // namespace DspTiming
