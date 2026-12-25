#pragma once
#include "../arrangement_style.h"

// Depth for a 1.14" panel. One bright line on top and one dark line below read
// as a raised key at arm's length; hairline outlines and faint tints do not.
namespace Relief {

inline IGfxColor mix(IGfxColor a, IGfxColor b, unsigned percent) {
    const uint32_t x = a.color24(), y = b.color24();
    const auto channel = [&](int shift) {
        return ((x >> shift & 255u) * (100 - percent) + (y >> shift & 255u) * percent) / 100;
    };
    return IGfxColor(channel(16) << 16 | channel(8) << 8 | channel(0));
}
inline IGfxColor light(IGfxColor c, unsigned percent = 45) { return mix(c, IGfxColor(0xFFFFFF), percent); }
inline IGfxColor shade(IGfxColor c, unsigned percent = 50) { return mix(c, IGfxColor(0x000000), percent); }

// Raised: a key, a tab, a sounding step.
inline void raised(IGfx& gfx, int x, int y, int w, int h, IGfxColor face) {
    gfx.fillRect(x, y, w, h, face);
    gfx.fillRect(x, y, w, 1, light(face));
    gfx.fillRect(x, y + h - 1, w, 1, shade(face));
}
// Sunken: an empty step or an idle slot.
inline void sunken(IGfx& gfx, int x, int y, int w, int h, IGfxColor face) {
    gfx.fillRect(x, y, w, h, face);
    gfx.fillRect(x, y, w, 1, shade(face, 65));
}
// A filled step: the voice colour as a lit top edge over a darker body.
inline void pad(IGfx& gfx, int x, int y, int w, int h, IGfxColor voice, unsigned body = 34) {
    const IGfxColor face = mix(IGfxColor(0x000000), voice, body);
    gfx.fillRect(x, y, w, h, face);
    gfx.fillRect(x, y, w, 2, voice);
    gfx.fillRect(x, y + h - 1, w, 1, shade(face));
}

// The row that owns the keyboard, across the page. The value keeps the white cursor.
inline void row(IGfx& gfx, int x, int y, int w, int h, const UI::ArrangementStyle& p) {
    gfx.fillRect(x, y, w, h, p.cellFill);
    gfx.fillRect(x, y, 2, h, p.ink);
}
// A groove with a fill from `zero` to `at` and a handle. y is the centre line.
inline void slider(IGfx& gfx, int x, int y, int w, int zero, int at, bool focused,
                   const UI::ArrangementStyle& p) {
    sunken(gfx, x, y - 1, w, 3, p.cellBeat);
    const int from = zero < at ? zero : at, to = zero < at ? at : zero;
    // CLEAN has one white, and it marks the focus: an idle fill there is grey.
    const bool white = p.ink.color24() == p.cursor.color24();
    if (to > from) gfx.fillRect(from, y - 1, to - from, 3, white && !focused ? p.secondary : p.ink);
    raised(gfx, at - 1, y - 3, 4, 7, focused ? p.cursor : p.secondary);
}
// Solid knob, lit from above.
inline void cap(IGfx& gfx, int cx, int cy, int r, bool focused, const UI::ArrangementStyle& p) {
    gfx.fillCircle(cx, cy + 1, r, shade(p.cellOff, 60));
    gfx.fillCircle(cx, cy, r, p.cellBeat);
    gfx.fillCircle(cx, cy + 1, r - 1, focused ? p.tint : p.cellOff);
}

}  // namespace Relief
