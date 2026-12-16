#pragma once
#ifndef GROOVEPUTER_SEQTRAK_ROLL_PITCH_MAP_H
#define GROOVEPUTER_SEQTRAK_ROLL_PITCH_MAP_H

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include "components/melody_roll_geometry.h"

namespace SeqtrakRollPitchMap {
struct Result {
  MelodyRollGeometry::PitchMap map{};
  int firstStep{};
  int32_t cycle{};
  bool folded{};
};

// noteAt(i) returns the *displayed* projection {start, length, pitch}, in
// 1/16 Yamaha ticks. The caller applies origin and draft substitutions.
// scaleMask is null for chromatic or points to 128 scale membership flags.
// anchor incorporates any insert draft. No pointers are retained.
template <typename NoteAt>
Result build(unsigned count, int steps, int zoomBars, int activeStep,
             int focusStep, int anchor, int scroll, const bool* scaleMask,
             NoteAt noteAt) {
  using namespace MelodyRollGeometry;
  Result out{};
  steps = std::clamp(steps, 1, 128);
  if (zoomBars != 1 && zoomBars != 2 && zoomBars != 4) zoomBars = 1;
  activeStep = std::clamp(activeStep, 0, steps - 1);
  focusStep = std::clamp(focusStep, 0, steps - 1);
  anchor = std::clamp(anchor, 0, 127);
  count = std::min(count, 128u);
  const int windowSteps = kStepsPerBar * zoomBars;
  out.firstStep = (activeStep / windowSteps) * windowSteps;
  out.cycle = steps * kTickUnitsPerStep;
  const int32_t start = out.firstStep * kTickUnitsPerStep;
  const int32_t endWindow = start + windowSteps * kTickUnitsPerStep;
  int low = anchor, high = anchor;
  bool included[128]{};
  if (scaleMask) for (int p=0; p<128; ++p) included[p] = scaleMask[p];
  if (scaleMask) included[anchor] = true;
  for (unsigned i=0; i<count; ++i) {
    const auto note = noteAt(i);
    const int pitch = int(note.pitch);
    if (pitch < 0 || pitch > 127) continue;
    // Preserve RemoteFocus::stepFor semantics for pickup and out-of-range
    // onsets. Membership of the row itself is shared with the renderer.
    const int onsetStep = note.start < 0 ? steps - 1 :
        std::min(steps - 1, int(note.start / kTickUnitsPerStep));
    if (onsetStep == focusStep) {
      low = std::min(low, pitch); high = std::max(high, pitch);
      if (scaleMask) included[pitch] = true;
    }
    if (!scaleMask) continue;
    for (int offset : {0, int(out.cycle), -int(out.cycle)}) {
      const int64_t begin = int64_t(note.start) + offset;
      const int64_t end = std::min<int64_t>(begin + note.length, out.cycle);
      if (end > start && begin < endWindow && end > 0 && begin < out.cycle) {
        included[pitch] = true;
        break;
      }
    }
  }
  unsigned includedCount = 0;
  if (scaleMask) for (bool value : included) includedCount += value;
  out.folded = scaleMask && includedCount >= kRows;
  out.map = PitchMap::make(anchor, low, high, scroll,
                           out.folded ? included : nullptr);
  return out;
}
}

#endif  // GROOVEPUTER_SEQTRAK_ROLL_PITCH_MAP_H
