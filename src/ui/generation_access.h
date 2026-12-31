#pragma once

#include "../state/generation_access.h"
#include "ui_common.h"

namespace UI {
inline constexpr char kGenerationOffMessage[] = "GENERATION OFF - NO ATLAS 4";

// Call only after the page has identified a material generation command.
// An unavailable command still owns the event, before any audio or UI edits.
inline bool rejectLegacyGeneration() {
  if (GroovePuterState::legacyGenerationAllowed()) return false;
  showToast(kGenerationOffMessage, 1500);
  return true;
}
}  // namespace UI
