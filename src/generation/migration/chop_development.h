#ifndef GROOVEPUTER_GENERATION_MIGRATION_CHOP_DEVELOPMENT_H
#define GROOVEPUTER_GENERATION_MIGRATION_CHOP_DEVELOPMENT_H

#include "../idiom/genre_idiom.h"

namespace GroovePuterRhythm::chop_development {

inline void echo(const SynthStep& from, SynthStep& to, unsigned gain) {
  to = SynthStep{};
  to.note = from.note;
  to.velocity = static_cast<uint8_t>(from.velocity * gain / 100u);
  to.timing = from.timing;
}

inline void apply(const GenreIdiom::Request& r, StepMask harmony,
                  uint16_t blocked, SynthPattern& lead) {
  if (r.generativeMode != 11 || !r.realizationDepth || r.barFunction == BarFunction::Break ||
      (r.recipe != 0 && r.recipe != 16 && r.recipe != 17 && r.recipe != 34 && r.recipe != 42))
    return;
  const uint16_t attacks = GenreIdiom::genre_lab::cells::onsetMask(lead);
  if (__builtin_popcount(attacks) < 2) return;
  const int first = __builtin_ctz(attacks);
  const int last = 31 - __builtin_clz(static_cast<unsigned>(attacks));
  const auto role = GenreIdiom::genre_lab::cells::roleOf(r);
  const bool rework = r.realizationDepth == 2;
  const unsigned turn = r.press + (role == 1 ? 1u : 0u);
  // Original and the drums-only recipe 34 share their phrasing. Golden Era
  // cuts on eighths, Dusty Jazz answers later, 42 keeps its melodic contour.
  const bool jazz = r.recipe == 17;
  const uint16_t grid = r.recipe == 16 ? 0x4444u : jazz ? 0x8888u :
                        r.recipe == 42 ? 0xaaaau : 0xccccu;
  const uint16_t avoid = blocked | r.keptKickMask;
  // An exposed sample in the answer bar can be cut into three
  // diminishing eighths without filling any of its surrounding rests.
  if (rework && role == 1 && r.liveliness && !jazz && r.recipe != 42 &&
      first + 4 < last && lead.steps[first].velocity >= 6 &&
      !(avoid & (0x14u << first))) {
    bool held = true;
    for (int s = first + 1; s <= first + 4; ++s) {
      if (!lead.steps[s].slide || lead.steps[s].note != lead.steps[first].note ||
          lead.steps[s].accent || (harmony & stepBit(s))) held = false;
    }
    if (held) {
      echo(lead.steps[first], lead.steps[first+2], 72);
      echo(lead.steps[first], lead.steps[first+4], 58);
      return;
    }
  }
  // Release one held sample a sixteenth early. Never detach a tie, cut
  // an accented note, or erase an attack to manufacture a new rhythm.
  if (rework || !r.liveliness || turn % 3u == 1) {
    for (int i = last-1; i > first; --i) {
      auto& tail = lead.steps[i];
      if (!tail.slide || tail.note < 0 || lead.steps[i-1].note != tail.note ||
          lead.steps[i+1].slide || (avoid & (1u << i)) || (harmony & stepBit(i))) continue;
      int start = i;
      while (start > first && lead.steps[start].slide) --start;
      if (lead.steps[start].accent || (jazz && i-start < 2)) continue;
      tail = SynthStep{};
      if (!rework || jazz) return;
      blocked |= 1u << i;
      break;
    }
  }
  if (!r.liveliness || (role == 3 && !rework)) return;
  // Find the latest two attacks in the same harmonic event. Repeat the
  // actual interval and spacing only when the complete fragment fits.
  int previous = -1, source = -1;
  uint16_t candidates = 0;
  int8_t sources[16]{}, prior[16]{};
  for (int i = first; i < last; ++i) {
    if (harmony & stepBit(i)) previous = source = -1;
    const unsigned bit = 1u << i;
    if (attacks & bit) {
      previous = source;
      source = i;
      continue;
    }
    if (source < 0 || lead.steps[source].velocity < 3 || lead.steps[i].note >= 0 ||
        lead.steps[i+1].slide || ((blocked | avoid) & bit) || !(grid & bit)) continue;
    if (i-source < (jazz ? 3 : 2) || i-source > 6) continue;
    candidates |= bit;
    sources[i] = source;
    prior[i] = previous;
  }
  if (!candidates) return;
  const unsigned count = __builtin_popcount(candidates);
  unsigned index = (turn + (rework ? (count+1)/2 : 0)) % count;
  while (index--) candidates &= candidates - 1;
  const int at = __builtin_ctz(candidates);
  source = sources[at];
  previous = prior[at];
  if (rework && previous >= 0 && !jazz && r.recipe != 42 && source-previous <= 3) {
    const int second = at + source-previous;
    if (second < last && (candidates & (1u << second)) && sources[second] == source &&
        lead.steps[previous].velocity >= 3) {
      echo(lead.steps[previous], lead.steps[at], 72);
      echo(lead.steps[source], lead.steps[second], 58);
      return;
    }
  }
  echo(lead.steps[source], lead.steps[at], jazz ? 55 : 68);
}

} // namespace GroovePuterRhythm::chop_development
#endif  // GROOVEPUTER_GENERATION_MIGRATION_CHOP_DEVELOPMENT_H
