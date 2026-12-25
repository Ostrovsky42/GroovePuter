#pragma once

#include <functional>
#include <string>

#include "../ui_core.h"

class PatternSelectionBarComponent : public Component {
 public:
 struct State {
    int pattern_count = 8;
    int selected_index = -1;
    int cursor_index = 0;
    bool show_cursor = false;
    bool song_mode = false;
    int columns = 8;
  };

  struct Callbacks {
    std::function<void(int index)> onSelect;
  };

  explicit PatternSelectionBarComponent(std::string label);

  void setState(const State& state);
  void setCallbacks(Callbacks callbacks);
  int barHeight(IGfx& gfx) const;

  void setTrackCells(Rect first, int stride, int count) {
    setBoundaries({first.x, first.y, (count - 1) * stride + first.w, first.h});
    state_.pattern_count = count;
    last_layout_ = {};
    last_layout_.columns = count;
    last_layout_.bounds_x = first.x;
    last_layout_.row_y = first.y;
    last_layout_.pattern_size = first.w;
    last_layout_.pattern_height = first.h;
    last_layout_.spacing = stride - first.w;
    last_layout_valid_ = true;
  }

  bool handleEvent(UIEvent& ui_event) override;
  bool handleEventLegacy(UIEvent& ui_event) { return handleEvent(ui_event); }
  bool handleEventLegacyUnowned(UIEvent& ui_event) { return handleEvent(ui_event); }
  void draw(IGfx& gfx) override;

 private:
  struct Layout {
    int bounds_x = 0;
    int bounds_y = 0;
    int bounds_w = 0;
    int label_y = 0;
    int label_h = 0;
    int row_y = 0;
    int pattern_size = 0;
    int pattern_height = 0;
    int spacing = 4;
    int columns = 8;
    int rows = 1;
    int row_spacing = 0;
    int bar_height = 0;
  };

  bool computeLayout(IGfx& gfx, Layout& layout) const;

  std::string label_;
  State state_{};
  Callbacks callbacks_{};
  mutable Layout last_layout_{};
  mutable bool last_layout_valid_ = false;
};
