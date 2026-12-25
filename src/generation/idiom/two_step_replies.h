#ifndef GROOVEPUTER_GENERATION_IDIOM_TWO_STEP_REPLIES_H
#define GROOVEPUTER_GENERATION_IDIOM_TWO_STEP_REPLIES_H

#include "genre_lab_cell_synths.h"

namespace GenreIdiom {
namespace two_step {
namespace cells = genre_lab::cells;

// Last bass pickup and answering stab, in sixteenths from zero. The same
// phrase card comes back in bar three. Bar two and the cadence answer it.
struct Reply { uint8_t low, high; };
inline Reply reply(const Request& r) {
  constexpr Reply cards[] = {
      {14, 11}, {10, 15}, {13, 10}, {11, 14}, {15, 9}, {9, 13},
      {14, 7}, {10, 13}, {13, 15}, {7, 11}, {11, 7}};
  const auto role = cells::roleOf(r);
  const unsigned shift = role == 1 ? 3 : role == 3 ? 5 : 0;
  return cards[(r.press % 11 + shift) % 11];
}

// Turn the last attack into a short pickup. Keep the earlier notes, never
// overwrite an occupied step or a phrase rest. Pitch stays in the same
// template chord (Original and 2-Step have one chord per bar).
inline void moveTail(SynthPattern& pattern, uint8_t target, uint16_t avoid) {
  const uint16_t attacks = cells::onsetMask(pattern);
  if (!attacks || !(attacks & (attacks - 1))) return;
  int last = 15;
  while (!(attacks & (1u << last))) --last;
  // Prefer free late subdivisions. If the end is full, leave a
  // deliberate gap before the backbeat instead of doubling an attack.
  for (int offset = 0; offset < 12; ++offset) {
    const uint8_t step = 4 + (target - 4 + offset) % 12;
    if ((avoid & (1u << step)) || pattern.steps[step].note >= 0) continue;
    target = step;
    break;
  }
  if (pattern.steps[target].note >= 0 || (avoid & (1u << target))) return;
  const SynthStep note = pattern.steps[last];
  for (int i = last; i < 16; ++i) pattern.steps[i] = SynthStep{};
  pattern.steps[target] = note;
  pattern.steps[target].slide = false;
}

inline void varyTemplate(const Request& r, const IdeaPlan& plan, SynthPattern& a, SynthPattern& b) {
  if (!r.realizationDepth || !r.liveliness || !r.level) return;
  const auto role = cells::roleOf(r);
  const bool phrase = r.barOrdinal != kNoBarOrdinal && r.phraseBars != 1;
  const uint16_t restA = phrase ? plan.protectedBassSilence[role] : 0;
  const uint16_t restB = phrase ? plan.protectedLeadSilence[role] : 0;
  const auto card = reply(r);
  const bool rework = r.realizationDepth == 2;
  if (rework) moveTail(a, card.low, restA | 0x1010u);
  const uint16_t bass = r.hasKeptBass ? r.keptBassMask : cells::onsetMask(a);
  // Break up the dense three-stab run when the reply arrives early.
  // Do not cut a held note or the two-note short call.
  const int gap = card.high < 11 ? 10 : rework ? 9 : -1;
  if (gap >= 0 && !b.steps[gap].slide && !b.steps[gap+1].slide &&
      b.steps[gap-1].note >= 0 && b.steps[gap+1].note >= 0)
    b.steps[gap] = SynthStep{};
  // The template already voiced the cadence. Moving its final attack before
  // another note would make that earlier note the resolution instead.
  if (!phrase || role != 3)
    moveTail(b, rework ? card.low : card.high, restB | bass);
  if (r.hasKeptBass) {
    // Trim a stab and its ties together. Do not leave a new attack halfway
    // through a sustained note after removing its onset.
    const uint16_t attacks = cells::onsetMask(b);
    bool mute = false;
    for (unsigned s = 0; s < 16; ++s) {
      if (attacks & (1u << s)) mute = bass & (1u << s);
      if (mute) b.steps[s] = SynthStep{};
    }
  }
}

// Re-time the cell before resolving pitch, so the moved note reads its
// destination chord. A missing pickup in a sustained sub cell is deliberate.
inline void moveCellTail(cells::Note* notes, uint8_t count, uint8_t target, uint16_t avoid) {
  if (!count) return;
  for (unsigned i = 0; i < count; ++i) avoid |= 1u << notes[i].step;
  for (unsigned i = 0; i < 9; ++i) {
    const uint8_t step = 7 + (target - 7 + i) % 9;
    if (avoid & (1u << step)) continue;
    notes[count-1].step = step;
    notes[count-1].len = 1;
    return;
  }
}
} // namespace two_step
} // namespace GenreIdiom
#endif  // GROOVEPUTER_GENERATION_IDIOM_TWO_STEP_REPLIES_H
