#pragma once
#include "../arrangement_style.h"
#include "relief.h"

namespace TrackRow {
struct Row {
  const char* label;
  const char* value;
  bool selected;
  bool stepsKnown{};
  uint16_t steps{};
  int cursor{-1};
  bool active{true};
  IGfxColor ink{};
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
  for (int s = 0; s < 16; ++s) {
    const int x = stepX(s);
    const bool cursor = r.selected && r.cursor == s;
    if (cursor) gfx.drawRect(x, y - 1, 9, 9, p.cursor);
    if (r.steps & (1u << s)) {
      const auto ink = r.active ? r.ink : p.divider;
      const int inset = cursor ? 2 : 1;
      if (cursor) gfx.fillRect(x + inset, y + 1, 9 - inset * 2, 5, ink);
      else Relief::raised(gfx, x + 1, y, 8, 7, ink);
    } else if (!cursor) {
      Relief::sunken(gfx, x + 1, y + 1, 8, 5, s % 4 == 0 ? p.cellBeat : p.cellOff);
    }
  }
}
}  // namespace TrackRow
