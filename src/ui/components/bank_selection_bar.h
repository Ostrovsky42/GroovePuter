#pragma once

#include <functional>
#include <string>

#include "../ui_core.h"

class BankSelectionBarComponent : public Component {
 public:
  struct State {
    int bank_count = 4;
    int selected_index = 0;
    int cursor_index = 0;
    bool show_cursor = false;
    bool song_mode = false;
  };

  struct Callbacks {
    std::function<void(int index)> onSelect;
  };

  BankSelectionBarComponent(std::string label, std::string letters);

  void setState(const State& state);
  void setCallbacks(Callbacks callbacks);
  int barHeight(IGfx& gfx) const;
  // Width of the right-aligned label + bank boxes, for sharing a row.
  int barWidth(IGfx& gfx) const;

  void setTrackCells(Rect first, int stride, int count) {
    setBoundaries({first.x, first.y, (count - 1) * stride + first.w, first.h});
    state_.bank_count = count;
    last_layout_ = {};
    last_layout_.bank_x = first.x;
    last_layout_.bank_y = first.y;
    last_layout_.box_size = first.w;
    last_layout_.spacing = stride - first.w;
    last_layout_.first_box_x = first.x;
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
    int first_box_x = 0;
    int box_size = 0;
    int spacing = 2;
    int bank_x = 0;
    int bank_y = 0;
  };

  bool computeLayout(IGfx& gfx, Layout& layout) const;
  char bankLetter(int index) const;

  std::string label_;
  std::string letters_;
  State state_{};
  Callbacks callbacks_{};
  mutable Layout last_layout_{};
  mutable bool last_layout_valid_ = false;
};
