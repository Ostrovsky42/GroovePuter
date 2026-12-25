#pragma once

#include <cstdio>

#include "../phrase_instrument_controls.h"
#include "src/state/generation_request_state.h"
#include "../../state/generation_shape_state.h"
#include "../../state/phrase_generation_request_state.h"

namespace GenreActionText {

// Mirror generateMelodyFor after its source switch, without loading a slot
// or materializing any steps. A saved, unloaded Melody has no local length.
template <class Engine>
inline unsigned melodyBars(const Engine& engine, int voice) {
  if (const auto* held = engine.retainedWorkingMelody(voice)) {
    const auto bars = PhraseInstrumentControls::lengthBars(held->lengthTicks);
    if (held->count || bars > 1) return bars;
  } else {
    if (engine.isMelodySlot(voice, engine.current303BankIndex(voice),
                            engine.display303LocalPatternIndex(voice))) return 0;
    if (engine.pairPlayActive(voice)) return 2;
    if (engine.activePatternRuntimeEvents(voice).count) return 1;
  }
  return GroovePuterState::requestedPhraseBars();
}

// Use zero for bpm unless APPLY includes tempo. Only STEPS follows that flag.
template <class Engine>
inline void formatAction(const Engine& engine, unsigned bpm, char* out, size_t size) {
  using namespace GroovePuterState;
  if (generationTarget() == GenerationTarget::Take) {
    std::snprintf(out, size, "TAKE 4B DRAFT%s", engine.isPlaying() ? " - STOP FIRST" : "");
  } else if (generationTarget() == GenerationTarget::Melody) {
    const int voice = melodyTargetVoice();
    const unsigned bars = melodyBars(engine, voice);
    if (bars) std::snprintf(out, size, "MELODY %c %uB KEEP DRUMS", 'A' + voice, bars);
    else std::snprintf(out, size, "MELODY %c SLOT KEEP DRUMS", 'A' + voice);
  } else {
    const char* parts = generationKeepsDrums() ? "KEEP DRUMS" : "DRUMS+A+B";
    if (bpm) std::snprintf(out, size, "STEPS 1B %s %uBPM", parts, bpm);
    else std::snprintf(out, size, "STEPS 1B %s", parts);
  }
}

inline const char* styleHint(GenerativeMode genre, GenreRecipeId recipe) {
  using namespace GroovePuterState;
  using GroovePuterRhythm::RealizationLevel;
  const auto level = currentGenerationLevel();
  if (level == RealizationLevel::P1Canonical) return "Original";
  if (level == RealizationLevel::P2Variation) return "Variation";
  if (generationTarget() != GenerationTarget::Melody &&
      generationLiveliness() != GenerationLiveliness::Calm) {
    if (genre == GenerativeMode::House &&
        (recipe == kBaseRecipeId || recipe == kHouseCorpusRecipeId)) return "Stab length";
    if (genre == GenerativeMode::Electro &&
        (recipe == kBaseRecipeId || recipe == kElectroCorpusRecipeId)) return "Bass timing";
  }
  return "Transform";
}

inline bool generatesDrums() {
  using namespace GroovePuterState;
  return generationTarget() == GenerationTarget::Take ||
         (generationTarget() == GenerationTarget::Steps && !generationKeepsDrums());
}

inline const char* autoRhythmHint(GenerativeMode genre, GenreRecipeId recipe) {
  if (!generatesDrums()) return "";
  if (genre == GenerativeMode::House &&
      (recipe == kBaseRecipeId || recipe == kHouseCorpusRecipeId)) return "4 ON FLOOR";
  if (genre == GenerativeMode::Electro &&
      (recipe == kBaseRecipeId || recipe == kElectroCorpusRecipeId)) return "BROKEN";
  return "";
}

}  // namespace GenreActionText
