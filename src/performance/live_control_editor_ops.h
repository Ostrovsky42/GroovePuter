#pragma once

#include <algorithm>
#include <cmath>
#include "../dsp/mini_dsp_params.h"
#include "../../scenes.h"

namespace GroovePuterLiveControl {

// Rotate only the selected drum voice. Complete steps travel together,
// including timing, probability, velocity, accent and any per-step FX.
// Automation lanes and groove belong to the entire pattern and stay fixed.
inline void rotateDrumLane(DrumPatternSet& pattern, int voice, int steps) {
  if (voice < 0 || voice >= DrumPatternSet::kVoices) return;
  int shift = steps % DrumPattern::kSteps;
  if (shift < 0) shift += DrumPattern::kSteps;
  if (shift == 0) return;
  auto& lane = pattern.voices[voice].steps;
  std::rotate(lane, lane + DrumPattern::kSteps - shift,
              lane + DrumPattern::kSteps);
}

// Obtain the engine's declared factory default via a copy. Do not approximate
// defaults by counting increments (the current value may be off the step grid).
// Presets, waveform choices and engine changes are intentionally excluded.
inline bool continuousDefaultNormalized(const Parameter& parameter, float& out) {
  if (parameter.hasOptions() ||
      !std::isfinite(parameter.min()) || !std::isfinite(parameter.max()) ||
      parameter.max() <= parameter.min()) return false;
  Parameter copy = parameter;
  copy.reset();
  const float normalized = copy.normalized();
  if (!std::isfinite(normalized) || normalized < 0.0f || normalized > 1.0f)
    return false;
  out = normalized;
  return true;
}

}  // namespace GroovePuterLiveControl
