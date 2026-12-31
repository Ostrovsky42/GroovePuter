#pragma once

#include "../ui_common.h"
#include <algorithm>
#include <cstdio>

namespace UI {

// The same visual grammar as STEPS, within a one-pixel grid gutter.
enum class AreaFrame { Select, Copy, Paste };

inline void drawAreaFrame(IGfx& gfx, int x, int y, int right, int bottom,
                          AreaFrame phase, IGfxColor color) {
  if (phase == AreaFrame::Select) {
    gfx.drawRect(x, y, right - x + 1, bottom - y + 1, color);
    return;
  }
  const int dash = phase == AreaFrame::Copy ? 6 : 2;
  for (int edge : {y, bottom}) {
    gfx.fillRect(x, edge, 3, 1, color);
    for (int i = x + 5; i <= right - 5; i += dash + 3)
      gfx.fillRect(i, edge, std::min(dash, right - 4 - i), 1, color);
    gfx.fillRect(right - 2, edge, 3, 1, color);
  }
  for (int edge : {x, right}) {
    gfx.fillRect(edge, y, 1, 3, color);
    for (int i = y + 5; i <= bottom - 5; i += dash + 3)
      gfx.fillRect(edge, i, 1, std::min(dash, bottom - 4 - i), color);
    gfx.fillRect(edge, bottom - 2, 1, 3, color);
  }
}

inline void publishAreaInfo(AreaFrame phase, int cells, const char* address) {
  const bool selecting = phase == AreaFrame::Select;
  char label[24], hint[32];
  std::snprintf(label, sizeof(label), "%s %d CELL%s",
                selecting ? "SELECT" : phase == AreaFrame::Copy ? "COPY" : "PASTE",
                cells, cells == 1 ? "" : "S");
  std::snprintf(hint, sizeof(hint), "%s  CTRL+%c", address, selecting ? 'C' : 'V');
  publishShellInfo(label, hint);
}

} // namespace UI
