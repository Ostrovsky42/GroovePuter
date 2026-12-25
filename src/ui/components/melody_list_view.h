#pragma once
#include "../phrase_notes_view.h"
#include "../ui_theme.h"
#include "../arrangement_style.h"
#include "../ui_utils.h"

namespace MelodyListView {
struct Layout {
  Rect content;
  int listTop, overview, status, detail;
};

template<class Bounds>
inline Layout layout(const Bounds& b) {
  return {{b.x, b.y, b.w, b.h}, b.y + 12, b.y + 68, b.y + 72, b.y + 82};
}

// A ringing tail past the next note's start: one thin line at mid-height of
// the note row, not a comb that reads as grey noise.
inline void drawMutedTail(IGfx& gfx, int fromX, int toX, int y, int h, IGfxColor color) {
  if (toX > fromX) gfx.fillRect(fromX, y + h / 2, toX - fromX, 1, color);
}

inline void highlight(IGfx& gfx, const Rect& bounds, int y, bool selected, bool inBarSelection) {
    constexpr int kRowH=11;
    if (selected) {
      gfx.fillRect(bounds.x + 2, y - 1, bounds.w - 6, kRowH - 1,
                   UI::themePalette().panel);
      gfx.drawRect(bounds.x + 2, y - 1, bounds.w - 6, kRowH - 1, UI::arrangementStyle().text);
    } else if (inBarSelection) {
      gfx.drawRect(bounds.x + 2, y - 1, bounds.w - 6, kRowH - 1, UI::arrangementStyle().text);
    }

}

template<class Index, class Top, class NoteAt, class Accent>
void draw(IGfx& gfx, const Layout& layout, const Index* order, Top top,
                    int selectedIndex, int count, int cycle, IGfxColor color,
                    bool mono, bool barSelected, uint32_t focusBarStart,
                    NoteAt noteAt, Accent accent, int playPos, const UI::ArrangementStyle* skin = nullptr) {
  const uint32_t focusBarEnd = focusBarStart + PhraseNotesView::bar;
  constexpr int kRows = 5;
  constexpr int kRowH = 11;

  const auto& bounds = layout.content;
  const int laneX = bounds.x + 62;
  const int laneW = bounds.w - 62 - 4;
  const int listTop = layout.listTop;

  for (int beat = 0; beat < 4; ++beat) {
    const int beatX = laneX + (laneW * beat) / 4;
    gfx.fillRect(beatX, listTop - 2, 1, kRows * kRowH + 2, skin ? skin->rule : UI::arrangementStyle().secondary);
  }

  for (int row = 0; row < kRows; ++row) {
    const uint16_t index = static_cast<uint16_t>(top + row);
    if (index >= count) break;
    const uint16_t eventIndex = order[index];
    auto event = noteAt(eventIndex);
    if (event.start < 0) event.start += cycle;
    const bool selected = eventIndex == selectedIndex;
    const bool inBarSelection =
        barSelected && uint32_t(event.start) >= focusBarStart && uint32_t(event.start) < focusBarEnd;
    const int y = listTop + row * kRowH;

    if (skin && selected)
      gfx.fillRect(bounds.x + 3, y, 52, 10, skin->cursor);
    else
      highlight(gfx, bounds, y, selected, inBarSelection);

    char label[16];
    char name[8];
    formatNoteName(event.pitch, name, sizeof(name));
    std::snprintf(label, sizeof(label), "%02u %s",
                  static_cast<unsigned>(index) + 1u, name);
    gfx.setTextColor(skin ? (selected ? skin->background : skin->text)
                          : (selected ? UI::arrangementStyle().text : UI::arrangementStyle().secondary));
    gfx.drawText(bounds.x + 5, y + 1, label);

    const uint32_t barTicks = PhraseNotesView::bar;
    const uint32_t start = event.start % barTicks;
    uint32_t audibleEnd = event.start +
        event.length;
    if (mono) for (uint16_t i = 0; i < count; ++i) {
      const int other = noteAt(i).start;
      if (other > event.start && uint32_t(other) < audibleEnd) audibleEnd = other;
    }
    const uint32_t storedEnd = event.start +
        event.length;

    const auto toX = [&](uint32_t tick) -> int {
      const uint32_t clamped = tick > barTicks ? barTicks : tick;
      return laneX + static_cast<int>(
          (clamped * static_cast<uint32_t>(laneW)) / barTicks);
    };
    const int x0 = toX(start);
    const int xAudible = toX(audibleEnd % barTicks == 0 && audibleEnd >= barTicks
                                 ? barTicks
                                 : audibleEnd - (event.start - start));
    const int xEnd = toX(storedEnd - (event.start - start));
    const bool accented = accent(eventIndex);
    const IGfxColor fill = selected ? (skin ? skin->cursor : UI::arrangementStyle().text) : (accented ? UI::arrangementStyle().mark : color);
    if (xAudible > x0) gfx.fillRect(x0, y + 2, xAudible - x0, 5, fill);
    drawMutedTail(gfx, xAudible, xEnd, y + 2, 5, fill);
    if (accented && selected) {
      gfx.fillRect(x0, y + 1, std::max(1, xEnd - x0), 1, UI::arrangementStyle().mark);
    }
  }

  const auto p = UI::themePalette();
  if (count > kRows) {
    const int x = bounds.x + bounds.w - 3;
    const int height = kRows * kRowH - 1;
    const int thumb = std::max(6, kRows * height / count);
    const int offset = std::min<int>(top, count - kRows) * (height - thumb) / (count - kRows);
    gfx.fillRect(x, listTop, 2, height, p.grid);
    gfx.fillRect(x, listTop + offset, 2, thumb, p.secondary);
  }
  if (cycle <= 0) return;
  const int x = bounds.x + 4, width = bounds.w - 8, y = layout.overview;
  const auto position = [&](int t) {
    return x + int((int64_t(t) * width) / cycle);
  };
  gfx.fillRect(x, y, width, 2, p.grid);
  for (int t = PhraseNotesView::bar; t < cycle; t += PhraseNotesView::bar)
    gfx.fillRect(position(t), y - 1, 1, 4, p.secondary);
  for (int i = 0; i < count; ++i) {
    const auto n = noteAt(i);
    const int start = (n.start % cycle + cycle) % cycle;
    const int end = start + std::max(1, int(n.length));
    const bool sounding = playPos >= 0 && (playPos - start + cycle) % cycle < n.length;
    const auto ink = sounding ? UI::arrangementStyle().live : i == selectedIndex ? p.text : color;
    gfx.fillRect(position(start), y, std::max(1, position(std::min(end, cycle)) - position(start)), 2, ink);
    if (end > cycle)
      gfx.fillRect(x, y, std::max(1, position(std::min(end - cycle, cycle)) - x), 2, ink);
  }
  if (playPos >= 0)
    gfx.fillRect(std::min(x + width - 2, position(playPos % cycle)), y - 1, 2, 4, UI::arrangementStyle().live);
}
}  // namespace MelodyListView
