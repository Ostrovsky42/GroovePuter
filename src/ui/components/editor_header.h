#pragma once
#include "../ui_theme.h"
#include "../ui_common.h"

namespace EditorHeader {

// Reserve space for the write state first. Drop secondary detail on a narrow display.
inline void draw(IGfx& gfx, const Rect& bounds, const char* address, const char* state,
                 const UI::ThemePalette& p, const char* detail = nullptr) {
  const int left = bounds.x + 4;
  const int right = bounds.x + bounds.w - 4 - gfx.textWidth(state);
  const int y = bounds.y + (bounds.h - gfx.fontHeight()) / 2;
  gfx.setTextColor(p.text);
  gfx.drawText(left, y, address);
  const int after = left + gfx.textWidth(address) + 9;
  if (detail && after + gfx.textWidth(detail) + 4 <= right) {
    gfx.setTextColor(p.secondary);
    gfx.drawText(after, y, detail);
  }
  gfx.setTextColor(p.text);
  gfx.drawText(right, y, state);
}

inline void transport(IGfx& gfx, const LayoutRect&, const UI::UiStatusSnapshot& status,
                      const char* title) {
  UI::drawStatusChrome(gfx, status, title);
}

}  // namespace EditorHeader
