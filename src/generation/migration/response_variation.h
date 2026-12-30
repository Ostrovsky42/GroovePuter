#ifndef GROOVEPUTER_GENERATION_MIGRATION_RESPONSE_VARIATION_H
#define GROOVEPUTER_GENERATION_MIGRATION_RESPONSE_VARIATION_H

#include "../idiom/genre_idiom.h"

namespace GroovePuterRhythm {
namespace response_variation {

// Bits here follow the synth grid (LSB = first step). The phrase clock
// uses the reverse order and is always queried with stepBit().
struct Response {
  uint16_t positions;
  uint8_t denseAt;
  uint8_t echoVelocity;
};

// Keep the original groove and bass. Give the second voice a short answer
// in the gaps, or a breath when the source already fills the bar.
constexpr Response profiles[] = {
    {0xeeee, 8, 66}, // Acid: leave the four downbeats to the riff
    {0xeeee, 9, 74}, // Synthwave: preserve the eighth-note bass
    {0xaaaa, 7, 70}, // Darksynth: alternate around the ostinato
    {0xe6ee, 7, 80}, // Electro
    {0xaaaa, 8, 82}, // Rave: avoid doubling the offbeat bass
    {0xeeee, 5, 61}, // Dub: no new first beat
    {0xeeec, 5, 57}, // Trip-hop: leave the opening clear
    {0xeeee, 7, 70}, // Breaks
    {0xfffe, 8, 77}, // Chip: short articulations between arpeggios
    {}, {},          // paired groove and ostinato have their own writers
    {0xeeee, 7, 65}, // Hip-hop
    {0xeeee, 7, 79}, // Funk
    {},              // two-step has its own writer
    {0xeeee, 7, 68}, // Drum and bass
    {0xeeee, 6, 59}, // Lo-fi
};

inline int select(uint16_t mask, unsigned ordinal) {
  if (!mask) return -1;
  unsigned n = ordinal % __builtin_popcount(mask);
  while (n--) mask &= mask - 1;
  return __builtin_ctz(mask);
}

// A silent upper part stays silent. Delay one unaccented offbeat in the
// second bar, preserving the opening, the return and the cadence.
inline bool delayAnswer(const GenreIdiom::Request& r, StepMask harmony,
                        uint16_t blocked, SynthPattern& low) {
  if (r.realizationDepth != 2 || !r.liveliness || r.hasKeptBass ||
      r.barOrdinal == GenreIdiom::kNoBarOrdinal || r.barOrdinal % 4 != 1 ||
      r.phraseBars == 2 || r.barFunction == BarFunction::Break ||
      (r.generativeMode != 0 && r.generativeMode != 5 && r.generativeMode != 7))
    return false;
  const auto attacks = GenreIdiom::genre_lab::cells::onsetMask(low);
  for (int i : {10, 6, 14}) {
    const auto& note = low.steps[i];
    if (!(attacks & (1u << i)) || !(attacks & ((1u << i) - 1)) ||
        note.accent || note.slide || low.steps[i+1].note >= 0 ||
        (i < 14 && low.steps[i+2].slide) || (harmony & stepBit(i+1)) ||
        (blocked & (3u << i))) continue;
    low.steps[i+1] = note;
    low.steps[i] = SynthStep{};
    return true;
  }
  return false;
}

// Broken-beat profiles may have a single stab in one harmonic event.
// Let the sub answer once on a weak subdivision. Retain its pitch class,
// never interrupt an existing gate or double a kick, stab or backbeat.
inline bool subPickup(const GenreIdiom::Request& r, StepMask harmony, uint16_t blocked,
                      SynthPattern& low) {
  if (!r.realizationDepth || !r.liveliness || r.barFunction == BarFunction::Break ||
      (r.generativeMode != 7 && r.generativeMode != 14)) return false;
  const unsigned turn = r.press / 3u;
  if (turn % 4 == 0) return false;
  uint16_t available = 0;
  int8_t pitch[16]{};
  int previous = -1;
  for (int i = 0; i < 16; ++i) {
    if (harmony & stepBit(i)) previous = -1;
    if (low.steps[i].note >= 0) {
      previous = low.steps[i].note;
      continue;
    }
    if (previous < 0 || ((blocked | 0x1111u) & (1u << i)) ||
        (i < 15 && low.steps[i+1].slide)) continue;
    available |= 1u << i;
    pitch[i] = previous;
  }
  const int i = select(available, turn - 1u + (r.realizationDepth == 2 ? 2u : 0u));
  if (i < 0) return false;
  low.steps[i] = SynthStep{};
  low.steps[i].note = pitch[i];
  low.steps[i].velocity = 65;
  return true;
}

inline void apply(const GenreIdiom::Request& r, StepMask harmony, uint16_t silence,
                  uint16_t bass, SynthPattern& lead) {
  if (!r.realizationDepth || r.generativeMode >= sizeof profiles / sizeof *profiles ||
      r.barFunction == BarFunction::Break) return;
  const auto profile = profiles[r.generativeMode];
  if (!profile.positions) return;
  const uint16_t attacks = GenreIdiom::genre_lab::cells::onsetMask(lead);
  if (!attacks) return; // preserve intentionally silent bars
  const int first = __builtin_ctz(attacks);
  const unsigned count = __builtin_popcount(attacks);
  const bool dense = count >= profile.denseAt;
  const bool transform = r.realizationDepth == 2;
  const unsigned role = r.barOrdinal == GenreIdiom::kNoBarOrdinal ? 0 : r.barOrdinal % 4;
  const unsigned draw = r.press + (role == 2 ? 0 : role * 3);
  uint16_t gaps = 0, removable = 0;
  int8_t source[16]{};
  for (int i=0; i<16; ++i) {
    const unsigned bit = 1u << i;
    const auto& note = lead.steps[i];
    if (note.note >= 0) {
      // Split a held note without changing its pitch or its release point.
      if (!(attacks & bit) && (profile.positions & bit) && !((bass | silence) & bit)) {
        gaps |= bit;
        source[i] = i;
      }
      if (i != first && (attacks & bit) && !note.accent && !note.slide &&
          (i == 15 || !lead.steps[i+1].slide)) removable |= bit;
      continue;
    }
    if (!(profile.positions & bit) || ((bass | silence) & bit) ||
        (i < 15 && lead.steps[i+1].slide)) continue;
    // Borrow a pitch only within its harmonic event. Prefer an echo, use
    // an anticipation if this event has no previous attack.
    int j = i;
    while (j > 0 && !(harmony & stepBit(j)) && lead.steps[j].note < 0) --j;
    if (lead.steps[j].note < 0) {
      j = i;
      while (j < 15 && !(harmony & stepBit(j+1)) && lead.steps[j].note < 0) ++j;
    }
    if (lead.steps[j].note < 0) continue;
    source[i] = j;
    gaps |= bit;
  }
  // Cycle through ornaments and breaths together so that the P3 reply
  // lands in a different gap even if only one note can be shortened.
  const uint16_t choices = (dense || __builtin_popcount(gaps) < 8)
      ? gaps | removable : gaps;
  if (!choices) return;
  const int offset = transform ? (__builtin_popcount(choices)+1)/2 : 0;
  const int step = select(choices, draw + offset);
  if (removable & (1u << step)) {
    lead.steps[step] = SynthStep{};
    return;
  }
  const auto from = lead.steps[source[step]];
  auto& reply = lead.steps[step];
  reply = SynthStep{};
  reply.note = from.note;
  reply.timing = from.timing;
  reply.velocity = profile.echoVelocity;
  if (transform && removable && count > 2 && !dense && __builtin_popcount(gaps) >= 8) {
    // Trade a secondary note for the displaced answer, retaining the hook.
    lead.steps[select(removable, draw)] = SynthStep{};
  }
}

} // namespace response_variation
} // namespace GroovePuterRhythm
#endif  // GROOVEPUTER_GENERATION_MIGRATION_RESPONSE_VARIATION_H
