#ifndef GROOVEPUTER_UI_RHYTHM_BROWSER_VIEW_H
#define GROOVEPUTER_UI_RHYTHM_BROWSER_VIEW_H

#include <algorithm>
#include <cstdint>
#include <cstdio>

#include "../../generation/rhythm_browser/rhythm_browser_selection.h"
#include "../ui_core.h"
#include "../ui_widgets.h"

// Drawing of the rhythm browser, shared by the local DRUMS page and the SEQTRAK
// import. It knows a Selection, a palette and plain miniature rows; it knows
// nothing about the engine, scene or device. Owners supply destination and action.
namespace RhythmBrowserView {

constexpr int kStateY = 51;  // audition state line, only while hearing
constexpr int kHintY = 61;   // shared key hint
constexpr int kOwnerY = 71;  // first line the owner draws

struct Palette {
  IGfxColor bg;
  IGfxColor title;
  IGfxColor text;
  IGfxColor muted;
  IGfxColor line;     // beat lines in the miniature
  IGfxColor skipped;
  IGfxColor cursor;
  IGfxColor drums;
  IGfxColor divider;  // miniature rows that will not be written
};

// Per row, a bit per step. soft (may be null) marks hits below the ghost
// velocity, drawn as a dim dot; skippedRows is a bit per row drawn in the
// skipped colour. rows == 0 or hit == nullptr draws no miniature.
struct Miniature {
  uint8_t rows = 0;
  const uint16_t* hit = nullptr;
  const uint16_t* soft = nullptr;
  uint16_t skippedRows = 0;
  int x = 186;  // relative to the content rectangle
  int y = 10;
};

struct Options {
  const char* title = "RHYTHMS";
  const char* destination = nullptr;
  const char* action = nullptr;
  int infoX = 125;              // where "VAR n/m bpm" starts on the title line
  const char* state = nullptr;  // PENDING NEXT BAR / SOLO / WITH SONG, null = none
  bool highlightSelection = false;
};

inline void drawMiniature(IGfx& gfx, const Rect& b, const Palette& palette,
                          const Miniature& mini) {
  if (!mini.hit || mini.rows == 0) return;
  const int mx = b.x + mini.x;
  const int my = b.y + mini.y;
  const int gridBottom = my + mini.rows * 6 - 2;
  for (int step = 4; step < 16; step += 4)
    gfx.drawLine(mx + step * 3 - 1, my, mx + step * 3 - 1, gridBottom, palette.line);
  for (int row = 0; row < mini.rows; ++row) {
    const int rowY = my + row * 6;
    const bool skipped = (mini.skippedRows >> row) & 1u;
    for (int step = 0; step < 16; ++step) {
      const uint16_t bit = static_cast<uint16_t>(1u << step);
      if (!(mini.hit[row] & bit)) continue;
      const int cellX = mx + step * 3;
      if (mini.soft && (mini.soft[row] & bit)) {
        gfx.fillRect(cellX, rowY + 1, 2, 1, skipped ? palette.skipped : palette.drums);
      } else {
        gfx.fillRect(cellX, rowY, 2, 4, skipped ? palette.skipped : palette.drums);
      }
    }
  }
}

inline void draw(IGfx& gfx, const Rect& b, const RhythmBrowser::Selection& sel,
                 const Palette& palette, const Options& options, const Miniature& mini) {
  gfx.fillRect(b.x, b.y, b.w, b.h, palette.bg);
  gfx.drawRect(b.x + 1, b.y, b.w - 2, b.h, palette.divider);
  gfx.setTextColor(palette.title);
  char title[40];
  std::snprintf(title, sizeof(title), "%s [%s]", options.title,
                RhythmBrowser::Selection::groupLabel(sel.group));
  Widgets::drawClippedText(gfx, b.x + 3, b.y + 1, options.infoX - 10, title);

  RhythmBrowser::Descriptor adjacent{};
  gfx.setTextColor(palette.muted);
  const bool inGroup = sel.inGroup();
  if (inGroup && RhythmBrowser::descriptorAt(sel.neighbor(-1), adjacent))
    gfx.drawText(b.x + 12, b.y + 11, adjacent.name);
  RhythmBrowser::Descriptor descriptor{};
  if (!inGroup) {
    gfx.setTextColor(palette.title);
    gfx.drawText(b.x + 3, b.y + 21, ">");
    gfx.drawText(b.x + 12, b.y + 21, "EMPTY");
  } else if (sel.descriptor(descriptor)) {
    gfx.setTextColor(palette.title);
    if (options.highlightSelection) {
      const int width = mini.x - 12;
      gfx.fillRect(b.x + 8, b.y + 20, width, 9, palette.cursor);
      gfx.setTextColor(palette.bg);
    } else {
      gfx.drawText(b.x + 3, b.y + 21, ">");
    }
    gfx.drawText(b.x + 12, b.y + 21, descriptor.name);
    gfx.setTextColor(palette.muted);
    const uint8_t nextIndex = sel.neighbor(1);
    if (RhythmBrowser::descriptorAt(nextIndex, adjacent)) {
      gfx.drawText(b.x + 12, b.y + 31, adjacent.name);
      // The fourth line: the rhythm after the next one, in the same group.
      const uint8_t after = sel.neighbor(1, nextIndex);
      RhythmBrowser::Descriptor item{};
      if (after != sel.index && RhythmBrowser::descriptorAt(after, item))
        gfx.drawText(b.x + 12, b.y + 41, item.name);
    }
    // VAR, not P: P is the STYLE level elsewhere on DRUMS.
    char info[40];
    if (descriptor.bpmMin && descriptor.bpmMax > descriptor.bpmMin)
      std::snprintf(info, sizeof(info), "VAR %u/%u %u-%u",
                    unsigned(sel.variant + 1), unsigned(descriptor.variantCount),
                    unsigned(descriptor.bpmMin), unsigned(descriptor.bpmMax));
    else if (descriptor.bpmMin)
      std::snprintf(info, sizeof(info), "VAR %u/%u %u",
                    unsigned(sel.variant + 1), unsigned(descriptor.variantCount),
                    unsigned(descriptor.bpmMin));
    else
      std::snprintf(info, sizeof(info), "VAR %u/%u",
                    unsigned(sel.variant + 1), unsigned(descriptor.variantCount));
    gfx.setTextColor(palette.text);
    const int x = b.x + b.w - 4 - gfx.textWidth(info);
    gfx.drawText(x, b.y + 1, info);
  }
  // The state line keeps the colour of the last line drawn above.
  if (options.state) gfx.drawText(b.x + 3, b.y + kStateY, options.state);
  gfx.setTextColor(palette.muted);
  gfx.drawText(b.x + 3, b.y + kHintY, "UP/DN RHYTHM L/R VAR G/Alt+G GRP");
  drawMiniature(gfx, b, palette, mini);
  if (options.destination) {
    gfx.setTextColor(palette.text);
    gfx.drawText(b.x + 3, b.y + kOwnerY, options.destination);
  }
  if (options.action) {
    gfx.setTextColor(palette.title);
    gfx.drawText(b.x + 3, b.y + kOwnerY + 10, options.action);
  }
}

}  // namespace RhythmBrowserView

#endif  // GROOVEPUTER_UI_RHYTHM_BROWSER_VIEW_H
