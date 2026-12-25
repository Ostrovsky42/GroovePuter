#pragma once
#include "../ui_theme.h"
#include "../ui_status_chrome.h"
#include "../arrangement_style.h"
#include "relief.h"

namespace UI {
// The header (top) or footer strip: raised, with the theme's frame line at its inner edge.
void drawShellBand(IGfx& gfx, int x, int y, int w, int h, bool top);
void drawLiveStateWord(IGfx& gfx, int x, int y, const char* line,
                       const UiStatusSnapshot& status, IGfxColor color);
}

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
  // Same skeleton as the other pages: mark, name, transport, frame line.
  const auto skin = UI::arrangementStyle();
  UI::drawShellBand(gfx, bounds.x, bounds.y, bounds.w, bounds.h, true);
  const int right = bounds.x + bounds.w - 3 - gfx.textWidth(line);
  const bool marked = right >= 28 + gfx.textWidth(address);
  if (marked) {
    for (int i = 0; i < 3; ++i) {
      const int x = bounds.x + 4 + 5 * i;
      const auto color = UI::currentStyle == VisualStyle::RETRO_CLASSIC ? skin.track(i) : skin.live;
      gfx.drawLine(x, bounds.y + 10, x + 5, bounds.y + 4, color);
      gfx.drawLine(x + 1, bounds.y + 10, x + 6, bounds.y + 4, color);
    }
  }
  gfx.setTextColor(skin.text);
  gfx.drawText(bounds.x + (marked ? 24 : 3), bounds.y + 4, address);
  gfx.drawText(right, bounds.y + 4, line);
  UI::drawLiveStateWord(gfx, right, bounds.y + 4, line, status, skin.live);
}
}  // namespace EditorHeader
