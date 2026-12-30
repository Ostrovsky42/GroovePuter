#ifndef GROOVEPUTER_GENERATION_MIGRATION_NEON_DEVELOPMENT_H
#define GROOVEPUTER_GENERATION_MIGRATION_NEON_DEVELOPMENT_H

#include "../idiom/genre_idiom.h"

namespace GroovePuterRhythm {
namespace neon_development {

inline void apply(const GenreIdiom::Request& r, StepMask harmony,
                  uint16_t blocked, SynthPattern& lead) {
  if (r.generativeMode != 1 || !r.liveliness || !r.realizationDepth ||
      r.realizationDepth > 2 || r.barFunction == BarFunction::Break ||
      (r.recipe != 0 && r.recipe != 29 && r.recipe != 43)) return;
  const unsigned role = GenreIdiom::genre_lab::cells::roleOf(r);
  if (role == 3) return;
  const auto attacks = GenreIdiom::genre_lab::cells::onsetMask(lead);
  if (__builtin_popcount(attacks) < 2) return;
  blocked |= r.keptKickMask;
  const bool line = r.recipe == 43;
  const bool transform = r.realizationDepth == 2;
  // Keep every attack, including repeated pitches introduced by the response.
  // Work only on the end of a tie within a single chord.
  uint16_t releases = 0;
  int start = -1;
  for (int i = 0; i < 16; ++i) {
    if (harmony & stepBit(i)) start = -1;
    const auto& s = lead.steps[i];
    if (s.note < 0) { start = -1; continue; }
    if (attacks & (1u << i)) start = i;
    if (start < 0 || i - start < (line ? 3 : 1) || !s.slide ||
        (i < 15 && lead.steps[i+1].slide)) continue;
    // The long vocal line can sustain into a free sixteenth at P3.
    if (line && transform && i < 15 && lead.steps[i+1].note < 0 &&
        !(blocked & (1u << (i+1))) && !(harmony & stepBit(i+1)) &&
        (i >= 14 || !lead.steps[i+2].slide)) {
      auto& tail = lead.steps[i+1];
      tail = SynthStep{};
      tail.note = s.note;
      tail.velocity = lead.steps[start].velocity;
      tail.slide = true;
      return;
    }
    if (i < 14 && !(blocked & (1u << i))) releases |= 1u << i;
  }
  if (!releases) return;
  // Original repeats its articulation on the return. Corpus follows the
  // second half of the bar. At P3 separate a second gate across the beat.
  unsigned n = (r.press + (role == 1) + (r.recipe == 29 ? 2u : 0u) +
                (transform ? 1u : 0u)) % __builtin_popcount(releases);
  auto choices = releases;
  while (n--) choices &= choices - 1;
  const int end = __builtin_ctz(choices);
  if (transform && role == 1 && !line) {
    // Articulate the last sixteenth of a held note as a softer answer.
    int head = end;
    while (head > 0 && lead.steps[head].slide) --head;
    auto& reply = lead.steps[end];
    reply.slide = false;
    reply.accent = false;
    reply.velocity = 1 + lead.steps[head].velocity * 2 / 3;
  } else {
    lead.steps[end] = SynthStep{};
  }
  if (transform && !line) {
    releases &= end < 8 ? 0xff00u : 0x00ffu;
    if (releases) lead.steps[__builtin_ctz(releases)] = SynthStep{};
  }
}

} // namespace neon_development
} // namespace GroovePuterRhythm
#endif  // GROOVEPUTER_GENERATION_MIGRATION_NEON_DEVELOPMENT_H
