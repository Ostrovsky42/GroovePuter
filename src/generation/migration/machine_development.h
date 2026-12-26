#ifndef GROOVEPUTER_GENERATION_MIGRATION_MACHINE_DEVELOPMENT_H
#define GROOVEPUTER_GENERATION_MIGRATION_MACHINE_DEVELOPMENT_H

#include "../idiom/genre_idiom.h"

namespace GroovePuterRhythm::machine_development {

// Write the upper voice once the bass has chosen which side of beat four
// to answer on. The idiom still owns deliberate silence and the cadence.
// GRAPH projects the resulting notes with the other pitched voices.
inline void writeHook(const GenreIdiom::Request& r, const GenreIdiom::IdeaPlan& plan,
                      StepMask harmony, uint16_t bass, SynthPattern& lead) {
  using namespace GenreIdiom;
  if (r.generativeMode != 3 || (r.recipe != 0 && r.recipe != 26) ||
      (r.realizationDepth != 1 && r.realizationDepth != 2) ||
      !r.liveliness || r.barFunction == BarFunction::Break ||
      !genre_lab::cells::onsetMask(lead)) return;
  const auto role = genre_lab::cells::roleOf(r);
  const bool close = role == 3;
  const bool funk = r.recipe == 26;
  const bool rework = r.realizationDepth == 2;
  const auto rest = plan.protectedLeadSilence[role];
  const uint16_t blocked = rest | bass;
  // Original springs up and falls back. Electro Funk drops first, then
  // catches the rebound. All intervals use the idiom's C minor template.
  struct Cell { uint8_t start, leap, land, turn; };
  static constexpr Cell cells[2][4] = {
      {{7, 15, 12, 10}, {3, 12, 7, 5}, {7, 14, 10, 12}, {0, 10, 7, 5}},
      {{12, 3, 7, 10}, {15, 7, 12, 10}, {10, 3, 7, 5}, {17, 10, 15, 12}},
  };
  // MATERIAL advances the phrase identity together with the press. Keep
  // the stride odd there and in GENRE. Rotate pitch on each rhythmic cycle.
  const unsigned draw = r.press + 2u * r.deckSeed;
  const auto& cell = cells[funk][(draw + r.press / 8u) % 4];
  const int root = r.rootPitchClass % 12;
  const int base = 60 + (root >= 6 ? root - 12 : root);
  const int shift = barDegreeShift(k_electro_machine, r.barOrdinal, r.phraseBars) +
                    barShapeFor(plan, role, base - 24).leadRank;
  const bool pickup = rest == 0x00ffu;
  const bool shortened = role == 2 && plan.idea == Idea::ReducedMotif;
  // In an open draft, changing a template can select a different Profile
  // instead. Its pitches can block the next press's bass octave (11..13).
  const bool develop = r.liveliness == 1 && !r.draftReroll;
  const bool opening = develop && !(role & 1u) && !pickup && !shortened;
  // Use the same opening on the reprise. Different starting pitches on
  // the two levels can meet on the leap, their shared second attack.
  enum Entry { Spring, Repeat, Space, Pivot, Reverse, Scoop };
  // Weight the familiar spring twice. Seven entries advance independently
  // of the four pitch cells and eight original rhythms.
  static constexpr Entry entries[] = {Spring, Repeat, Space, Pivot, Reverse, Spring, Scoop};
  constexpr unsigned cycle = sizeof(entries) / sizeof(entries[0]);
  const auto entry = opening ? entries[r.press % cycle] : Spring;
  const int neighbor = rework ? cell.land : cell.turn;
  int first = cell.start, second = cell.leap, third = rework ? cell.turn : cell.land;
  switch (entry) {
    case Repeat: second = first; third = cell.leap; break;
    case Space: second = cell.land; third = cell.leap; break;
    case Pivot: first = rework ? cell.land : cell.start; break;
    case Reverse: first = cell.leap; second = cell.start; break;
    case Scoop: first = cell.turn; second = cell.start; third = cell.leap; break;
    case Spring: break;
  }
  // P2 clips its reply before the octave, P3 answers across the bass.
  // Keep 11..13 entirely free, including the gate of a held note.
  int start = bool(draw & 1u) != funk ? 1 : 2;
  int leap = draw & 2u ? 4 : 5;
  int land = bool(draw & 4u) != rework ? 8 : 7;
  const int reply = rework != (role == 1) ? 15 : 9;
  if (entry == Repeat) {
    start = 1;
    leap = 2;
  } else if (entry == Space) {
    if (rework) start = 3 - start;
    leap = 7;
    land = 8;
  } else if (entry == Reverse) {
    start = 4;
    leap = 5;
  }
  int last = role == 1 ? neighbor : cell.start;
  if (opening) {
    switch ((r.press / cycle) % 3u) {
      case 1: last = neighbor; break;
      case 2: last = cell.leap == third ? cell.land : cell.leap; break;
    }
  }
  // KEEP can reserve every attack of the cell. Leave the previous idiom
  // intact in that case so that a sounding loop stays audible.
  const uint16_t attacks = pickup ? (1u << 9) | (1u << 15) :
      (1u << start) | (1u << leap) | (shortened ? 0u : (1u << land) | (1u << reply));
  const int until = close ? 11 : 16;
  const bool minimal = close && plan.ending == Ending::Minimal;
  const uint16_t writable = attacks & ~blocked &
      (minimal ? (1u << start) : close ? ~(1u << reply) : 0xffffu);
  if (!(attacks & ~blocked) || (develop && !writable)) return;
  auto pitchOf = [&](int semi, int degree) {
    return base + GenreIdiom::detail::mapSemi(
        GenreIdiom::detail::transposeDegrees(semi, degree), r.scale);
  };
  // Voice the whole call and its responses together. In this progression
  // the answer may rise above the call, and the final bar sits lowest.
  // If the full shape cannot fit the Electro corridor (48..71), keep the
  // written octave. The idiom still owns the cadence from step 11.
  int octave = 0;
  if (develop) {
    const bool single = r.barOrdinal == kNoBarOrdinal || r.phraseBars == 1;
    const int lift = barShapeFor(plan, 1, base - 24).leadRank;
    const int closeShift = barDegreeShift(k_electro_machine, 3, r.phraseBars);
    const int high = pitchOf(funk ? cell.start : cell.leap, single ? shift : (lift > 0 ? lift : 0));
    const int low = pitchOf(funk ? cell.leap : cell.start, single ? shift : closeShift);
    if (high > 71 && low >= 60 && high <= 83) octave = -12;
    if (low < 48 && low >= 36 && high <= 59) octave = 12;
    // Resolve an exposed leap into the closing bar from the opening tone.
    if (role == 2 && opening &&
        std::abs(pitchOf(last, shift) - pitchOf(cell.start, closeShift)) > 12)
      last = cell.start;
  }
  auto place = [&](int s, int semi, int velocity, bool stretch = false) {
    if (s >= until || (blocked & (1u << s))) return;
    const bool hold = stretch && s + 1 < until &&
                      !(blocked & (1u << (s + 1))) && !(harmony & stepBit(s + 1));
    int pitch = pitchOf(semi, shift) + octave;
    // Approach a fixed cadence from the tonic if the final new attack
    // would otherwise jump more than an octave. Leave its gate intact.
    if (develop && close && !(writable >> (s + 1))) {
      int cadence = until;
      while (cadence < 16 && lead.steps[cadence].note < 0) ++cadence;
      if (cadence < 16 && std::abs(pitch - lead.steps[cadence].note) > 12)
        pitch = base;
    }
    GenreIdiom::detail::place(lead, s, pitch, hold ? 2 : 1, velocity, false);
  };
  // Preserve the planned tonic, fifth, run-up or delayed held note, including
  // the original release. A shortened call leaves the whole next beat free.
  for (int s = 0; s < until; ++s) lead.steps[s] = SynthStep{};
  if (pickup) {
    place(9, cell.leap, 76);
    place(15, cell.land, 91);
    return;
  }
  place(start, first, 88, start == 1 && leap != 2);
  if (minimal) return;
  place(leap, second, entry == Repeat ? 76 : 100);
  if (shortened) return;
  place(land, third, entry == Repeat ? 100 : 82, rework && reply == 15 && r.liveliness == 1);
  if (close) return;
  // Answer by step on the second bar. A second leap here can send the
  // transition back to the opening across more than an octave.
  place(reply, last, 74);
  if (r.liveliness == 2)
    place(reply == 15 ? 9 : 15, role == 1 ? cell.start : neighbor, 65);
}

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
