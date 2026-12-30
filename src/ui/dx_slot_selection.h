#pragma once

#include "src/dsp/miniacid_engine.h"

namespace GroovePuterUi {

// Called under the page's audio guard. The engine latches the requested
// slot at the next bar and only re-arms L for a valid pair of STEPS.
inline void selectDxSlot(MiniAcid& engine, int slot) {
    constexpr int dx = NUM_303_VOICES;
    const bool pairing = engine.pairPlayActive(dx);
    if (pairing) engine.cancelPairPlay(dx, "DX slot");
    engine.sceneManager().currentScene().dx.selected = static_cast<uint8_t>(slot);
    if (pairing) engine.togglePairPlay(dx);
}

}  // namespace GroovePuterUi
