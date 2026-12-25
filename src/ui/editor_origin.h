#pragma once
#include "components/melody_roll_geometry.h"

namespace GroovePuterUi {
enum class EditorView : uint8_t { Hub, Drums, Roll, List, Steps };

// The local page stays alive under Studio. Only musical coordinates cross over.
struct EditorOrigin {
  static constexpr int8_t Free = -1, Sampler = -2;
  int32_t position{-1};
  int8_t track{Free}, pitch{-1};
  EditorView view{EditorView::Hub};

  int step() const {
    return position < 0 ? -1 : position / MelodyRollGeometry::kTickUnitsPerStep;
  }
  static EditorOrigin atStep(int track, int step, EditorView view) {
    return {step < 0 ? -1 : step * MelodyRollGeometry::kTickUnitsPerStep,
            static_cast<int8_t>(track), -1, view};
  }
};
}  // namespace GroovePuterUi
