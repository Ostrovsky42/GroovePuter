#pragma once

#include <algorithm>

#include "../screen_geometry.h"

namespace DrumGridGeometry {

// The local editor shows the 16 steps in four beats. Keep drawing and mouse
// input on the same spacing, including the silent gutters between beats.
constexpr int kEditorLabelWidth = 31;
constexpr int kEditorStepWidth = 12;
constexpr int kEditorBeatGap = 4;
constexpr int kEditorBeatWidth = 4 * kEditorStepWidth + kEditorBeatGap;
constexpr int kEditorWidth = 4 * kEditorBeatWidth - kEditorBeatGap;

constexpr int editorColumnX(int step) {
  return step * kEditorStepWidth + (step / 4) * kEditorBeatGap;
}

constexpr int editorStepAt(int x) {
  if (x < 0 || x >= kEditorWidth) return -1;
  const int step = (x % kEditorBeatWidth) / kEditorStepWidth;
  return step < 4 ? (x / kEditorBeatWidth) * 4 + step : -1;
}

// Height of one drum lane for grid bounds that start at boundsY. Pages hand
// the grid bounds that may run to the bottom of the screen, but the shell
// paints its performance HUD and footer over everything below CONTENT after
// the page draws, so lanes may only use the space above that band.
inline int laneHeight(int boundsY,
                      int boundsH,
                      int stepHeaderHeight,
                      int laneCount,
                      int shellContentBottom =
                          Layout::CONTENT.y + Layout::CONTENT.h) {
  const int usableBottom = std::min(boundsY + boundsH, shellContentBottom);
  const int available = std::max(1, usableBottom - boundsY - stepHeaderHeight);
  return std::max(1, available / std::max(1, laneCount));
}

}  // namespace DrumGridGeometry
