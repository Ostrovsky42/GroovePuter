#pragma once
#ifndef GROOVEPUTER_STATE_GENERATION_ACCESS_H
#define GROOVEPUTER_STATE_GENERATION_ACCESS_H

namespace GroovePuterState {

// The retired generator is never an Atlas provider. Only a dedicated host
// regression binary may link the fixture in tests/legacy_generation_fixture.h.
// No setting, project, MIDI message or SDL command can opt in.
#if !defined(ARDUINO) && !defined(ESP_PLATFORM) && defined(__GNUC__)
namespace detail {
bool linkedLegacyGenerationFixture() __attribute__((weak));
}
#endif

inline bool legacyGenerationAllowed() {
#if !defined(ARDUINO) && !defined(ESP_PLATFORM) && defined(__GNUC__)
  if (detail::linkedLegacyGenerationFixture) return detail::linkedLegacyGenerationFixture();
#endif
  return false;
}

}  // namespace GroovePuterState

#endif  // GROOVEPUTER_STATE_GENERATION_ACCESS_H
