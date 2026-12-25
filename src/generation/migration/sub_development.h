#ifndef GROOVEPUTER_GENERATION_MIGRATION_SUB_DEVELOPMENT_H
#define GROOVEPUTER_GENERATION_MIGRATION_SUB_DEVELOPMENT_H

#include "../idiom/genre_idiom.h"

namespace GroovePuterRhythm {
namespace sub_development {

// Grid masks have bit zero on beat one. Harmonic clocks use stepBit().
struct Shape {
  uint16_t syncopation;
  uint8_t velocity;
  uint8_t minGate;
};

inline bool apply(const GenreIdiom::Request& r, StepMask harmony,
                  uint16_t blocked, SynthPattern& bass) {
  if (r.generativeMode != 14 || (r.realizationDepth != 1 && r.realizationDepth != 2) ||
      !r.liveliness ||
      r.hasKeptBass || r.barFunction == BarFunction::Break) return false;
  Shape shape{};
  switch (r.recipe) {
    case 18: shape = {0x2088, 59, 4}; break; // long atmospheric notes
    case 19: shape = {0x8aa8, 72, 2}; break; // shuffled funk pickups
    case 21: shape = {0x4c44, 83, 1}; break; // clipped octave answers
    case 0: case 20: case 27:
      shape = {0x28c8, 70, 2}; break; // dance and its corpus drum kit
    default: return false;
  }
  const auto attacks = GenreIdiom::genre_lab::cells::onsetMask(bass);
  if (!attacks) return false;
  const uint16_t kicks = r.keptKickMask;
  blocked |= kicks;
  const unsigned role = GenreIdiom::genre_lab::cells::roleOf(r);
  const unsigned draw = r.press + (role == 1 ? 3u : role == 3 ? 5u : 0u);
  const bool rework = r.realizationDepth == 2;
  // Bring back the opening in bar three. An answer may anticipate the kick,
  // but the last sixteenth of the cadence is reserved for the drum fill.
  const uint16_t beforeKick = (kicks >> 1) | ((kicks & 1u) << 15);
  const uint16_t afterKick = kicks << 1;
  const uint16_t allowed = ~(blocked | 0x1111u | (role == 3 ? 0x8000u : 0u));
  uint16_t clip = 0, extend = 0, pickup = 0;
  int previous = -1, onset = -1;
  for (int s = 0; s < 16; ++s) {
    const unsigned bit = 1u << s;
    if (harmony & stepBit(s)) previous = onset = -1;
    if (attacks & bit) onset = s;
    const auto& note = bass.steps[s];
    if (note.note >= 0) previous = s;
    if (!(allowed & bit) || onset < 0) continue;
    // Long sub notes can take a soft second attack without changing
    // their release or carrying the pitch into another chord.
    if (r.recipe == 18 && rework && !(attacks & bit) && note.note >= 0 &&
        s - onset >= 3 && (shape.syncopation & bit)) pickup |= bit;
    if (s < 15 && bass.steps[s+1].slide) continue;
    if (note.note >= 0) {
      // Only shorten a tied tail. Never remove an attack or detach a slide.
      if (!(attacks & bit) && !(pickup & bit) && s - onset >= shape.minGate - 1) clip |= bit;
      continue;
    }
    if (previous == s-1 && s-onset < shape.minGate + 1 && !(beforeKick & bit))
      extend |= bit;
    // Do not turn a breath into a sixteenth-note run.
    if ((shape.syncopation & bit) && s-previous >= 2 &&
        (s == 15 || bass.steps[s+1].note < 0 || (kicks & (bit << 1))))
      pickup |= bit;
  }
  const bool answer = rework ? draw % 4 != 0 : draw % 4 == 1;
  uint16_t options = answer && pickup ? pickup : clip ? clip : extend ? extend : pickup;
  if (!options) return false;
  const uint16_t near = options & (options == clip || rework ? beforeKick : afterKick);
  if (near) options = near;
  unsigned n = (draw + (rework ? 1u : 0u)) % __builtin_popcount(options);
  while (n--) options &= options - 1;
  const int step = __builtin_ctz(options);
  auto& dest = bass.steps[step];
  if (clip & (1u << step)) {
    dest = SynthStep{};
  } else if (dest.note >= 0) {
    dest.slide = false;
    dest.velocity = shape.velocity;
  } else {
    int source = step - 1;
    while (source > 0 && bass.steps[source].note < 0) --source;
    dest = SynthStep{};
    dest.note = bass.steps[source].note;
    dest.slide = source == step - 1;
    dest.velocity = dest.slide ? bass.steps[source].velocity : shape.velocity;
  }
  return true;
}
} // namespace sub_development
} // namespace GroovePuterRhythm

#endif  // GROOVEPUTER_GENERATION_MIGRATION_SUB_DEVELOPMENT_H
