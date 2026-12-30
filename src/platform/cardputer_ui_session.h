#pragma once

#include <cstdint>

#include "src/state/ui_session_state.h"

namespace GroovePuterPlatform {

enum class SeqtrakBootView : uint8_t { Off = 0, Hub = 1, Melody = 2, Drums = 3 };

bool loadCardputerUiSession(GroovePuterState::UiSessionState& state);
bool saveCardputerUiSession(const GroovePuterState::UiSessionState& state);
SeqtrakBootView loadCardputerSeqtrakBootView();
bool saveCardputerSeqtrakBootView(SeqtrakBootView view);

}  // namespace GroovePuterPlatform
