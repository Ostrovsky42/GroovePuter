#pragma once

#include "ui_theme.h"
#include "ui_status_chrome.h"

namespace UI {

inline const char* arrangementTitle(UiStatusContext context) {
    if (currentStyle != VisualStyle::MINIMAL &&
        currentStyle != VisualStyle::RETRO_CLASSIC) return nullptr;
    switch (context) {
        case UiStatusContext::Song: return "SONG";
        case UiStatusContext::Phrase: return "MATERIAL";
        case UiStatusContext::PhraseCore: return "MATERIAL BANK";
        default: return nullptr;
    }
}

// SONG, MATERIAL and MATERIAL BANK share a cursor colour. Keep it distinct
// from the ink used for the running transport and the musical events.
struct ArrangementStyle {
    IGfxColor background, text, secondary, rule, divider, cursor, ink, warning;
};

inline ArrangementStyle arrangementStyle() {
    if (currentStyle == VisualStyle::RETRO_CLASSIC) {
        return {IGfxColor(0x020612), IGfxColor(0xEDF4FF), IGfxColor(0x94B1C9),
                IGfxColor(0x355D7C), IGfxColor(0x27BACD), IGfxColor(0xFF4894),
                IGfxColor(0x36DCE6), IGfxColor(0xFFD166)};
    }
    const ThemePalette p = themePalette();
    return {p.background, p.text, IGfxColor(0xABB5B8), IGfxColor(0x485358),
            IGfxColor(0x869598), p.accent, p.text, p.warning};
}

}  // namespace UI
