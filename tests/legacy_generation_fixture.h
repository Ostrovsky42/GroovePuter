#pragma once

#if defined(ARDUINO) || defined(ESP_PLATFORM)
#error Legacy generation fixtures are host-only
#endif

// Opt in one legacy regression executable, including its separately compiled
// engine and UI objects. Never include this from a shared harness or SDL app.
#include "../src/state/generation_access.h"
namespace GroovePuterState::detail {
bool linkedLegacyGenerationFixture() { return true; }
}
