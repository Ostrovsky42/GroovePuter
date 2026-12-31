#pragma once

#include "../arrangement_style.h"
#include "../../state/generation_access.h"
#include "../ui_common.h"

namespace GenerationRows {

constexpr int kLeft = Layout::COL_1 + 1;
constexpr int kRight = Layout::CONTENT.w - Layout::CONTENT_PAD_X;
constexpr int kValue = 98;
constexpr int kTabY = Layout::CONTENT.y + 3;
constexpr int kRuleY = kTabY + 10;
constexpr int kPitch = 13;
constexpr int rowY(int index, int pitch = kPitch) { return kRuleY + 5 + pitch * index; }

inline void strip(IGfx& gfx, const UI::ArrangementStyle& p, UI::Panel panel,
                  const char* title, const char* help, const char* detail = nullptr) {
  gfx.fillRect(Layout::CONTENT.x, Layout::CONTENT.y, Layout::CONTENT.w,
               Layout::CONTENT.h, p.background);
  gfx.drawLine(kLeft - 1, kRuleY, kRight - 1, kRuleY, p.rule);
  if (UI::isHintOverlayActive() || panel == UI::Panel::Default) {
    gfx.setTextColor(p.ink);
    gfx.drawText(kLeft, kTabY, title);
    gfx.setTextColor(p.secondary);
    gfx.drawText(kRight - gfx.textWidth(help), kTabY, help);
    return;
  }
  const auto tab = [&](int x, UI::Panel id, const char* name) {
    const bool active = id == panel;
    if (active) gfx.fillRect(x - 1, kTabY - 1, gfx.textWidth(title) + 2, 10, p.chip);
    gfx.setTextColor(active ? p.chipText : p.secondary);
    gfx.drawText(x, kTabY, active ? title : name);
  };
  tab(kLeft, UI::Panel::Genre, "GENRE");
  tab(69, UI::Panel::Gen, GroovePuterState::legacyGenerationAllowed() ? "GEN" : "INPUT");
  tab(panel == UI::Panel::Gen && !GroovePuterState::legacyGenerationAllowed() ? 132 : 121,
      UI::Panel::Feel, "FEEL");
  if (detail) {
    gfx.setTextColor(p.secondary);
    gfx.drawText(kRight - gfx.textWidth(detail), kTabY, detail);
  }
}

// A filled value can be changed. A frame keeps read-only rows reachable
// without suggesting that left/right will change the setting.
inline void field(IGfx& gfx, const UI::ArrangementStyle& p, int index,
                  const char* label, const char* value, bool focused,
                  bool editable = true, const char* detail = nullptr, int pitch = kPitch) {
  const int y = rowY(index, pitch);
  gfx.setTextColor(focused ? p.text : p.secondary);
  gfx.drawText(kLeft, y, label);
  const int width = gfx.textWidth(value);
  if (focused) {
    if (editable) gfx.fillRect(kValue - 3, y - 2, width + 5, 11, p.cursor);
    else gfx.drawRect(kValue - 3, y - 2, width + 5, 11, p.secondary);
  }
  gfx.setTextColor(!editable ? p.secondary : focused ? p.background : p.text);
  gfx.drawText(kValue, y, value);
  if (detail) {
    const int x = kRight - gfx.textWidth(detail);
    if (x >= kValue + width + 6) {
      gfx.setTextColor(p.secondary);
      gfx.drawText(x, y, detail);
    }
  }
}

}  // namespace GenerationRows
