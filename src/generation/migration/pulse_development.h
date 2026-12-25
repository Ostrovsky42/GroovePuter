#ifndef GROOVEPUTER_GENERATION_MIGRATION_PULSE_DEVELOPMENT_H
#define GROOVEPUTER_GENERATION_MIGRATION_PULSE_DEVELOPMENT_H

#include "../idiom/genre_idiom.h"

namespace GroovePuterRhythm::pulse_development {

inline int choose(uint16_t options, unsigned draw) {
  unsigned skip = draw % __builtin_popcount(options);
  while (skip--) options &= options - 1;
  return __builtin_ctz(options);
}

inline bool apply(const GenreIdiom::Request& r, StepMask harmony,
                  uint16_t blocked, SynthPattern& bass) {
  if (r.generativeMode != 2 || (r.recipe != 0 && r.recipe != 28) ||
      (r.realizationDepth != 1 && r.realizationDepth != 2) || !r.liveliness ||
      r.hasKeptBass || r.barFunction == BarFunction::Break) return false;
  const uint16_t attacks = GenreIdiom::genre_lab::cells::onsetMask(bass);
  if (!attacks) return false;
  const auto role = GenreIdiom::genre_lab::cells::roleOf(r);
  const bool rework = r.realizationDepth == 2;
  const bool corpus = r.recipe == 28;
  const unsigned draw = r.press + (role == 1 ? 3u : role == 3 ? 5u : 0u);
  // Preserve the quarter pulse and the final octave/return. In the last
  // bar leave the entire closing beat alone, even on a broken kick.
  blocked |= r.keptKickMask | (role == 3 ? 0xf111u : 0xc111u);
  uint16_t repeated = 0, openings = 0;
  for (int s = 1; s < 14; ++s) {
    const unsigned bit = 1u << s;
    const auto& prev = bass.steps[s-1];
    const auto& here = bass.steps[s];
    if ((blocked & bit) || (harmony & stepBit(s)) || !(attacks & (bit >> 1)) ||
        !(attacks >> (s+1)) || prev.slide || prev.ghost || here.accent || here.ghost ||
        here.slide || bass.steps[s+1].slide) continue;
    if (here.note < 0) {
      if (attacks & (bit << 1)) openings |= bit;
    } else if (prev.note == here.note && here.velocity < 80) {
      // Never remove the semitone pickup, an octave jump or an accent.
      repeated |= bit;
    }
  }
  // The Corpus kit also has rock and half-time kicks. Answer just after
  // their hits; Original leans into the next quarter. Rotate through
  // all eligible positions on intervening draws.
  const uint16_t near = corpus ? r.keptKickMask << 1 : r.keptKickMask >> 1;
  const bool sparse = __builtin_popcount(attacks) <= 10;
  if (openings && sparse) {
    const uint16_t preferred = openings & near;
    const int at = choose(preferred && draw % 3 == 0 ? preferred : openings,
                          draw + (rework ? 1u : 0u));
    const auto& source = bass.steps[at-1];
    auto& reply = bass.steps[at];
    reply = SynthStep{};
    reply.note = source.note;
    reply.slide = !rework;
    reply.velocity = rework ? 68 : source.velocity;
    if (rework && source.note >= 30 && source.note <= 41) reply.note += 12;
    return true;
  }
  if (!repeated) return false;
  const uint16_t preferred = repeated & near;
  const int at = choose(preferred && draw % 3 == 0 ? preferred : repeated,
                        draw + (rework ? 2u : 0u));
  // P2 joins one retrigger to its predecessor. P3 makes a breath
  // and sustains a contrasting pulse in the opposite half of the bar.
  if (!rework) {
    bass.steps[at].slide = true;
  } else {
    bass.steps[at] = SynthStep{};
    const uint16_t other = repeated & (at < 8 ? 0xff00u : 0x00ffu);
    if (other) bass.steps[choose(other, draw / 2)].slide = true;
  }
  return true;
}

} // namespace GroovePuterRhythm::pulse_development
#endif  // GROOVEPUTER_GENERATION_MIGRATION_PULSE_DEVELOPMENT_H
