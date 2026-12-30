#pragma once

#include <algorithm>
#include <cstdint>
#include "melody_roll_geometry.h"

namespace SeqtrakRollLayout {
using namespace MelodyRollGeometry;

inline int firstStep(int cursorStep, int zoomBars) {
  const int windowSteps = kStepsPerBar * zoomBars;
  return cursorStep / windowSteps * windowSteps;
}

inline int stepX(int step, int startStep, int zoomBars) {
  return kGridX + (step - startStep) * kGridWidth /
      (kStepsPerBar * zoomBars);
}

inline int positionX(int32_t position, int startStep, int zoomBars) {
  return MelodyRollGeometry::project(position, startStep * kTickUnitsPerStep,
      kStepsPerBar * zoomBars * kTickUnitsPerStep, kGridX, kGridWidth, false);
}
}  // namespace SeqtrakRollLayout
