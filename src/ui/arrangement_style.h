#pragma once

#include "ui_theme.h"
#include "project_mute_keys.h"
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
    IGfxColor voiceA, voiceB, drums, live, chip, chipText, cellOff, cellBeat;

    IGfxColor track(int i) const {
        if (i == GroovePuterUi::kDxMuteTrack && currentStyle == VisualStyle::RETRO_CLASSIC)
            return IGfxColor(RetroTheme::DX_PURPLE);
        return i == 0 ? voiceA : i == 1 ? voiceB : drums;
    }

    // The synth editor numbers DX as voice 2. Mixer track 2 is the kick.
    IGfxColor synth(int voice) const {
        return track(voice == 2 ? GroovePuterUi::kDxMuteTrack : voice);
    }
};

inline ArrangementStyle arrangementStyle(VisualStyle style = currentStyle) {
    const ThemePalette p = themePalette(style);
    if (style == VisualStyle::RETRO_CLASSIC) {
        return {p.background, p.text, p.secondary, IGfxColor(RetroTheme::GRID_BRIGHT),
                p.noteAccent, p.text, p.accent, p.warning,
                p.voiceA, p.voiceB, p.warning, p.active, p.accent, p.background,
                IGfxColor(0x16232F), IGfxColor(0x22323F)};
    }
    if (style == VisualStyle::MINIMAL) {
        return {p.background, p.text, p.secondary, p.gridDim, p.grid, p.focus, p.text,
                p.warning, p.voiceA, p.voiceB, p.text, p.active, p.gridDim, p.text,
                p.selectBg, IGfxColor(0x2A2825)};
    }
    return {p.background, p.text, IGfxColor(0xABB5B8), IGfxColor(0x485358),
            IGfxColor(0x869598), p.accent, p.text, p.warning,
            p.voiceA, p.voiceB, p.warning, p.active, p.accent, p.invert, p.inset, p.grid};
}

struct MelodyRollStyle {
    IGfxColor white, black, background, lit, whiteRow, step, beat;
};

inline MelodyRollStyle melodyRollStyle(int voice) {
    if (currentStyle == VisualStyle::RETRO_CLASSIC) {
        const auto skin = arrangementStyle();
        return {skin.secondary, IGfxColor(0x0D151E), skin.background, skin.synth(voice),
                IGfxColor(0x1C2B39), IGfxColor(0x31475C), IGfxColor(0x4A6580)};
    }
    const auto skin = arrangementStyle(VisualStyle::MINIMAL);
    return {skin.secondary, skin.background, skin.background, skin.text,
            skin.cellBeat, IGfxColor(0x4A4843), skin.divider};
}

}  // namespace UI
