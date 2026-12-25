#ifndef GROOVEPUTER_GENERATION_MIGRATION_BROKEN_BEAT_DEVELOPMENT_H
#define GROOVEPUTER_GENERATION_MIGRATION_BROKEN_BEAT_DEVELOPMENT_H

#include "../idiom/genre_idiom.h"

namespace GroovePuterRhythm {
namespace broken_beat_development {

// Keep the hook and the break's backbeat. A short gate answers the kick at
// P2. P3 delays one unaccented attack into the gap before the next kick.
inline bool apply(const GenreIdiom::Request& r, StepMask harmony,
                  uint16_t blocked, SynthPattern& bass) {
  if (r.generativeMode != 7 || r.hasKeptBass || !r.liveliness ||
      (r.realizationDepth != 1 && r.realizationDepth != 2) ||
      r.barFunction == BarFunction::Break) return false;
  uint16_t pocket;
  switch (r.recipe) {
    case 0: case 32: pocket = 0x8888; break; // Original and Broken Beat
    case 1: case 8: pocket = 0x4444; break;  // open eighths
    case 2: pocket = 0x2888; break;          // short lead-in to the snare
    case 3: pocket = 0x2222; break;          // Footwork, late sixteenths
    case 9: pocket = 0x8282; break;          // Dark Skippy, alternating pushes
    default: return false;
  }
  const auto attacks = GenreIdiom::genre_lab::cells::onsetMask(bass);
  if (!attacks) return false;
  const uint16_t kick = r.keptKickMask;
  blocked |= kick;
  const unsigned role = GenreIdiom::genre_lab::cells::roleOf(r);
  const unsigned turn = r.press + (role == 1 ? 1u : role == 3 ? 2u : 0u);
  const bool move = r.realizationDepth == 2;
  // Only inspect the empty tail directly following an independent attack.
  // No crossing held notes, harmony changes, protected pauses or the bar end.
  uint16_t mask = 0;
  const int first = __builtin_ctz(attacks);
  for (int i = first; i < 15; ++i) {
    const auto& note = bass.steps[i];
    if (!(attacks & (1u << i)) || note.slide || note.ghost ||
        (blocked & (1u << i)) || (move && (i == first || note.accent || (harmony & stepBit(i))))) continue;
    for (int j = i+1; j < 16 && j-i <= (move ? 3 : 1); ++j) {
      const unsigned bit = 1u << j;
      if ((harmony & stepBit(j)) || bass.steps[j].note >= 0 ||
          (j < 15 && bass.steps[j+1].slide)) break;
      if (blocked & bit) {
        // An optional kick can sound in the rest before a Footwork pickup.
        if (move && r.recipe == 3 && (kick & bit)) continue;
        break;
      }
      if (!(bit & 0x1111u)) mask |= bit;
    }
  }
  if (!mask) return false;
  const uint16_t near = move ? (kick >> 1) : (kick << 2);
  if (mask & near) mask &= near;
  if (mask & pocket) mask &= pocket;
  unsigned skip = turn % __builtin_popcount(mask);
  while (skip--) mask &= mask - 1;
  const int dest = __builtin_ctz(mask);
  int source = dest-1;
  while (source > 0 && bass.steps[source].note < 0) --source;
  if (move) {
    bass.steps[dest] = bass.steps[source];
    bass.steps[source] = SynthStep{};
  } else {
    auto& tail = bass.steps[dest];
    tail = SynthStep{};
    tail.note = bass.steps[source].note;
    tail.velocity = bass.steps[source].velocity;
    tail.slide = true;
  }
  return true;
}

}  // namespace broken_beat_development
}  // namespace GroovePuterRhythm

#endif  // GROOVEPUTER_GENERATION_MIGRATION_BROKEN_BEAT_DEVELOPMENT_H
