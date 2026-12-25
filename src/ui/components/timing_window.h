#ifndef GROOVEPUTER_UI_TIMING_WINDOW_H
#define GROOVEPUTER_UI_TIMING_WINDOW_H

#include <algorithm>

#include "../ui_core.h"

// Alt+E timing windows drawn over the grid: HIT TIMING (SEQTRAK drums), NOTE SETTINGS and
// NEW NOTE (SEQTRAK melody roll). The display has no alpha, so a window is a frame only
// and each text run sits on a small black chip: the grid shows between the chips and
// under the frame. place() puts the window on the far vertical edge of its area (away
// from the edited cell), then the near edge, then beside the cell; the local melody
// strip is not placed (it sits under the plane). No allocation, no state.
namespace TimingWindow {

constexpr int kGap = 2;

// Window sizes shared by the drawing code and the tests.
constexpr int kDrumW = 160, kDrumH = 33;
constexpr int kDeviceW = 144, kDeviceH = 51;

// Local melody strip under the plane: a title line, then kLocalRows rows of kLocalCols
// fields (VEL PROB SLIDE / CHANCE TIME LENGTH). Plane ends at y 83, the timeline strip
// at 84..85; the strip is 86..109.
constexpr int kLocalX = 2, kLocalW = 236;
constexpr int kLocalTitleY = 86, kLocalRowY0 = 93, kLocalRowH = 8;
constexpr int kLocalCols = 3, kLocalRows = 2, kLocalCellW = 78;

// y of a window of height h inside [top, bottom) that does not cover the row band
// [rowTop, rowBottom). The side away from the band's centre is tried first.
inline int clearOfRow(int top, int bottom, int h, int rowTop, int rowBottom) {
  const bool bandInUpperHalf = (rowTop + rowBottom) / 2 < (top + bottom) / 2;
  const int below = rowBottom + kGap;
  const int above = rowTop - kGap - h;
  const bool belowFits = below + h <= bottom;
  const bool aboveFits = above >= top;
  if (bandInUpperHalf) {
    if (belowFits) return below;
    if (aboveFits) return above;
  } else {
    if (aboveFits) return above;
    if (belowFits) return below;
  }
  return std::max(top, bottom - h);
}

// Frame only: the grid behind shows through the window.
inline void frame(IGfx& gfx, int x, int y, int w, int h, IGfxColor border) {
  gfx.drawRect(x, y, w, h, border);
}

// One text run on an opaque chip (black on the seqtrak roll; a panel colour where a
// window is opaque, e.g. the SEQTRAK List).
inline void chipText(IGfx& gfx, int x, int y, const char* text, IGfxColor color,
                     IGfxColor background = IGfxColor::Black()) {
  if (!text || !*text) return;
  gfx.fillRect(x - 1, y - 1, gfx.textWidth(text) + 2, gfx.fontHeight() + 1, background);
  gfx.setTextColor(color);
  gfx.drawText(x, y, text);
}

struct Rect {
  int x, y, w, h;
};

inline bool hits(const Rect& a, const Rect& b) {
  return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

inline bool inside(const Rect& area, const Rect& r) {
  return r.x >= area.x && r.y >= area.y && r.x + r.w <= area.x + area.w &&
         r.y + r.h <= area.y + area.h;
}

// Candidate windows for a w x h window in `area` around `cell`, in order: the far
// vertical edge (away from the cell's centre), the near vertical edge, then the side of
// the cell (the side away from its centre first). Returns the first candidate that is
// inside the area and misses the cell; if none is, the vertical slot clearOfRow() gives.
inline Rect place(const Rect& area, int w, int h, const Rect& cell) {
  const bool upper = cell.y + cell.h / 2 < area.y + area.h / 2;
  const bool leftSide = cell.x + cell.w / 2 < area.x + area.w / 2;
  const int xAway = leftSide ? std::max(area.x, area.x + area.w - w) : area.x;
  const int yTop = area.y;
  const int yBottom = area.y + area.h - h;
  const int yFar = upper ? yBottom : yTop;
  const int yNear = upper ? yTop : yBottom;
  const int yMid = std::clamp(cell.y + cell.h / 2 - h / 2, area.y, area.y + area.h - h);
  const int xRight = cell.x + cell.w + kGap;
  const int xLeft = cell.x - kGap - w;
  const int xFar = leftSide ? xRight : xLeft;
  const int xNear = leftSide ? xLeft : xRight;
  const Rect candidates[] = {
      {xAway, yFar, w, h},  {xAway, yNear, w, h},
      {xFar, yMid, w, h},   {xNear, yMid, w, h}};
  for (const Rect& c : candidates) {
    if (inside(area, c) && !hits(c, cell)) return c;
  }
  const int fallbackY = clearOfRow(area.y, area.y + area.h, h, cell.y, cell.y + cell.h);
  return {xAway, fallbackY, w, h};
}

}  // namespace TimingWindow

#endif  // GROOVEPUTER_UI_TIMING_WINDOW_H
