#pragma once
#include "../ui_theme.h"
#include "../ui_status_chrome.h"

namespace EditorHeader {

// Reserve space for the write state first. Drop secondary detail on a narrow display.
inline void draw(IGfx& gfx, const Rect& bounds, const char* address, const char* state,
                 const UI::ThemePalette& p, const char* detail = nullptr) {
  const int left = bounds.x + 4;
  const int right = bounds.x + bounds.w - 4 - gfx.textWidth(state);
  const int y = bounds.y + (bounds.h - gfx.fontHeight()) / 2;
  gfx.setTextColor(p.accent);
  gfx.drawText(left, y, address);
  const int after = left + gfx.textWidth(address) + 9;
  if (detail && after + gfx.textWidth(detail) + 4 <= right) {
    gfx.setTextColor(p.secondary);
    gfx.drawText(after, y, detail);
  }
  gfx.setTextColor(p.text);
  gfx.drawText(right, y, state);
}

template<class Bounds>
inline void transport(IGfx& gfx, const Bounds& bounds, const UI::UiStatusSnapshot& status,
                      const char* address) {
  const auto p = UI::themePalette();
  char line[48];
  std::snprintf(line, sizeof(line), "%u/%u %s %u %s%s%s",
                status.bar, status.totalBars, UI::uiStatusStateToken(status.state),
                status.bpm, UI::uiStatusClockToken(status.clock),
                status.liveMixLocked ? " LM" : "", status.dirty ? "*" : "");
  if (gfx.textWidth(address) + gfx.textWidth(line) + 12 > bounds.w) {
    // A four-digit song counter can crowd the address. Keep transport and lock state.
    std::snprintf(line, sizeof(line), "%s %u %s%s%s",
                  UI::uiStatusStateToken(status.state), status.bpm, UI::uiStatusClockToken(status.clock),
                  status.liveMixLocked ? " LM" : "", status.dirty ? "*" : "");
  }
  gfx.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, p.background);
  draw(gfx, {bounds.x, bounds.y, bounds.w, bounds.h}, address, line, p);
  gfx.drawLine(bounds.x + 3, bounds.y + bounds.h - 1, bounds.x + bounds.w - 4,
               bounds.y + bounds.h - 1, p.grid);
}
}  // namespace EditorHeader
