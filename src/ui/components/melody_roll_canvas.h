#pragma once
#ifndef GROOVEPUTER_MELODY_ROLL_CANVAS_H
#define GROOVEPUTER_MELODY_ROLL_CANVAS_H

#include "../arrangement_style.h"
#include <cstdio>
#include "../../../display.h"
#include "melody_roll_geometry.h"
#include "melody_roll_note.h"

// Rendering only: the local phrase and the external instrument own their
// own event data, cursor state, and write/undo semantics.
namespace MelodyRollCanvas {
struct Palette {
  IGfxColor white, border, beat, barline, root;
};

constexpr uint16_t digits[] = {
  0x7b6f, 0x2492, 0x73e7, 0x73cf, 0x5bc9,
  0x79cf, 0x79ef, 0x7249, 0x7bef, 0x7bcf
};

inline void tinyGlyph(IGfx& gfx, int x, int y, uint16_t bits, IGfxColor color) {
  for (int py = 0; py < 5; ++py)
    for (int px = 0; px < 3; ++px)
      if (bits & (1u << (14 - py * 3 - px))) gfx.drawPixel(x + px, y + py, color);
}

// A linked SEQTRAK editor owns the whole screen. Local Synth editors
// keep the transport, the numbered mutes and the shortcut footer visible.
struct GridArea {
  int top = MelodyRollGeometry::kGridY;
  int rows = MelodyRollGeometry::kRows;
  int height = MelodyRollGeometry::kRowHeight;
  constexpr int bottom() const { return top + rows * height; }
};

template <typename Pitch>
inline void drawGrid(IGfx& gfx, const Pitch* rowPitch, int firstStep,
                     int visibleSteps, int zoomBars, int tonic,
                     const Palette& palette, GridArea area = {}) {
  using namespace MelodyRollGeometry;
  (void)firstStep; // step is relative to the already selected window.
  for (int row = 0; row < area.rows; ++row) {
    const int pitch = rowPitch[row], rowY = area.top + row * area.height;
    const int pc = pitch % 12;
    if (pc == 0) {
      gfx.fillRect(kGridX, rowY, kGridWidth, area.height, palette.root);
      tinyGlyph(gfx, 1, rowY, 0x7927, palette.white);
      const int octave = pitch / 12 - 1;
      if (octave >= 0 && octave <= 9)
        tinyGlyph(gfx, 5, rowY, digits[octave], palette.white);
    }
    const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
    gfx.fillRect(12, rowY, 4, area.height - 1, black ? palette.border : palette.barline);
  }
  for (int step = 0; step <= visibleSteps; ++step) {
    const int x = kGridX + step * kGridWidth / (kStepsPerBar * zoomBars);
    if (x < 240) gfx.drawLine(x, area.top, x, area.bottom() - 1,
                              step % 16 == 0 ? palette.barline : palette.beat);
  }
  for (int row = 0; row <= area.rows; ++row) {
    const int y = area.top + row * area.height;
    if (y < area.bottom()) gfx.drawLine(kGridX, y, 239, y, palette.beat);
  }
  if (tonic >= 0) {
    for (int row = 0; row < area.rows; ++row) {
      if (rowPitch[row] % 12 != tonic) continue;
      const int y = area.top + row * area.height + area.height - 1;
      for (int x = kGridX; x < 240; x += 3) gfx.drawPixel(x, y, palette.barline);
    }
  }
}

struct Frame {
  MelodyRollGeometry::Window time;
  const MelodyRollGeometry::PitchMap& map;
  int selected, tonic;
  Palette grid;
  IGfxColor note, attack, focus, accent;
  GridArea area{};
};

struct Marks {
  int32_t audible;
  bool accent{}, slide{}, custom{}, group{};
};

struct Overflow { int above{}, below{}; };

inline void grid(IGfx& gfx, const Frame& f) {
  using namespace MelodyRollGeometry;
  const int bars = f.time.span / kBarUnits;
  drawGrid(gfx, f.map.pitch, f.time.from / kTickUnitsPerStep,
           kStepsPerBar * bars, bars, f.tonic, f.grid, f.area);
  // Keep the last 1/32 cell visible even at four-bar zoom.
  const int track = f.area.bottom() - f.area.top - 2;
  const int range = std::max(1, f.map.total - f.area.rows);
  const int thumb = std::max(8, f.area.rows * track / std::max(f.area.rows, f.map.total));
  const int y = f.area.top + std::clamp(range - f.map.first, 0, range) * (track - thumb) / range;
  gfx.fillRect(238, f.area.top, 2, track, f.grid.border);
  gfx.fillRect(238, y, 2, thumb, f.note);
  const int x = f.time.x(f.time.cursor);
  if (x >= kGridX && x < kScreenWidth)
    gfx.drawLine(x, f.area.top, x, f.area.bottom() - 1, f.grid.barline);
}

// The edited note is drawn last. Clip to the visible window and the actual
// loop, including pickups and the part of a held note after wrap-around.
template<class NoteAt, class MarksAt>
inline Overflow draw(IGfx& gfx, const Frame& f, int count, NoteAt noteAt, MarksAt marksAt) {
  using namespace MelodyRollGeometry;
  const auto& t = f.time;
  Overflow more{};
  if (t.cycle <= 0 || t.span <= 0) return more;
  for (int pass = 0; pass < 2; ++pass) {
    for (int i = 0; i < count; ++i) {
      const bool selected = i == f.selected;
      if (int(selected) != pass) continue;
      const auto n = noteAt(i);
      const int row = f.map.rowFor(n.pitch);
      const int y = f.area.top + row * f.area.height;
      for (int offset : {0, int(t.cycle), -int(t.cycle)}) {
        const int begin = n.start + offset;
        const int lo = std::max(begin, int(t.from));
        const int hi = std::min({begin + int(n.length), int(t.cycle), int(t.from + t.span)});
        if (hi <= lo) continue;
        if (row < 0) {
          if (n.pitch > f.map.pitch[0]) ++more.above;
          else ++more.below;
          break;
        }
        const Marks m = marksAt(i, n);
        const int audible = std::min(hi, begin + int(m.audible));
        const bool sounding = t.playhead >= lo && t.playhead < audible;
        const int x = t.x(lo), end = std::max(x + 1, t.x(hi));
        const int width = audible <= lo ? 0 : std::max(1, t.x(audible) - x);
        const auto fill = sounding ? UI::arrangementStyle().live : selected ? f.focus : m.accent ? f.accent : f.note;
        MelodyRollNote::drawBody(gfx, x, y, width, f.area.height - 1,
            fill, begin >= t.from, f.attack,
            selected || m.group, sounding ? f.accent : f.grid.white);
        if (x + width < end) gfx.fillRect(x + width, y + 2, end - x - width, 1, fill);
        if (m.accent && selected) gfx.fillRect(x, y, end - x, 1, f.accent);
        if (m.slide) gfx.fillRect(std::max(x, end - 3), y + f.area.height - 2, std::min(3, end - x), 1, f.grid.white);
        if (m.custom && width >= 4) gfx.fillRect(x + 1, y + 1, 2, 2, IGfxColor::Black());
      }
    }
  }
  return more;
}

template<class NoteAt>
inline Overflow draw(IGfx& gfx, const Frame& f, int count, NoteAt noteAt) {
  return draw(gfx, f, count, noteAt, [](int, const auto& n) { return Marks{n.length}; });
}

inline void indicators(IGfx& gfx, const Frame& f, Overflow more) {
  using namespace MelodyRollGeometry;
  char label[12];
  gfx.setTextColor(f.note);
  if (more.above) {
    std::snprintf(label, sizeof(label), "^%d", more.above);
    gfx.drawText(235 - gfx.textWidth(label), f.area.top + 1, label);
  }
  if (more.below) {
    std::snprintf(label, sizeof(label), "v%d", more.below);
    gfx.drawText(235 - gfx.textWidth(label), f.area.bottom() - 9, label);
  }
  const auto& t = f.time;
  if (t.cycle <= 0) return;
  const auto overview = [&](int pos) {
    return project(pos, 0, t.cycle, kGridX, kGridWidth, true);
  };
  const int start = overview(t.from);
  const int end = std::min(kScreenWidth, std::max(start + 4, overview(t.from + t.span)));
  gfx.fillRect(kGridX, f.area.bottom() - 1, kGridWidth, 2, f.grid.border);
  if (end > start) gfx.fillRect(start, f.area.bottom() - 1, end - start, 2, f.grid.barline);
  if (t.playhead < 0) return;
  gfx.fillRect(std::min(238, overview(t.playhead)), f.area.bottom() - 2, 2, 3, UI::arrangementStyle().live);
  if (t.playhead < t.from || t.playhead >= t.from + t.span) return;
  const int playX = std::clamp(t.x(t.playhead), kGridX, 239);
  for (int dy = 0; dy < 4 && f.area.top == kGridY; ++dy) {
    const int half = (3 - dy) * 2 / 3;
    for (int dx = -half; dx <= half; ++dx)
      if (playX + dx >= kGridX && playX + dx < 240)
        gfx.drawPixel(playX + dx, 14 + dy, UI::arrangementStyle().live);
  }
  gfx.drawLine(playX, f.area.top, playX, f.area.bottom() - 2, UI::arrangementStyle().live);
}
}  // namespace MelodyRollCanvas

#endif  // GROOVEPUTER_MELODY_ROLL_CANVAS_H
