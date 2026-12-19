#pragma once
#ifndef GROOVEPUTER_MELODY_ROLL_CANVAS_H
#define GROOVEPUTER_MELODY_ROLL_CANVAS_H

#include "../../../display.h"
#include "melody_roll_geometry.h"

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

template <typename Pitch>
inline void drawGrid(IGfx& gfx, const Pitch* rowPitch, int firstStep,
                     int visibleSteps, int zoomBars, int tonic,
                     const Palette& palette) {
  using namespace MelodyRollGeometry;
  (void)firstStep; // step is relative to the already selected window.
  for (int row = 0; row < kRows; ++row) {
    const int pitch = rowPitch[row], rowY = kGridY + row * kRowHeight;
    const int pc = pitch % 12;
    if (pc == 0) {
      gfx.fillRect(kGridX, rowY, kGridWidth, kRowHeight, palette.root);
      tinyGlyph(gfx, 1, rowY, 0x7927, palette.white);
      const int octave = pitch / 12 - 1;
      if (octave >= 0 && octave <= 9)
        tinyGlyph(gfx, 5, rowY, digits[octave], palette.white);
    }
    const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
    gfx.fillRect(12, rowY, 4, 5, black ? palette.border : IGfxColor(0xb0b0b0));
  }
  for (int step = 0; step <= visibleSteps; ++step) {
    const int x = kGridX + step * kGridWidth / (kStepsPerBar * zoomBars);
    if (x < 240) gfx.drawLine(x, kGridY, x, 121,
                              step % 16 == 0 ? palette.barline : palette.beat);
  }
  for (int row = 0; row <= kRows; ++row) {
    const int y = kGridY + row * kRowHeight;
    if (y < 122) gfx.drawLine(kGridX, y, 239, y, palette.beat);
  }
  if (tonic >= 0) {
    for (int row = 0; row < kRows; ++row) {
      if (rowPitch[row] % 12 != tonic) continue;
      const int y = kGridY + row * kRowHeight + kRowHeight - 1;
      for (int x = kGridX; x < 240; x += 3) gfx.drawPixel(x, y, palette.barline);
    }
  }
}
}

#endif  // GROOVEPUTER_MELODY_ROLL_CANVAS_H
