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

// Local roll only. The time axis uses the same high-resolution projection as
// note bodies. Out-of-view sides are open with chevrons, never false edges.
struct Region {
  int begin, end, low, high;
  bool dashed, allPitches;
};

inline void region(IGfx& gfx, const Frame& f, Region r) {
  using namespace MelodyRollGeometry;
  const auto& t = f.time;
  const auto& a = f.area;
  const int highest = f.map.pitch[0], lowest = f.map.pitch[a.rows - 1];
  if (r.end <= t.from || r.begin >= t.from + t.span || r.low > highest || r.high < lowest)
    return;
  const bool left = r.begin < t.from, right = r.end > t.from + t.span;
  const bool up = !r.allPitches && r.high > highest, down = !r.allPitches && r.low < lowest;
  const int x = t.x(r.begin, true), last = std::max(x, t.x(r.end, true) - 1);
  const int y = std::max(a.top, a.top + (highest - std::min(highest, r.high)) * a.height - 1);
  const int bottom = std::min(a.bottom() - 2,
      a.top + (highest - std::max(lowest, r.low) + 1) * a.height - 1);
  const auto color = f.focus;
  // Sparse stipple leaves the beat, semitone bands and tonic guide intact.
  for (int py = y + 2; py < bottom; py += 3)
    for (int px = x + 2 + (py & 1) * 2; px < last; px += 5)
      gfx.drawPixel(px, py, f.grid.border);
  const auto side = [&](int x0, int y0, int length, bool vertical) {
    for (int offset = 0; offset < length;) {
      const int n = r.dashed ? std::min(3, length - offset) : length;
      gfx.fillRect(x0 + (vertical ? 0 : offset), y0 + (vertical ? offset : 0),
                   vertical ? 1 : n, vertical ? n : 1, color);
      offset += n + 2;
    }
  };
  if (!left) side(x, y, bottom - y + 1, true);
  if (!right) side(last, y, bottom - y + 1, true);
  if (!up) side(x, y, last - x + 1, false);
  if (!down) side(x, bottom, last - x + 1, false);
  const int cx = (x + last) / 2, cy = (y + bottom) / 2;
  for (int i = 0; i < 3; ++i) {
    for (int sign : {-1, 1}) {
      if (left) gfx.drawPixel(x + i, cy + sign * i, color);
      if (right) gfx.drawPixel(last - i, cy + sign * i, color);
      if (up) gfx.drawPixel(std::clamp(cx + sign * i, kGridX, 239), y + i, color);
      if (down) gfx.drawPixel(std::clamp(cx + sign * i, kGridX, 239), bottom - i, color);
    }
  }
  const int w = std::min(4, last - x + 1);
  for (int sx : {-1, 1}) for (int sy : {-1, 1}) {
    if ((sx < 0 ? left : right) || (sy < 0 ? up : down)) continue;
    gfx.fillRect(sx < 0 ? x : last - w + 1, sy < 0 ? y : bottom - 1, w, 2, color);
    if (w >= 2) gfx.fillRect(sx < 0 ? x : last - 1, sy < 0 ? y : bottom - 3, 2, 4, color);
  }
}

// Dotted center lines and a small attack marker are drawn *before* the real
// events, so the visitor can see occupied targets through the preview.
inline void ghost(IGfx& gfx, const Frame& f, int begin, int length, int pitch) {
  const auto& t = f.time;
  const int row = f.map.rowFor(pitch);
  if (row < 0 || begin >= t.from + t.span || begin + length <= t.from) return;
  const int lo = t.x(begin, true), hi = t.x(begin + length, true);
  const int y = f.area.top + row * f.area.height + 2;
  if (begin >= t.from) gfx.fillRect(lo, y - 1, 1, 3, f.focus);
  for (int x = lo; x < hi; x += 2) gfx.drawPixel(x, y, f.focus);
}

// The moving corner has a square cursor. The independent transport is a
// triangle and a continuous line, even when it shares a block boundary.
inline void cornerCursor(IGfx& gfx, const Frame& f, int pitch) {
  const int row = f.map.rowFor(pitch);
  if (row < 0) return;
  const int x = std::clamp(f.time.x(f.time.cursor) - 2, MelodyRollGeometry::kGridX, 235);
  const int y = f.area.top + row * f.area.height;
  gfx.fillRect(x, y, 5, 5, f.focus);
  gfx.fillRect(x + 1, y + 1, 3, 3, f.attack);
  gfx.drawPixel(x + 2, y + 2, f.focus);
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
        // Hollow selected bodies remain distinct on monochrome CLEAN.
        if (f.local && m.group && width >= 4 && f.area.height >= 4)
          gfx.fillRect(x + 1, y + 1, width - 2, f.area.height - 3, f.attack);
        if (x + width < end) gfx.fillRect(x + width, y + 2, end - x - width, 1, fill);
        if (m.accent) gfx.fillRect(x, y, end - x, 1, f.accent);
        if (m.slide) gfx.fillRect(std::max(x, end - 3), y + f.area.height - 2, std::min(3, end - x), 1, f.accent);
        if (m.custom && width >= 4)
          gfx.fillRect(x + 1, y + 1, 2, std::min(2, f.area.height - 3),
                       m.group && f.local ? f.note : IGfxColor::Black());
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
  if (f.local) {
    for (int dy = 0; dy < 4; ++dy) {
      const int l = std::max(kGridX, playX - 3 + dy);
      const int r = std::min(239, playX + 3 - dy);
      gfx.fillRect(l, f.area.top + dy, r - l + 1, 1, f.live);
    }
  }
}
}  // namespace MelodyRollCanvas

#endif  // GROOVEPUTER_MELODY_ROLL_CANVAS_H
