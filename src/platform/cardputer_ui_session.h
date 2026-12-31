#pragma once

#include <cstdint>

#include "src/state/ui_session_state.h"

namespace GroovePuterPlatform {

// A device preference is never read from the project or a song. Keep it
// outside the GPS1 session record so old pages, volume and theme still load.
enum class GenerationMode : uint8_t { Off = 0, Atlas4 = 4 };
constexpr bool atlas4Available() {
    // No verified provider is linked in this candidate.
    return false;
}
constexpr GenerationMode resolveGeneration(uint8_t requested, bool verified) {
    return verified && requested == static_cast<uint8_t>(GenerationMode::Atlas4)
        ? GenerationMode::Atlas4 : GenerationMode::Off;
}
GenerationMode generationMode();
void loadDeviceGeneration();
bool saveDeviceGeneration(GenerationMode mode);

enum class SeqtrakBootView : uint8_t { Off = 0, Hub = 1, Melody = 2, Drums = 3 };

bool loadCardputerUiSession(GroovePuterState::UiSessionState& state);
bool saveCardputerUiSession(const GroovePuterState::UiSessionState& state);
SeqtrakBootView loadCardputerSeqtrakBootView();
bool saveCardputerSeqtrakBootView(SeqtrakBootView view);

}  // namespace GroovePuterPlatform
