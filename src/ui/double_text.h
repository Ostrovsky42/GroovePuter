#pragma once

#include "display.h"
#include "fonts/Adafruit5x7.h"

namespace UI {
// A 12 × 14 readout using the same bitmap as the 6 × 8 instrument font.
inline void drawDoubleText(IGfx& gfx, int x, int y, const char* text, IGfxColor color) {
    for (; *text; ++text, x += 12) {
        const unsigned char c = static_cast<unsigned char>(*text);
        if (c < 32 || c > 127) continue;
        const auto& glyph = adafruit_5x7::kFont5x7[c - 32];
        for (int col = 0; col < 5; ++col) {
            for (int row = 0; row < 7; ++row) {
                if (glyph[col] & (1u << row))
                    gfx.fillRect(x + col * 2, y + row * 2, 2, 2, color);
            }
        }
    }
}
}  // namespace UI
