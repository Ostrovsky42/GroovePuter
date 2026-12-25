#pragma once
#include "../arrangement_style.h"

namespace TrackRow {
struct Row {
  const char* label;
  const char* value;
  bool selected;
  bool stepsKnown{};
  uint16_t steps{};
  int cursor{-1};
  bool active{true};
  bool synth{};
  const char* mute{};
  bool muted{};
};

inline int stepX(int step) { return 41 + step * 10 + (step / 4) * 2; }

inline void draw(IGfx& gfx, const Rect& bounds, const Row& r, const UI::ArrangementStyle& p) {
  const int y = bounds.y;
  const int labelWidth = r.stepsKnown ? 27 : 88;
  if (r.selected) gfx.fillRect(bounds.x, y - 1, labelWidth, 10, p.cursor);
  gfx.setTextColor(r.selected ? p.background : r.active ? p.text : p.secondary);
  gfx.drawText(bounds.x + (r.stepsKnown ? 1 : 3), y, r.label);
  if (r.mute) {
    gfx.setTextColor(r.muted ? p.cursor : p.secondary);
    gfx.drawText(108, y, r.mute);
  }
  if (r.value) {
    gfx.setTextColor(r.selected || !r.stepsKnown ? p.text : p.secondary);
    gfx.drawText(bounds.x + bounds.w - gfx.textWidth(r.value), y, r.value);
  }
  if (!r.stepsKnown) return;
  const bool clean = UI::currentStyle == VisualStyle::MINIMAL;
  const IGfxColor off(clean ? 0x222A2D : 0x16324D);
  const IGfxColor beat(clean ? 0x343C3E : 0x20415F);
  for (int s = 0; s < 16; ++s) {
    const int x = stepX(s);
    const bool cursor = r.selected && r.cursor == s;
    if (cursor) gfx.drawRect(x, y - 1, 9, 9, p.cursor);
    if (r.steps & (1u << s)) {
      const auto ink = r.active ? (r.synth ? p.ink : p.text) : p.secondary;
      const int inset = cursor ? 2 : 1;
      gfx.fillRect(x + inset, y + 1, 9 - inset * 2, 5, cursor ? p.cursor : ink);
    } else if (!cursor) {
      gfx.fillRect(x + 1, y + 2, 7, 3, s % 4 == 0 ? beat : off);
    }
  }
}
}  // namespace TrackRow
