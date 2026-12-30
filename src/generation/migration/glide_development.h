#ifndef GROOVEPUTER_GENERATION_MIGRATION_GLIDE_DEVELOPMENT_H
#define GROOVEPUTER_GENERATION_MIGRATION_GLIDE_DEVELOPMENT_H

#include "../idiom/genre_idiom.h"

namespace GroovePuterRhythm::glide_development {

// A 303 slide belongs to its destination. Preserve the riff's pitches, gates,
// existing legato and all its rests, including single-step gaps.
inline bool apply(const GenreIdiom::Request& r, StepMask harmony, uint16_t blocked,
                  SynthPattern& bass) {
  if (r.generativeMode != 0 || r.hasKeptBass || r.barFunction == BarFunction::Break ||
      (r.realizationDepth != 1 && r.realizationDepth != 2) ||
      (r.recipe != 0 && r.recipe != 6 && r.recipe != 7 && r.recipe != 25))
    return false;

  const uint16_t attacks = GenreIdiom::genre_lab::cells::onsetMask(bass);
  if (!attacks || !(attacks & (attacks - 1))) return false;
  // Keep the first attack as the hook. Chicago Jack pushes into the beat,
  // Rolling Acid leans just after it. Original and Acid Club share that deck.
  const bool rolling = r.recipe == 7 || (r.recipe != 6 && (r.press & 1u));
  const uint16_t preferred = rolling ? 0x2222u : 0x8888u;
  uint16_t accents = 0, slides = 0;
  for (int i = __builtin_ctz(attacks) + 1; i < 16; ++i) {
    const auto bit = 1u << i;
    const auto& note = bass.steps[i];
    if (!(attacks & bit) || (blocked & bit) || note.slide || note.accent ||
        note.ghost || (i < 15 && bass.steps[i+1].slide)) continue;
    accents |= bit;
    const auto& from = bass.steps[i-1];
    if ((attacks & (bit >> 1)) && !from.slide && !from.ghost &&
        from.note != note.note && !(harmony & stepBit(i)))
      slides |= bit;
  }
  // P2 accents a single answer. P3 connects an adjacent pair when possible.
  // The third bar restores the first gesture; the second and fourth answer it.
  const bool glide = r.realizationDepth == 2 && slides;
  uint16_t choices = glide ? slides : accents;
  if (!choices) return false;
  if (choices & preferred) choices &= preferred;
  const unsigned role = r.barOrdinal == GenreIdiom::kNoBarOrdinal ? 0 : r.barOrdinal % 4;
  const unsigned answer = role == 1 ? 1 : role == 3 ? 2 : 0;
  const unsigned card = (r.recipe == 6 || r.recipe == 7) ? r.press : r.press / 2;
  unsigned skip = (card + answer + (r.realizationDepth == 2)) % __builtin_popcount(choices);
  while (skip--) choices &= choices - 1;
  auto& target = bass.steps[__builtin_ctz(choices)];
  target.accent = true;
  if (target.velocity < 106) target.velocity = 106;
  if (glide) target.slide = true;
  return true;
}

}  // namespace GroovePuterRhythm::glide_development
#endif  // GROOVEPUTER_GENERATION_MIGRATION_GLIDE_DEVELOPMENT_H
