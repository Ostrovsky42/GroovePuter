#ifndef GROOVEPUTER_GENERATION_MIGRATION_STAB_DEVELOPMENT_H
#define GROOVEPUTER_GENERATION_MIGRATION_STAB_DEVELOPMENT_H

#include "../idiom/genre_idiom.h"

namespace GroovePuterRhythm::stab_development {

// Let one stab ring for another sixteenth. In the response bar a quiet
// retrigger replaces the extension; the third bar restores the original gate.
inline void apply(const GenreIdiom::Request& r, StepMask harmony, uint16_t blocked,
                  SynthPattern& lead) {
  if (r.generativeMode != 4 || (r.recipe != 0 && r.recipe != 4 && r.recipe != 24) ||
      !r.realizationDepth || !r.liveliness || r.barFunction == BarFunction::Break) return;
  const uint16_t attacks = GenreIdiom::genre_lab::cells::onsetMask(lead);
  if (__builtin_popcount(attacks) < 2) return;
  const unsigned role = GenreIdiom::genre_lab::cells::roleOf(r);
  const bool answer = r.realizationDepth == 2 && (role == 1 || role == 3);
  const int last = 31 - __builtin_clz(static_cast<unsigned>(attacks));
  blocked |= r.keptKickMask;
  if (role == 3) blocked |= 0xe000u;
  uint16_t choices = 0;
  for (int i=1; i<last; ++i) {
    if (!(attacks & (1u << (i-1))) || (blocked & (1u << i)) ||
        (harmony & stepBit(i)) || lead.steps[i].note >= 0 ||
        lead.steps[i+1].slide || lead.steps[i-1].velocity < 3 ||
        lead.steps[i-1].ghost || lead.steps[i-1].slide) continue;
    choices |= 1u << i;
  }
  if (!choices) return;
  // Psytrance favours the pulse just after the beat; Break Rave anticipates
  // the next kick. The base profile alternates early and late releases.
  const uint16_t preferred = r.recipe == 4 ? 0x2222u :
      r.recipe == 24 ? (r.keptKickMask >> 1) : (r.press & 1u ? 0xff00u : 0x00ffu);
  if (choices & preferred) choices &= preferred;
  unsigned n = (r.press + (role == 2 ? 0 : role) + (r.realizationDepth == 2)) %
      __builtin_popcount(choices);
  while (n--) choices &= choices-1;
  const int at = __builtin_ctz(choices);
  const auto& from = lead.steps[at-1];
  auto& to = lead.steps[at];
  to = SynthStep{};
  to.note = from.note;
  to.slide = !answer;
  to.timing = from.timing;
  to.velocity = answer ? from.velocity * (r.recipe == 4 ? 55 : 72) / 100 : from.velocity;
}

}  // namespace GroovePuterRhythm::stab_development
#endif  // GROOVEPUTER_GENERATION_MIGRATION_STAB_DEVELOPMENT_H
