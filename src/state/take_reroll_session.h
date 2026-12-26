#pragma once

#include <cstdint>
#include <type_traits>

#include "generated_phrase_recipe.h"

namespace GroovePuterMaterial {

struct TakeClipboard {
  bool armed = false;
  uint8_t source = 0;
  uint8_t row = 0; // 0 = header, 1..3 = DRUM/BASS/LEAD
  uint16_t maskAt(int bar) const {
    return (row ? 1u << (4 * (row - 1)) : 0x111u) << bar;
  }
};

// Zero inherits the common value. Recipes use id + 1 (BASE is id zero).
// An explicit AUTO rhythm has rhythmSet = 1 and rhythmId = 0.
struct TakeBarSettings {
  uint16_t rhythmId;
  uint8_t recipe;
  uint8_t level : 2;
  uint8_t lively : 2;
  uint8_t rhythmSet : 1;
  uint8_t leadVoicing : 3; // transient post-draw octave, never persisted
};
static_assert(sizeof(TakeBarSettings) == 4, "TAKE overrides must stay compact");

// UI-independent host/device session token for a four-bar TAKE.
// Clipboard coordinates refer only to this live TAKE.
struct TakeRerollSession {
  GeneratedPhraseRecipe recipe{};
  uint32_t sceneRevision = 0;
  uint32_t rerollOrdinal[12]{};
  TakeBarSettings bars[4]{};
  uint8_t onBars = 15;
  uint16_t enabledCells() const { return onBars * 0x111u; }
  bool draft = false;
  uint8_t sceneGeneration = 0;
  uint16_t priorMutes = 0;
  uint8_t priorRoot = 0, priorScale = 0;
  bool active = false;
  TakeClipboard clipboard{};
};

static_assert(std::is_trivially_copyable<TakeRerollSession>::value,
              "TAKE reroll session must be a fixed value");
static_assert(sizeof(TakeRerollSession) <= 128,
              "TAKE reroll session exceeded 128-byte budget");

}  // namespace GroovePuterMaterial
