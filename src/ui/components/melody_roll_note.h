#pragma once
#ifndef GROOVEPUTER_MELODY_ROLL_NOTE_H
#define GROOVEPUTER_MELODY_ROLL_NOTE_H

#include "../../../display.h"

// Shared low-level note body. Callers retain the source-specific details such
// as monophonic tails, slide marks, and the SEQTRAK transaction state.
namespace MelodyRollNote {
inline void drawBody(IGfx& gfx, int x, int y, int width, int height,
                     IGfxColor fill, bool attack, IGfxColor attackColor,
                     bool outline, IGfxColor outlineColor) {
  if (width <= 0 || height <= 0) return;
  gfx.fillRect(x, y, width, height, fill);
  if (attack) gfx.drawLine(x, y, x, y + height - 1, attackColor);
  if (outline) gfx.drawRect(x, y, width, height, outlineColor);
}
}

#endif  // GROOVEPUTER_MELODY_ROLL_NOTE_H
