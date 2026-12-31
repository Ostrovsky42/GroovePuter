#pragma once
#ifndef GROOVEPUTER_MELODY_ROLL_CANVAS_H
#define GROOVEPUTER_MELODY_ROLL_CANVAS_H

#include <cstdio>
#include "../../../display.h"
#include "../arrangement_style.h"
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

inline bool blackKey(int pc) {
  return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

inline void drawKeys(IGfx& gfx, const uint8_t* pitch, GridArea area,
                     const UI::MelodyRollStyle& style, int litPitch) {
  constexpr int whiteWidth = 15, blackWidth = 8;
  const int h = area.height, mid = (h - 1) / 2;
  gfx.fillRect(0, area.top, 16, area.rows * h, style.background);
  gfx.fillRect(0, area.top, whiteWidth, area.rows * h - 1, style.white);
  // Extend a lit white key under both neighbours before painting the black keys.
  for (int row = 0; row < area.rows; ++row) {
    if (pitch[row] != litPitch || blackKey(litPitch % 12)) continue;
    const int y = area.top + row * h;
    const bool above = row > 0 && blackKey(pitch[row - 1] % 12);
    const bool below = row + 1 < area.rows && blackKey(pitch[row + 1] % 12);
    const int top = above ? y - h + mid + 1 : y;
    const int bottom = below ? y + h + mid : y + h - 1;
    gfx.fillRect(0, top, 16, bottom - top, style.lit);
  }
  for (int row = 0; row < area.rows; ++row) {
    const int y = area.top + row * h, pc = pitch[row] % 12;
    if (blackKey(pc)) {
      gfx.fillRect(9, y + mid, whiteWidth - 9, 1, style.background);
      gfx.fillRect(blackWidth, y, 1, h - 1, style.background);
      gfx.fillRect(0, y, blackWidth, h - 1, pitch[row] == litPitch ? style.lit : style.black);
    } else if (pc == 0 || pc == 5) {
      gfx.fillRect(0, y + h - 1, whiteWidth, 1, style.background);
      if (pc != 0 || h < 5) continue;
      tinyGlyph(gfx, 7, y, 0x7927, style.background);
      const int octave = pitch[row] / 12 - 1;
      if (octave >= 0 && octave <= 9)
        tinyGlyph(gfx, 11, y, digits[octave], style.background);
    }
  }
}

inline void drawGrid(IGfx& gfx, const uint8_t* rowPitch, int zoomBars, int tonic,
                     const Palette& palette, GridArea area,
                     const UI::MelodyRollStyle* local, int litPitch) {
  using namespace MelodyRollGeometry;
  const int visibleSteps = kStepsPerBar * zoomBars;
  if (local) drawKeys(gfx, rowPitch, area, *local, litPitch);
  for (int row = 0; row < area.rows; ++row) {
    const int pitch = rowPitch[row], rowY = area.top + row * area.height;
    const int pc = pitch % 12;
    if (local) {
      gfx.fillRect(kGridX, rowY, kGridWidth, area.height,
                   blackKey(pc) ? local->background : local->whiteRow);
      continue;
    }
    if (pc == 0) {
      gfx.fillRect(kGridX, rowY, kGridWidth, area.height, palette.root);
      tinyGlyph(gfx, 1, rowY, 0x7927, palette.white);
      const int octave = pitch / 12 - 1;
      if (octave >= 0 && octave <= 9)
        tinyGlyph(gfx, 5, rowY, digits[octave], palette.white);
    }
    gfx.fillRect(12, rowY, 4, area.height - 1, blackKey(pc) ? palette.border : IGfxColor(0xb0b0b0));
  }
  for (int step = 0; step <= visibleSteps; ++step) {
    if (local && zoomBars == 4 && step % 4 != 0) continue;
    const int x = kGridX + step * kGridWidth / visibleSteps;
    IGfxColor line = palette.beat;
    if (step % kStepsPerBar == 0) line = palette.barline;
    else if (local) line = step % 4 == 0 ? local->beat : local->step;
    if (x < 240) gfx.drawLine(x, area.top, x, area.bottom() - 1, line);
  }
  for (int row = 0; row < area.rows; ++row) {
    const int pc = rowPitch[row] % 12;
    if (local && pc != 11 && pc != 4) continue;
    const int y = area.top + row * area.height;
    gfx.drawLine(kGridX, y, 239, y, palette.beat);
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
  IGfxColor live;
  const UI::MelodyRollStyle* local = nullptr;
  int litPitch = -1;
};

struct Marks {
  int32_t audible;
  bool accent{}, slide{}, custom{}, group{};
};

struct Overflow { int above{}, below{}; };

inline void grid(IGfx& gfx, const Frame& f) {
  using namespace MelodyRollGeometry;
  const int bars = f.time.span / kBarUnits;
  drawGrid(gfx, f.map.pitch, bars, f.tonic, f.grid, f.area, f.local, f.litPitch);
  // Keep the last 1/32 cell visible even at four-bar zoom.
  const int track = f.area.bottom() - f.area.top - 2;
  const int range = std::max(1, f.map.total - f.area.rows);
  const int thumb = std::max(8, f.area.rows * track / std::max(f.area.rows, f.map.total));
  const int y = f.area.top + std::clamp(range - f.map.first, 0, range) * (track - thumb) / range;
  gfx.fillRect(238, f.area.top, 2, track, f.grid.border);
  gfx.fillRect(238, y, 2, thumb, f.note);
  const int x = f.time.x(f.time.cursor);
  if (x >= kGridX && x < kScreenWidth)
    gfx.drawLine(x, f.area.top, x, f.area.bottom() - 1, f.focus);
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
        const auto fill = sounding ? f.live : selected ? f.focus : f.note;
        MelodyRollNote::drawBody(gfx, x, y, width, f.area.height - 1,
            fill, begin >= t.from, f.attack,
            selected || m.group, sounding ? f.live : f.focus);
        if (x + width < end) gfx.fillRect(x + width, y + 2, end - x - width, 1, fill);
        if (m.accent) gfx.fillRect(x, y, end - x, 1, f.accent);
        if (m.slide) gfx.fillRect(std::max(x, end - 3), y + f.area.height - 2, std::min(3, end - x), 1, f.accent);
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
  if (end > start) gfx.fillRect(start, f.area.bottom() - 1, end - start, 2, f.accent);
  if (t.playhead < 0) return;
  gfx.fillRect(std::min(238, overview(t.playhead)), f.area.bottom() - 2, 2, 3, f.live);
  if (t.playhead < t.from || t.playhead >= t.from + t.span) return;
  const int playX = std::clamp(t.x(t.playhead), kGridX, 239);
  for (int dy = 0; dy < 4 && f.area.top == kGridY; ++dy) {
    const int half = (3 - dy) * 2 / 3;
    for (int dx = -half; dx <= half; ++dx)
      if (playX + dx >= kGridX && playX + dx < 240)
        gfx.drawPixel(playX + dx, 16 + dy, f.live);
  }
  gfx.drawLine(playX, f.area.top, playX, f.area.bottom() - 2, f.live);
}
}  // namespace MelodyRollCanvas

#endif  // GROOVEPUTER_MELODY_ROLL_CANVAS_H
