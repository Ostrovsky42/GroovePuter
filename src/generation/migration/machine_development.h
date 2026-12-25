#ifndef GROOVEPUTER_GENERATION_MIGRATION_MACHINE_DEVELOPMENT_H
#define GROOVEPUTER_GENERATION_MIGRATION_MACHINE_DEVELOPMENT_H

#include "../idiom/genre_idiom.h"

namespace GroovePuterRhythm::machine_development {

// Shift the emphasis between existing attacks. A longer gate can occupy
// one free cell, but must never turn a retrigger into a tie.
inline bool apply(const GenreIdiom::Request& r, StepMask harmony,
                  uint16_t blocked, SynthPattern& bass) {
  if (r.generativeMode != 3 || (r.recipe != 0 && r.recipe != 26) ||
      (r.realizationDepth != 1 && r.realizationDepth != 2) ||
      r.hasKeptBass || !r.liveliness || r.barFunction == BarFunction::Break)
    return false;
  const auto attacks = GenreIdiom::genre_lab::cells::onsetMask(bass);
  if (!attacks) return false;
  const uint16_t kicks = r.keptKickMask;
  blocked |= kicks;
  const auto role = GenreIdiom::genre_lab::cells::roleOf(r);
  const bool answer = role == 1;
  const bool close = role == 3;
  const bool rework = r.realizationDepth == 2;
  const bool corpus = r.recipe == 26;
  const unsigned draw = r.press + (answer ? 1u : close ? 3u : 0u);
  const uint16_t before = (kicks >> 1) | ((kicks & 1u) << 15);
  const uint16_t after = kicks << 1;
  uint16_t free = 0, gate = 0;
  for (int s = __builtin_ctz(attacks) + 1; s < 16; ++s) {
    const unsigned bit = 1u << s;
    const auto& n = bass.steps[s];
    if (!(attacks & bit) || (blocked & bit) || n.slide || n.accent ||
        n.ghost || !n.velocity || (s < 15 && bass.steps[s+1].slide)) continue;
    free |= bit;
    if (s >= 15 || (harmony & stepBit(s+1)) || (blocked & (bit << 1)) ||
        (before & (bit << 1)) || bass.steps[s+1].note >= 0 ||
        (s < 14 && bass.steps[s+2].slide)) continue;
    gate |= bit;
  }
  if (!free) return false;
  // A loop and the opening / reprise of a phrase share the octave hook.
  // Even bars keep their own answer, with a possible turn at the ending.
  const bool single = r.barOrdinal == GenreIdiom::kNoBarOrdinal || r.phraseBars == 1;
  const unsigned length = r.phraseBars ? r.phraseBars : 4;
  const bool ending = close && length >= 4 && r.barOrdinal + 1u == length;
  if (rework) {
    // Each pair of bits represents the earlier/later destinations of one
    // interior attack. Exclude held notes and repeated-pitch pulses.
    uint32_t moves = 0;
    for (int i = 1; i < 15; ++i) {
      if (!(free & (1u << i)) || bass.steps[i].fx || !(attacks >> (i+1)) ||
          (harmony & stepBit(i))) continue;
      int prior = i-1;
      while (prior > 0 && bass.steps[prior].note < 0) --prior;
      if (bass.steps[prior].note == bass.steps[i].note) continue;
      for (int dir : {-1, 1}) {
        const int to = i + dir;
        const auto& dst = bass.steps[to];
        if ((blocked & (1u << to)) || dst.note >= 0 || dst.slide || dst.accent ||
            dst.ghost || dst.fx || (to > i && (harmony & stepBit(to))) ||
            (to < 15 && bass.steps[to+1].slide)) continue;
        moves |= 1u << (2*i + (dir > 0));
      }
    }
    // The Electro riff jumps an octave on the last sixteenth of beat one.
    // Answer it just before or after beat four, leaving the snare exposed.
    // Require both the original call and an eligible tonic to displace.
    constexpr int call = 3, reply = 12;
    constexpr uint16_t hook = 1u | (1u << call);
    const uint32_t offbeat = moves & (3u << (2 * reply));
    const bool echo = !answer && !close && offbeat && (attacks & hook) == hook &&
        bass.steps[call].note == bass.steps[0].note + 12 &&
        bass.steps[reply].note == bass.steps[0].note;
    if (echo) moves = offbeat;
    else if (!single && !answer && !close) moves = 0;
    if (moves) {
      const unsigned count = __builtin_popcount(moves);
      const bool vary = ending && (r.press & 1u);
      // If the sole displacement has already sounded, the unshifted
      // articulation is the only alternative that respects the blockers.
      if (!vary || count > 1) {
        unsigned skip = (r.press / 2u + unsigned(corpus) + unsigned(vary)) % count;
        while (skip--) moves &= moves - 1;
        const int choice = __builtin_ctz(moves);
        const int from = choice / 2;
        const int to = from + ((choice & 1) ? 1 : -1);
        // On dense answers let one movable note rest on selected takes.
        // The same press keeps the response at bar six aligned with bar two.
        const bool breath = answer && length >= 4 && !single &&
            __builtin_popcount(attacks) >= 6 && (r.press % 4u == 2u + unsigned(corpus));
        if (!breath) {
          bass.steps[to] = bass.steps[from];
          if (echo) bass.steps[to].note = bass.steps[call].note;
        }
        bass.steps[from] = SynthStep{};
        return true;
      }
    }
  }
  // Return to the opening articulation in bar three. Keep the cadence
  // clipped and exchange the pre/post-kick emphasis in the answer.
  const bool gateTurn = draw % 3 == (corpus ? 1u : 0u);
  const bool sustain = !close && gate && (gateTurn != rework);
  uint16_t options = sustain ? gate : free;
  const uint16_t near = options & ((corpus != answer) != rework ? after : before);
  if (near) options = near;
  else if (options & 0xeeeeu) options &= 0xeeeeu;
  unsigned skip = (draw + unsigned(rework)) % __builtin_popcount(options);
  while (skip--) options &= options - 1;
  const int s = __builtin_ctz(options);
  auto& n = bass.steps[s];
  if (sustain) {
    auto& tail = bass.steps[s+1];
    tail = SynthStep{};
    tail.note = n.note;
    tail.velocity = n.velocity;
    tail.slide = true;
  } else {
    const bool stress = rework != answer;
    const int delta = (corpus ? 20 : 16) + (close ? 6 : 0);
    if (stress && n.velocity < 127)
      n.velocity = n.velocity + delta > 127 ? 127 : n.velocity + delta;
    else if (n.velocity > delta) n.velocity -= delta;
    else n.velocity += delta;
  }
  return true;
}
}  // namespace GroovePuterRhythm::machine_development

#endif  // GROOVEPUTER_GENERATION_MIGRATION_MACHINE_DEVELOPMENT_H
