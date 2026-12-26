#ifndef GROOVEPUTER_GENERATION_IDIOM_PAIRED_GROOVE_REGISTER_H
#define GROOVEPUTER_GENERATION_IDIOM_PAIRED_GROOVE_REGISTER_H

#include "../../../scenes.h"
#include <cstdlib>

namespace GenreIdiom {
namespace paired_register {

// House A ends at 52. Above 71 the internal voice folds by octaves, while
// MIDI plays the written pitch. Keep both readings of a new B in agreement.
constexpr int kLow = 53, kHigh = 71;
enum class Result : uint8_t { Unchanged, Revoiced, Fallback, Wide };

// Pick a position for the entire line. Only use the next root as a tie
// breaker between equally faithful readings. Without it, stay near the call.
inline int startFor(int call, int low, int high, int end, uint8_t nextRootPc) {
  int best = -1, cost = 1000;
  for (int start = kLow + (call - kLow) % 12; start <= kHigh; start += 12) {
    if (start + low < kLow || start + high > kHigh) continue;
    const int seam = nextRootPc < 12 ? std::abs(start + end - (60 + nextRootPc)) : 0;
    const int score = 3 * seam + std::abs(start - call) / 12;
    if (score < cost) {
      best = start;
      cost = score;
    }
  }
  return best;
}

// On a new House reply only, after chord selection and gate placement.
// No attempt ever writes through a protected rest or changes a pitch class.
inline Result voice(SynthPattern& lead, uint8_t nextRootPc = 0xff, bool allowWide = false,
                    int guide = -1) {
  uint8_t step[SynthPattern::kSteps];
  int8_t offset[SynthPattern::kSteps] = {};
  int count = 0;
  for (int i = 0; i < SynthPattern::kSteps; ++i) {
    const auto& note = lead.steps[i];
    if (note.note < 0) continue;
    if (note.note < kLow || note.note > 79) return Result::Fallback;
    if (note.slide && i && note.note == lead.steps[i - 1].note) continue;
    step[count++] = i;
  }
  if (!count) return Result::Unchanged;
  const auto pitch = [&](int i) { return int(lead.steps[step[i]].note); };
  const int call = pitch(0), end = pitch(count - 1) - call;
  int start = -1;
  // Explicit P3 trial: only the middle note changes octave relative to
  // the anchors. One wide leap must resolve back towards the opening.
  if (allowWide && count == 3 && std::abs(end) <= 5 && pitch(1) != call) {
    for (int leap = -12; leap <= 12; ++leap) {
      if (std::abs(leap) < 10 || (call + leap - pitch(1)) % 12) continue;
      const int back = end - leap;
      if (leap * back >= 0 || std::abs(back) > 9) continue;
      start = startFor(call, leap < 0 ? leap : 0, leap > 0 ? leap : 0, end, nextRootPc);
      if (start >= 0) {
        offset[1] = leap;
        offset[2] = end;
        break;
      }
    }
  }
  const bool wide = start >= 0;
  if (!wide) {
    // For a pitch class and direction there is at most one interval
    // within nine semitones. Preserve unisons and never erase an octave.
    int low = 0, high = 0;
    for (int i = 1; i < count; ++i) {
      const int d = pitch(i) - pitch(i - 1);
      const int interval = d % 12;
      if ((d && !interval) || std::abs(interval) > 9) return Result::Fallback;
      const int n = offset[i - 1] + interval;
      if (n < low) low = n;
      if (n > high) high = n;
      if (high - low > kHigh - kLow) return Result::Fallback;
      offset[i] = n;
    }
    const int tail = offset[count - 1];
    // Leave space in P2 for the corresponding P3 turn. A third note
    // should develop the phrase without displacing both shared anchors.
    if (guide >= 0 && count == 2) {
      const int middle = guide - call;
      if (std::abs(middle) > 9 || std::abs(end - middle) > 9) return Result::Fallback;
      if (middle < low) low = middle;
      if (middle > high) high = middle;
    }
    if ((tail > 0) != (end > 0) || (tail < 0) != (end < 0)) return Result::Fallback;
    start = startFor(call, low, high, tail, nextRootPc);
    if (start < 0) return Result::Fallback;
  }
  bool changed = false;
  for (int i = 0; i < count; ++i) {
    const int before = pitch(i), after = start + offset[i];
    changed |= before != after;
    const int limit = i + 1 < count ? step[i + 1] : SynthPattern::kSteps;
    for (int s = step[i]; s < limit && lead.steps[s].note == before; ++s)
      lead.steps[s].note = static_cast<int8_t>(after);
  }
  return wide ? Result::Wide : changed ? Result::Revoiced : Result::Unchanged;
}

}  // namespace paired_register
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_PAIRED_GROOVE_REGISTER_H
