#ifndef GROOVEPUTER_GENERATION_MIGRATION_POCKET_DEVELOPMENT_H
#define GROOVEPUTER_GENERATION_MIGRATION_POCKET_DEVELOPMENT_H

#include "../idiom/genre_idiom.h"

namespace GroovePuterRhythm::pocket_development {

inline int choose(uint16_t options, unsigned draw) {
  unsigned skip = draw % __builtin_popcount(options);
  while (skip--) options &= options - 1;
  return __builtin_ctz(options);
}

// Keep the One, accented octave pops and the actual kick anchors. Short,
// quiet notes here are deterministic articulations, not probabilistic hits.
inline bool apply(const GenreIdiom::Request& r, StepMask harmony,
                  uint16_t blocked, SynthPattern& bass) {
  if (r.generativeMode != 12 || (r.recipe != 0 && r.recipe != 35) ||
      (r.realizationDepth != 1 && r.realizationDepth != 2) || !r.liveliness ||
      r.hasKeptBass || r.barFunction == BarFunction::Break) return false;
  const uint16_t attacks = GenreIdiom::genre_lab::cells::onsetMask(bass);
  if (!attacks) return false;
  const auto kicks = r.keptKickMask;
  const uint16_t before = (kicks >> 1) | ((kicks & 1u) << 15);
  const uint16_t after = kicks << 1;
  const auto role = GenreIdiom::genre_lab::cells::roleOf(r);
  const bool rework = r.realizationDepth == 2;
  const unsigned draw = r.press + (role == 1 ? 3u : role == 3 ? 7u : 0u);
  // Leave the last three subdivisions to the Corpus snare pickup.
  blocked |= kicks | (r.recipe == 35 && role == 3 ? 0xe000u : 0u);
  const int first = __builtin_ctz(attacks);
  uint16_t tails = 0, mute = 0, gaps = 0;
  int8_t source[16]{};
  int prior = -1;
  for (int s = first; s < 16; ++s) {
    const unsigned bit = 1u << s;
    const auto& n = bass.steps[s];
    if (harmony & stepBit(s)) prior = -1;
    if (n.note >= 0) prior = (attacks & bit) ? s : -1;
    if (s == first || (blocked & bit) || n.accent || n.ghost ||
        (s < 15 && bass.steps[s+1].slide)) continue;
    if (n.note >= 0) {
      if (!(attacks & bit) && (before & bit)) tails |= bit;
      if (!n.slide && n.velocity > 54 && s % 4) mute |= bit;
      continue;
    }
    // Borrow a short note only within this chord. A held or sliding
    // figure must not be broken apart to make a syncopation.
    if (prior < 0 || s % 4 == 0 || s - prior > 3 ||
        !(mute & (1u << prior))) continue;
    gaps |= bit;
    source[s] = static_cast<int8_t>(prior);
  }
  // In the answer bar, leave space around a kick by dropping one
  // interior weak pluck. Preserve harmonic entrances and the last note.
  if (rework && role == 1 && __builtin_popcount(attacks) >= 4) {
    uint16_t rests = mute & (before | after);
    for (int i = first+1; i < 16; ++i)
      if ((harmony & stepBit(i)) || !(attacks >> (i+1))) rests &= ~(1u << i);
    if (rests) {
      bass.steps[choose(rests, draw)] = SynthStep{};
      return true;
    }
  }
  // P2 leaves a breath before the kick or damps a plucked note. P3
  // displaces the pluck, answering behind the kick in the Corpus kit
  // and anticipating it in Original. Alternate that relationship in A'.
  if (gaps && (rework || draw % 3 == 1)) {
    const bool late = (r.recipe == 35) != (role == 1);
    const auto preferred = gaps & (late ? after : before);
    const int to = choose(preferred ? preferred : gaps, draw);
    const int from = source[to];
    bass.steps[to] = bass.steps[from];
    bass.steps[from] = SynthStep{};
    return true;
  }
  if (tails && (!mute || (!rework && draw % 3 == 0))) {
    bass.steps[choose(tails, draw)] = SynthStep{};
    return true;
  }
  if (!mute) return false;
  const auto preferred = mute & (rework ? after : before);
  const int s = choose(preferred ? preferred : mute, draw + (rework ? 1u : 0u));
  bass.steps[s].velocity = rework ? 44 : 52;
  return true;
}
}  // namespace GroovePuterRhythm::pocket_development

#endif  // GROOVEPUTER_GENERATION_MIGRATION_POCKET_DEVELOPMENT_H
