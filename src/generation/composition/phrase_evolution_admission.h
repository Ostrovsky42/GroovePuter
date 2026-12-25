#ifndef GROOVEPUTER_GENERATION_COMPOSITION_PHRASE_EVOLUTION_ADMISSION_H
#define GROOVEPUTER_GENERATION_COMPOSITION_PHRASE_EVOLUTION_ADMISSION_H

#include <cstdint>

#include "../../../scenes.h"
#include "../../dsp/genre_manager.h"
#include "../rhythm/reference_phrase_vocabulary.h"

namespace GroovePuterRhythm {

// Phrase evolution is admitted per archetype AND per scenario. An archetype can be shared by
// several genre routes, so listing it in the catalog whitelist is not enough to decide where
// bar functions may act. The generic overlay remains closed to Acid and House.
// House GROW has its own one-bar contract below. Product and M0 both call this one
// function, so a measurement can never admit something production would refuse.
inline bool phraseEvolutionAdmitted(const GenreSettings& settings,
                                    ReferenceVocabulary::Archetype key) {
  if (settings.generativeMode == static_cast<uint8_t>(GenerativeMode::Acid) ||
      settings.generativeMode == static_cast<uint8_t>(GenerativeMode::House)) {
    return false;
  }
  return ReferenceVocabulary::phraseEvolutionEnabled(key);
}

// Explicit GROW only. The generic multi-bar catalog cannot validate the hard
// lane relationships of 401, 402 and 419 across all bars. Do not relax them
// or grant this path to other genres sharing these rhythms.
inline bool anchoredCycleAdmitted(const GenreSettings& settings,
                              ReferenceVocabulary::Archetype key) {
  using A = ReferenceVocabulary::Archetype;
  return settings.generativeMode == static_cast<uint8_t>(GenerativeMode::House) &&
      (settings.recipe == 0 || settings.recipe == kHouseCorpusRecipeId) &&
      (key == A::StraightDrive || key == A::OffbeatOpenHat ||
       key == A::StackedQuarters || key == A::ShuffledFourFour);
}

}  // namespace GroovePuterRhythm

#endif  // GROOVEPUTER_GENERATION_COMPOSITION_PHRASE_EVOLUTION_ADMISSION_H
