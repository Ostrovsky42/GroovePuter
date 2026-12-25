#pragma once

#include "bank_selection_bar.h"
#include "pattern_selection_bar.h"
#include "../arrangement_style.h"
#include "relief.h"
#include "../ui_common.h"

namespace UI {

// The sounding bank/slot uses ink. A separate outline follows keyboard
// focus so browsing a different slot never implies that it is playing.
inline void drawTrackSelector(IGfx& gfx, BankSelectionBarComponent& banks,
                              PatternSelectionBarComponent& slots,
                              int bank, int slot, int bankCursor, int slotCursor,
                              bool songMode, int voice = 2) {
    constexpr int stride = 14;
    constexpr int top = 19;
    constexpr int size = 11;
    constexpr int bankX = 33, slotX = 67;
    static_assert(kBankCount == 2 && Bank<SynthPattern>::kPatterns == 8 &&
                  Bank<DrumPatternSet>::kPatterns == 8, "track selector geometry");
    publishPanel(Panel::Steps);
    const auto p = arrangementStyle();
    const IGfxColor chip = currentStyle == VisualStyle::RETRO_CLASSIC ? p.track(voice) : p.chip;
    gfx.setTextColor(p.secondary);
    gfx.drawText(4, top + 2, "BANK");
    gfx.drawLine(62, top, 62, top + size - 1, p.rule);
    gfx.drawLine(182, top, 182, top + size - 1, p.rule);

    auto drawRow = [&](int x, int count, char first, int active, int focus) {
        for (int i = 0; i < count; ++i, x += stride) {
            if (i == active) Relief::raised(gfx, x, top, size + 1, size, chip);
            else Relief::sunken(gfx, x, top, size + 1, size, p.cellOff);
            if (i == focus && !songMode)
                gfx.drawRect(x - 1, top - 1, size + 3, size + 2, p.cursor);
            const char label[] = {static_cast<char>(first + i), 0};
            gfx.setTextColor(i == active ? p.chipText : p.secondary);
            gfx.drawText(x + 3, top + 2, label);
        }
    };
    drawRow(bankX, kBankCount, 'A', bank, bankCursor);
    drawRow(slotX, Bank<SynthPattern>::kPatterns, '1', slot, slotCursor);

    // During SONG playback these fields report the arrangement. An
    // accidental click must not rewrite a song row or move the edit bank.
    if (songMode) {
        banks.setBoundaries({});
        slots.setBoundaries({});
        return;
    }
    // Keep the desktop hit areas on the same pitch as the painted cells.
    banks.setTrackCells({bankX, top, size + 1, size}, stride, kBankCount);
    slots.setTrackCells({slotX, top, size + 1, size}, stride, Bank<SynthPattern>::kPatterns);
}

}  // namespace UI
