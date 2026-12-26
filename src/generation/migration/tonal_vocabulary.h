#ifndef GROOVEPUTER_GENERATION_MIGRATION_TONAL_VOCABULARY_H
#define GROOVEPUTER_GENERATION_MIGRATION_TONAL_VOCABULARY_H

#include "../idiom/genre_idiom.h"

namespace GroovePuterRhythm::tonal_vocabulary {
namespace cells = GenreIdiom::genre_lab::cells;

// The onset and its entire gate are one note. Leave an actual glide,
// a harmonic boundary inside the gate and the two outside pitches alone.
inline void voice(SynthPattern& b, StepMask harmony, int at, int pitch) {
  const int old = b.steps[at].note;
  if (pitch < 48 || pitch > 84 || old == pitch || b.steps[at].slide) return;
  int end = at + 1;
  while (end < 16 && b.steps[end].slide) {
    if (b.steps[end].note != old || (harmony & stepBit(end))) return;
    ++end;
  }
  int before = at - 1, after = end;
  while (before >= 0 && b.steps[before].note < 0) --before;
  while (after < 16 && b.steps[after].note < 0) ++after;
  if (before < 0 || after == 16 ||
      std::abs(pitch - b.steps[before].note) > 12 ||
      std::abs(pitch - b.steps[after].note) > 12) return;
  for (int s = at; s < end; ++s) b.steps[s].note = pitch;
}

// Synthwave. Lift the second beat into the leap, flatten its peak, or
// let the sustained answer rise before it lands. Neon Lead has its own
// chord-specific long line and already varies both entry and register.
inline void arc(const GenreIdiom::Request& r, StepMask harmony, uint16_t attacks,
                unsigned draw, SynthPattern& b) {
  if (r.recipe == 43) return;
  const auto scale = cells::scaleMask(r);
  auto bend = [&](int at, int degrees) {
    if (!(attacks & (1u << at))) return;
    int pitch = b.steps[at].note;
    const int direction = degrees > 0 ? 1 : -1;
    for (int i = 0; i < std::abs(degrees); ++i)
      pitch = cells::scaleNeighbor(pitch, direction, scale);
    voice(b, harmony, at, pitch);
  };
  switch (draw % 7u) {
    case 1: bend(4, 2); break;
    case 2: bend(6, -2); break;
    case 3: bend(8, 2); break;
    case 4: bend(4, 3); bend(6, -1); break;
    case 5: bend(12, 2); break;
    case 6: bend(8, -2); bend(12, 1); break;
  }
}

// Darksynth. Keep the pedal, the chromatic stab on beat three and
// the final jump. Echo the first punch or answer it below the pedal.
inline void counterRiff(const GenreIdiom::Request& r, StepMask harmony,
                        uint16_t attacks, unsigned draw, SynthPattern& b) {
  if (!(attacks & 1u) || !(attacks & (1u << 8))) return;
  const auto pedal = b.steps[0].note;
  const auto scale = cells::scaleMask(r);
  const int low = cells::scaleNeighbor(pedal, -1, scale);
  const int high = cells::scaleNeighbor(cells::scaleNeighbor(pedal, 1, scale), 1, scale);
  const int punch = attacks & (1u << 3) ? b.steps[3].note : high;
  auto answer = [&](int s, int pitch) {
    if (attacks & (1u << s)) voice(b, harmony, s, pitch);
  };
  switch (draw % 7u) {
    case 1: answer(11, punch); break;
    case 2: answer(6, low); break;
    case 3: answer(3, low); answer(11, high); break;
    case 4: answer(6, punch); answer(11, low); break;
    case 5: answer(11, low); break;
    case 6: answer(3, pedal); answer(6, high); break;
  }
}

// Rave. A repeated stab can answer in the third or fifth of the
// chord actually sounding there. Keep the first and closing stabs.
inline void stabs(const GenreIdiom::Request& r, StepMask harmony, uint16_t attacks,
                  unsigned draw, SynthPattern& b) {
  if (!r.chords || !r.chords->valid || draw % 7u == 0) return;
  const int last = 31 - __builtin_clz(static_cast<unsigned>(attacks));
  // The open Rave profiles already alternate running lines. Psytrance
  // can return a whole bar on one pitch even on repeated draft draws.
  if (r.draftReroll && r.recipe != 4) return;
  attacks &= ~(1u << last);
  attacks &= attacks - 1;
  if (!attacks) return;
  const int early = __builtin_ctz(attacks);
  const int late = 31 - __builtin_clz(static_cast<unsigned>(attacks));
  auto stab = [&](int s, bool fifth) {
    const auto& chord = r.chords->steps[s];
    const auto pc = fifth ? chord.fifthPc : chord.thirdPc;
    if (pc >= 12 || !(chord.chordPcs & (1u << pc))) return;
    const int old = b.steps[s].note;
    const int above = (pc - old % 12 + 12) % 12;
    voice(b, harmony, s, old + (above > 7 ? above - 12 : above));
  };
  const unsigned turn = draw % 7u;
  if (turn <= 2 || turn >= 5) stab(early, turn == 2 || turn == 6);
  if (turn >= 3 && (early != late || turn < 5)) stab(late, turn == 4 || turn == 5);
}

// Chip. Reorder a complete four-note run inside one chord. The fast
// pulse, each beat's pitch inventory and the octave at the close survive.
inline void arpeggio(StepMask harmony, uint16_t attacks, unsigned draw, SynthPattern& b) {
  constexpr uint8_t turns[] = {0, 2, 4, 6, 12, 10, 14};
  const auto beats = turns[draw % 7u];
  for (int beat = 1; beat < 4; ++beat) {
    const int s = beat * 4;
    if (!(beats & (1u << beat)) || ((attacks >> s) & 15) != 15 ||
        (harmony & (stepBit(s+1) | stepBit(s+2) | stepBit(s+3)))) continue;
    auto* run = b.steps + s;
    if (run[0].slide || run[1].slide || run[2].slide || run[3].slide ||
        (s < 12 && run[4].slide)) continue;
    // A turn of the top two notes can expose a large leap into the
    // following beat. Use the inner pair if that register would split.
    int a = (draw / 7u + beat) % 2u && beat != 3 ? 3 : 1;
    if (a == 3 && run[4].note >= 0 && std::abs(run[4].note - run[2].note) > 12) a = 1;
    if (std::abs(run[1].note - run[3].note) > 12 ||
        (a == 1 && std::abs(run[0].note - run[2].note) > 12)) continue;
    const auto pitch = run[a].note;
    run[a].note = run[2].note;
    run[2].note = pitch;
  }
}

// Lo-Fi. Lift a finger early to leave a breath before the next attack.
// The longer pad in Lo-Fi House can release up to a beat early.
inline void release(uint16_t attacks, unsigned draw, SynthPattern& b) {
  uint16_t tails = 0;
  for (int i = 1; i < 16; ++i) {
    if (b.steps[i].note >= 0 && !(attacks & (1u << i)) &&
        (i == 15 || !b.steps[i+1].slide)) tails |= 1u << i;
  }
  if (!tails) return;
  const unsigned count = __builtin_popcount(tails);
  unsigned skip = draw % count;
  while (skip--) tails &= tails - 1;
  int s = __builtin_ctz(tails);
  int start = s;
  while (start && !(attacks & (1u << start))) --start;
  const unsigned room = s - start > 4 ? 4 : s - start;
  if (!room || b.steps[start].accent || b.steps[start].slide) return;
  const int trim = (draw / count) % (room + 1u);
  for (int n = 0; n < trim; ++n) b.steps[s-n] = SynthStep{};
}

inline void apply(const GenreIdiom::Request& r, StepMask harmony, uint16_t, uint16_t,
                  const SynthPattern&, const DrumPatternSet&, SynthPattern& b) {
  const auto role = cells::roleOf(r);
  if (!r.genreVocabulary || role == 3 || r.barFunction == BarFunction::Break) return;
  // Keep the first TAKE as a reference. On a draft reroll only the
  // opening changes here. A new contrast score in bars 2 or 3 can
  // select a different octave against the retained neighbouring bars.
  if (r.takeReply && (r.press == 1 || (r.draftReroll && role != 0))) return;
  const auto attacks = cells::onsetMask(b);
  if (!attacks) return;
  // A and its reprise share the turn. The second bar answers differently.
  const unsigned draw = r.press + (role == 1 ? 3u : 0u) + (r.realizationDepth == 2 ? 2u : 0u);
  switch (r.generativeMode) {
    case 1: arc(r, harmony, attacks, draw, b); break;
    case 2: counterRiff(r, harmony, attacks, draw, b); break;
    case 4: stabs(r, harmony, attacks, draw, b); break;
    case 8: arpeggio(harmony, attacks, draw, b); break;
    case 15:
      // A shortened gate changes the draft contrast score. On the
      // sparse profiles that can displace a deliberately silent answer.
      if (!r.draftReroll || r.recipe == 0 || r.recipe == 37 || r.recipe == 40)
        release(attacks, draw, b);
      break;
  }
}

}  // namespace GroovePuterRhythm::tonal_vocabulary
#endif  // GROOVEPUTER_GENERATION_MIGRATION_TONAL_VOCABULARY_H
