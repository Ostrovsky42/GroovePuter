#pragma once

#include "../arrangement_style.h"
#include "../ui_common.h"
#include "fonts/Adafruit5x7.h"
#include <algorithm>
#include <cstring>

namespace UI {

// One frame of parameter data. The editor owns the focus and the units.
// -1 denotes a value the device has never sent or a non-numeric action.
struct SynthFocus {
    char title[32]{};
    char status[24]{};
    char labels[4][16]{};
    char values[4][24]{};
    int selected = 0;
    int level = -1;  // 0 .. 1000
    const char* help = nullptr;
    const char* hint = nullptr;
};

namespace SynthReadout {
inline void glyphs(IGfx& gfx, int x, int bottom, const char* s, int length,
                   int scale, IGfxColor ink) {
    for (int i = 0; i < length; ++i, x += 6 * scale) {
        const unsigned c = static_cast<unsigned char>(s[i]);
        const auto& glyph = adafruit_5x7::kFont5x7[(c >= 32 && c < 128 ? c : '?') - 32];
        for (int col = 0; col < 5; ++col) {
            // Coalesce vertical runs to keep the number of display operations bounded.
            for (int row = 0; row < 7;) {
                if (!(glyph[col] & (1 << row))) { ++row; continue; }
                const int first = row++;
                while (row < 7 && (glyph[col] & (1 << row))) ++row;
                gfx.fillRect(x + scale * col, bottom - scale * (7 - first),
                             scale, scale * (row - first), ink);
            }
        }
    }
}

inline void value(IGfx& gfx, const char* text, IGfxColor ink) {
    const int n = static_cast<int>(std::strlen(text));
    if (!n) return;
    // Units share the baseline, but leave the digits in the foreground.
    int main = static_cast<int>(std::strspn(text, "-+.0123456789"));
    if (!main || n - main > 4) main = n;
    const int scale = std::min(4, (Layout::SCREEN_W - 8) / (6 * n));
    const int unit = std::min(scale, 2);
    const int width = 6 * (main * scale + (n - main) * unit);
    const int x = (Layout::SCREEN_W - width + (main < n ? unit : scale)) / 2;
    const int bottom = 73 + 7 * scale / 2;
    glyphs(gfx, x, bottom, text, main, scale, ink);
    glyphs(gfx, x + main * 6 * scale, bottom, text + main, n - main, unit, ink);
}
}  // namespace SynthReadout

inline void drawSynthFocus(IGfx& gfx, int voice, const SynthFocus& view) {
    constexpr int left = 8, right = Layout::SCREEN_W - 1 - left;
    constexpr int rail = 100;
    static_assert(rail + 6 < Layout::PERFORMANCE_HUD.y, "Keep the ruler above the HUD");
    publishPanel(Panel::Knobs);
    const auto p = arrangementStyle();
    const auto accent = currentStyle == VisualStyle::RETRO_CLASSIC ? p.synth(voice) : p.cursor;
    const int selected = std::clamp(view.selected, 0, 3);
    gfx.setFont(GfxFont::kFont5x7);
    const int statusX = Layout::SCREEN_W - 5 - gfx.textWidth(view.status);
    gfx.setTextColor(p.text);
    Widgets::drawClippedText(gfx, 5, 20, statusX - 10, view.title);
    gfx.drawText(statusX, 20, view.status);
    for (int i = 0; i < 4; ++i) {
        if (!*view.labels[i]) continue;
        const int cx = 30 + 60 * i;
        auto caption = [&](const char* s, int y, bool hot) {
            char shortText[10]{};
            if (std::strlen(s) > 9) {
                std::memcpy(shortText, s, 8);
                shortText[8] = '.';
                s = shortText;
            }
            const int w = gfx.textWidth(s);
            if (hot) gfx.fillRect(cx - 28, y - 2, 56, 11, accent);
            gfx.setTextColor(hot ? p.background : p.text);
            gfx.drawText(cx - w / 2, y, s);
        };
        caption(view.labels[i], 34, i == selected);
        caption(view.values[i], 46, false);
    }
    SynthReadout::value(gfx, view.values[selected], p.text);
    // The rail is neutral for unknown MIDI state. Zero is a real leftmost marker.
    gfx.drawLine(left, rail, right, rail, p.rule);
    for (int i = 0; i <= 24; ++i) {
        const int x = left + (i * (right - left) + 12) / 24;
        const int h = i % 6 == 0 ? 7 : 5;
        gfx.drawLine(x, rail - h, x, rail - 1, i % 6 == 0 ? p.text : p.secondary);
    }
    if (view.level >= 0) {
        const int x = left + ((right - left) * std::min(1000, view.level) + 500) / 1000;
        gfx.fillRect(left, rail, x - left + 1, 2, accent);
        gfx.fillRect(x - 1, rail - 7, 3, 12, p.text);
    }
    if (view.help) publishShellInfo(view.help, view.hint);
    else publishParameterHelp(view.hint ? view.hint : "CTRL FINE");
}

}  // namespace UI
