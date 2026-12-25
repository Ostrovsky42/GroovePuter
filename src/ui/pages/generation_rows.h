#pragma once

#include "../arrangement_style.h"
#include "../components/relief.h"
#include "../ui_common.h"

namespace GenerationRows {

constexpr int kLeft = Layout::COL_1 + 1;
constexpr int kRight = Layout::CONTENT.w - Layout::CONTENT_PAD_X;
constexpr int kValue = 98;
constexpr int kTabY = Layout::CONTENT.y + 3;
constexpr int kRuleY = kTabY + 10;
constexpr int rowY(int index) { return kRuleY + 5 + 13 * index; }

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
    const char* text = active ? title : name;
    if (active) Relief::raised(gfx, x - 3, kTabY - 2, gfx.textWidth(text) + 5, kRuleY - kTabY + 2, p.chip);
    gfx.setTextColor(active ? p.chipText : p.secondary);
    gfx.drawText(x, kTabY, text);
  };
  tab(kLeft, UI::Panel::Genre, "GENRE");
  tab(69, UI::Panel::Gen, "GEN");
  tab(121, UI::Panel::Feel, "FEEL");
  if (detail) {
    gfx.setTextColor(p.secondary);
    gfx.drawText(kRight - gfx.textWidth(detail), kTabY, detail);
  }
}

// A filled value can be changed. A frame keeps read-only rows reachable
// without suggesting that left/right will change the setting.
inline void field(IGfx& gfx, const UI::ArrangementStyle& p, int index,
                  const char* label, const char* value, bool focused,
                  bool editable = true, const char* detail = nullptr) {
  const int y = rowY(index);
  if (focused) Relief::row(gfx, 1, y - 2, Layout::CONTENT.w - 2, 11, p);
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
