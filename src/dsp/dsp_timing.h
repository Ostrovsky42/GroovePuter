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
  CoreDrums, JoinWait, ParallelFrames, Dispatch, DrumVoices, DrumBus, Resume, Count
};
using Times = std::array<uint32_t, Count>;

// Worker and audio core use the same monotonic microsecond clock. Independent
// CPU cycle counters are only valid within one core. Job durations are much
// shorter than the 32-bit wrap interval.
struct JobTimes {
  uint32_t submitted, started, voicesDone, finished;
};

struct JobTotals {
  uint32_t dispatch = 0, voices = 0, fx = 0, resume = 0;
  uint32_t longest = 0;
  uint8_t peakStep = 0;

  void add(const JobTimes& job, uint32_t joinStart, uint32_t joined, uint8_t step) {
    dispatch += job.started - job.submitted;
    voices += job.voicesDone - job.started;
    fx += job.finished - job.voicesDone;
    // If the result was ready before CPU1 asked for it, CPU1 was doing
    // useful work, not waiting to be woken by CPU0.
    const uint32_t wake = joined - job.finished;
    if (wake < joined - joinStart) resume += wake;
    const uint32_t duration = job.finished - job.submitted;
    if (duration > longest) {
      longest = duration;
      peakStep = step;
    }
  }
};

struct Snapshot {
  RenderMode mode = RenderMode::Serial;
  uint32_t idleTicks = 0;
  uint32_t totalTicks = 0;
  uint32_t worstStep = 0, lateStep = 0, lateAtStep = 0;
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
