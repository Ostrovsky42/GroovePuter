#ifndef GROOVEPUTER_GENERATION_MIGRATION_SKANK_DEVELOPMENT_H
#define GROOVEPUTER_GENERATION_MIGRATION_SKANK_DEVELOPMENT_H

#include "../idiom/genre_idiom.h"

namespace GroovePuterRhythm::skank_development {

// An offbeat echoes a stab a half or a whole beat later. On a full offbeat
// pattern, P3 instead lets one interior stroke fall silent. The original
// first and last attacks frame both variations, including the final bar.
inline void apply(const GenreIdiom::Request& r, StepMask harmony,
                  uint16_t blocked, SynthPattern& lead) {
  if (r.generativeMode != 5 || !r.realizationDepth || r.barFunction == BarFunction::Break ||
      (r.recipe != 0 && r.recipe != 5 && r.recipe != 10 && r.recipe != 11 && r.recipe != 30))
    return;
  const uint16_t attacks = GenreIdiom::genre_lab::cells::onsetMask(lead);
  if (!attacks || !(attacks & (attacks - 1u))) return;
  const auto role = GenreIdiom::genre_lab::cells::roleOf(r);
  const unsigned turn = r.press + (role == 1 ? 1u : 0u);
  const bool rework = r.realizationDepth == 2;
  if (!rework && (turn % 3u != 0 || !r.liveliness)) return;

  // Only steps 6 and 10 (zero-based) can have an earlier offbeat and
  // leave the fourth beat clear. Clock bits run opposite to synth masks.
  const bool dense = __builtin_popcount(attacks & 0x4444u) >= 3;
  // In a one-bar P3 loop, filling the missing offbeat can undo the
  // displacement just made by the phrase writer. Leave that space open.
  if (rework && !dense && (r.barOrdinal == GenreIdiom::kNoBarOrdinal || r.phraseBars == 1) &&
      __builtin_popcount(attacks) >= 3 && __builtin_popcount(attacks & 0x4444u) == 2) return;
  for (unsigned n = 0; n < 2; ++n) {
    const int s = ((turn + n) & 1u) ? 10 : 6;
    const unsigned bit = 1u << s;
    if ((blocked & bit) || !(attacks & (bit - 1)) || !(attacks >> (s + 1))) continue;
    auto& step = lead.steps[s];
    if (step.accent || step.slide || lead.steps[s+1].slide) continue;
    if (dense) {
      if (!rework || !(attacks & bit) || (harmony & stepBit(s))) continue;
      step = SynthStep{};
      return;
    }
    if (!r.liveliness || step.note >= 0 ||
        lead.steps[s-1].note >= 0 || lead.steps[s+1].note >= 0) continue;
    const int from = (attacks & (bit >> 2)) ? s - 2 : s - 4;
    if (!(attacks & (1u << from))) continue;
    bool sameChord = true;
    for (int j = from + 1; j <= s; ++j)
      if (harmony & stepBit(j)) sameChord = false;
    if (!sameChord) continue;
    const auto& source = lead.steps[from];
    if (source.velocity < 2) continue;
    step = SynthStep{};
    step.note = source.note;
    step.velocity = static_cast<uint8_t>(source.velocity * 2u / 3u);
    step.timing = source.timing;
    return;
  }
}

} // namespace GroovePuterRhythm::skank_development
#endif  // GROOVEPUTER_GENERATION_MIGRATION_SKANK_DEVELOPMENT_H
