#pragma once

#include "../ui_core.h"
#include "../ui_colors.h"
#include "src/dsp/miniacid_engine.h"
#include <functional>

/**
 * Reusable Drum Sequencer Grid Component.
 * 
 * Projects the eight stored voices onto seven playable lanes. Accent is a property of each hit
 * and is rendered inside the hit cell; there is no aggregate accent row.
 * Supports mouse interaction and visual highlighting.
 */
class DrumSequencerGridComponent : public Component {
 public:
  // Callbacks and contexts pass original physical voice IDs, never row indices.
  struct Callbacks {
    std::function<void(int step, int voice)> onToggle;
    std::function<int()> cursorStep;
    std::function<int()> cursorVoice;
    std::function<bool()> gridFocused;
    std::function<int()> currentStep;
    std::function<bool(int step, int voice)> isSelected;
  };

  DrumSequencerGridComponent(MiniAcid& mini_acid, Callbacks callbacks);

  bool handleEvent(UIEvent& ui_event) override;
  void draw(IGfx& gfx) override;
  void setStyle(GrooveboxStyle style) {
    view_ = style == GrooveboxStyle::AMBER ? View::Amber : View::Uniform;
  }
  void useEditorLayout() { view_ = View::Editor; }

 private:
  struct GridLayout {
    int bounds_x = 0;
    int bounds_y = 0;
    int bounds_w = 0;
    int bounds_h = 0;
    int grid_x = 0;
    int grid_y = 0;
    int grid_w = 0;
    int grid_h = 0;
    int grid_right = 0;
    int grid_bottom = 0;
    int cell_w = 0;
    int stripe_h = 0;
  };

  void drawMinimalStyle(IGfx& gfx, const GridLayout& layout);
  void drawRetroClassicStyle(IGfx& gfx, const GridLayout& layout);
  void drawAmberStyle(IGfx& gfx, const GridLayout& layout);

  bool computeLayout(GridLayout& layout) const;

  MiniAcid& mini_acid_;
  Callbacks callbacks_;
  enum class View : uint8_t { Uniform, Amber, Editor };
  View view_ = View::Uniform;
};

// Grid and browser lane name prefixed by its project mute key (4KIK ... 0PR2).
const char* drumVoiceKeyLabel(const std::string& engine, int voice);
