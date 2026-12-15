#pragma once

#include <algorithm>
#include <cstdint>

namespace SeqtrakRollLayout {
constexpr int kScreenWidth = 240;
constexpr int kScreenHeight = 135;
constexpr int kGridX = 16;
constexpr int kGridY = 20;
constexpr int kGridWidth = 224;
constexpr int kGridHeight = 102;
constexpr int kRowHeight = 6;
constexpr int kRows = kGridHeight / kRowHeight;
constexpr int kStepsPerBar = 16;
constexpr int kTickUnitsPerStep = 120 * 16;

inline int firstStep(int cursorStep, int zoomBars) {
  const int windowSteps = kStepsPerBar * zoomBars;
  return cursorStep / windowSteps * windowSteps;
}

inline int stepX(int step, int startStep, int zoomBars) {
  return kGridX + (step - startStep) * kGridWidth /
      (kStepsPerBar * zoomBars);
}

inline int positionX(int32_t position, int startStep, int zoomBars) {
  const int64_t delta = int64_t(position) - int64_t(startStep) * kTickUnitsPerStep;
  return kGridX + int(delta * kGridWidth /
      (int64_t(kStepsPerBar) * zoomBars * kTickUnitsPerStep));
}
}  // namespace SeqtrakRollLayout
