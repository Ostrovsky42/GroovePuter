#pragma once

#include <cstddef>
#include <cstdint>

namespace DrumSpan {
// About one 96-PPQN tick at 97 BPM. Short tails run on the audio core.
constexpr size_t kFrames = 160;
constexpr size_t kMinJob = 16;

// Called after the current frame's tick and retriggers. Never speculate past
// a clock boundary: even a non-step tick can change a hit, mix or pattern.
inline size_t beforeTick(size_t remaining, uint64_t phase, uint64_t increment) {
  const auto limit = remaining < kFrames ? remaining : kFrames;
  if (!limit || !increment) return limit;
  if (phase > UINT32_MAX || increment > UINT32_MAX) return 1;
  const uint32_t following = (UINT32_MAX - static_cast<uint32_t>(phase)) /
                             static_cast<uint32_t>(increment);
  return following >= limit ? limit : following + 1;
}
inline size_t beforeRepeat(size_t limit, int counter) {
  if (counter <= 0) return 1;
  return static_cast<size_t>(counter) < limit ? static_cast<size_t>(counter) : limit;
}
}  // namespace DrumSpan
