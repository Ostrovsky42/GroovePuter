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

// What a colour means on the main pages. Pages name a role, never a hex value.
//   cursor  inverted block: the only bright white fill on a screen
//   live    what sounds now: playhead, PLAY, held keys, recording
//   voice*  who plays. CYBER uses hue; CLEAN relies on label and position
//   chip    active tab, bank or slot that does not own the keyboard
//   frame   the two lines that hold the page: under the header, over the footer
struct ArrangementStyle {
    IGfxColor background, text, secondary, rule, divider, cursor, ink, warning;
    IGfxColor voiceA, voiceB, drums, live, chip, chipText, frame;
    // Empty step, empty step on a beat, filled cell, tinted row.
    IGfxColor cellOff, cellBeat, cellFill, tint;
    // Small marks on top of a hit: accent and timing.
    IGfxColor mark;
    // Raised strip that holds the header and the footer.
    IGfxColor band;

    // Column order of SONG, MATERIAL and TAKE: synth A, synth B, then drums.
    IGfxColor track(int index) const {
        return index == 0 ? voiceA : index == 1 ? voiceB : drums;
    }
};

inline ArrangementStyle arrangementStyle() {
    const ThemePalette p = themePalette();
    if (currentStyle == VisualStyle::RETRO_CLASSIC) {
        return {p.background, p.text, p.secondary, IGfxColor(0x48647E),
                IGfxColor(0x6A88A4), p.text, p.accent, p.warning,
                p.voiceA, p.voiceB, p.warning, p.active, p.accent, p.background, p.danger,
                IGfxColor(0x202C40), IGfxColor(0x305478), IGfxColor(0x102A42), IGfxColor(0x20445C),
                p.danger, IGfxColor(0x142840)};
    }
    // Neutral warm greys on black; orange belongs to live state and warnings.
    return {p.background, p.text, p.secondary, IGfxColor(0x5A5751),
            p.grid, p.text, p.text, p.warning,
            p.voiceA, p.voiceB, p.text, p.active, IGfxColor(0x54514B), p.text, p.grid,
            IGfxColor(0x2A2824), IGfxColor(0x524F49), IGfxColor(0x24221F), IGfxColor(0x36332F),
            p.accent, IGfxColor(0x282622)};
}

}  // namespace UI
