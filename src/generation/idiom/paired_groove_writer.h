#ifndef GROOVEPUTER_GENERATION_IDIOM_PAIRED_GROOVE_WRITER_H
#define GROOVEPUTER_GENERATION_IDIOM_PAIRED_GROOVE_WRITER_H

// Included after genre_lab_cell_synths.h in genre_idiom.h.
#include "paired_groove_ideas.h"

namespace GenreIdiom {
namespace groove_detail {
namespace synth = genre_lab::cells;

inline void shape(GrooveBar& bar, GroovePuterRhythm::BarFunction function) {
  using F = GroovePuterRhythm::BarFunction;
  // Quiet anticipations leave the downbeat free. Repeating a motif keeps
  // the original attacks and adds at most one pickup.
  uint16_t candidates = 0;
  switch (function) {
    case F::Build: candidates = 0x8888u; break;
    case F::RepeatWithGhosts: candidates = 0x8080u; break;
    case F::Turnaround: {
      // Answer the last bass note on a different subdivision. Keep step
      // 16 empty for the hat and leave the low voice room to re-enter.
      const uint16_t late = bar.answer & 0xff00u;
      const uint16_t target = (late & 0x0800u) ? 0x2000u : 0x0200u;
      if (late && !(target & bar.bass))
        bar.answer = (bar.answer & 0x00ffu) | target;
      return;
    }
    case F::Break:
      bar.bass = bar.accents;
      bar.pickups = 0;
      bar.answer = 0;
      candidates = 0x8000u;
      break;
    default: return;
  }
  candidates &= ~(bar.bass | bar.answer);
  if (function == F::RepeatWithGhosts) candidates &= -candidates;
  bar.bass |= candidates;
  bar.pickups |= candidates;
}

// Leave space around non-quarter kicks on a kept drum track. When a
// displaced note has no immediate gap, drop the ornament, keep the anchor.
inline uint16_t fitBass(const GrooveBar& bar, uint16_t kicks, uint16_t silence) {
  uint16_t mask = bar.bass & ~silence;
  for (unsigned s = 0; s < 16; ++s) {
    const unsigned bit = 1u << s;
    if (!(mask & kicks & bit) || s % 4 == 0 || (bar.accents & bit)) continue;
    const unsigned free = 0xffffu & ~(mask | silence | kicks | bar.answer);
    const unsigned move = free & (bit << 1) ? bit << 1 : free & (bit >> 1);
    if (move || (bar.pickups & bit)) mask = (mask & ~bit) | move;
  }
  return mask;
}

inline uint8_t gate(const Request& r, const StepChord& fallback, uint8_t s,
                    uint8_t length, uint16_t silence) {
  const StepChord& first = synth::chordAt(r, fallback, s);
  uint8_t n = 1;
  while (n < length && s + n < 16 && !(silence & (1u << (s + n)))) {
    const StepChord& next = synth::chordAt(r, fallback, s + n);
    if (first.rootPc != next.rootPc || first.chordPcs != next.chordPcs) break;
    ++n;
  }
  return n;
}

inline uint8_t chordTone(const StepChord& chord, uint8_t tone, bool bass) {
  const uint8_t pc = synth::tonePc(chord, tone, bass);
  if (pc < 12 && (!chord.chordPcs || (chord.chordPcs & (1u << pc)))) return tone;
  return synth::kRoot;
}

inline uint16_t writeVoice(const Request& r, const GrooveBar& bar, uint16_t mask,
                           uint16_t silence, bool bass, SynthPattern& out,
                           uint16_t sustain = 0) {
  synth::Note notes[16];
  uint8_t count = 0;
  const StepChord fallback = synth::tonicChord(r);
  for (uint8_t s = 0; s < 16; ++s) {
    const unsigned bit = 1u << s;
    if (!(mask & bit)) continue;
    const bool accent = bass && (bar.accents & bit);
    const bool pickup = bass && ((bar.pickups & bit) || !(bar.bass & bit));
    uint8_t tone = bass
        ? (pickup ? synth::kFifth : (count && (s == 6 || s == 10) ? synth::kOctave : synth::kRoot))
        : (count % 2 ? synth::kFifth : synth::kThird);
    if (!bass && bar.exchange && count)
      tone = count == 1 ? synth::kOctave : synth::kFifth;
    // Without a progression the closing reply resolves on the tonic or fifth.
    if (!bass && !r.chords && synth::roleOf(r) == 3 && !(mask >> (s + 1)))
      tone = synth::kFifth;
    // Over a retained rhythm, let the second half answer in another register.
    // Keep the opening tone and chord boundaries under writePart's control.
    if (r.draftReroll && r.keptKickMask && r.kickFromKept && r.realizationDepth && r.liveliness && s >= 8 && count) {
      const auto idea = chooseGrooveIdea(r);
      if (bass && (idea.answer != idea.accents) && !pickup)
        tone = (tone == synth::kOctave) ? synth::kRoot : synth::kOctave;
      // A kept kick can change the resolution without flattening the P3 peak.
      if (!bass && idea.accents && !(bar.exchange && count == 1)) tone = synth::kRoot;
    }
    // Echo the alternate response one octave up on the opening root.
    if (r.draftReroll && r.keptKickMask && r.kickFromKept && r.realizationDepth && r.liveliness && bass && !count &&
        (chooseGrooveIdea(r).answer ^ ((r.press / 13u) % 2u))) tone = synth::kOctave;
    const uint8_t velocity = bass ? (accent ? 104 : pickup ? 72 : 90) : (count % 2 ? 68 : 78);
    const uint8_t length = bass && !pickup ? bar.bassLength : (sustain & bit) ? 2 : 1;
    const uint8_t len = gate(r, fallback, s, length, silence);
    notes[count++] = {s, len, chordTone(synth::chordAt(r, fallback, s), tone, bass),
                      velocity, static_cast<uint8_t>(accent ? synth::kAccent : 0)};
  }
  const synth::Register reg = bass ? synth::Register{33, 52} : synth::Register{60, 79};
  return synth::writePart(r, notes, count, bass, reg, 0, 0, 0, bass, out);
}
} // namespace groove_detail

inline void writePairedGroove(const Request& r, uint8_t depth, SynthPattern& bass,
                             SynthPattern& lead, const IdeaPlan* plan, const DrumPatternSet* drums) {
  const auto idea = chooseGrooveIdea(r);
  const bool reprise = r.barFunction == GroovePuterRhythm::BarFunction::Return;
  // Reserve retained kicks before picking the LIVELY ornament. A blocked
  // pickup with two occupied neighbours would disappear during fitBass.
  const uint16_t keptKicks = depth && r.kickFromKept ? r.keptKickMask : 0;
  GrooveBar bar = grooveBar(idea, reprise ? 0 : r.barOrdinal, r.phraseBars, depth,
                            r.liveliness, keptKicks);
  // In a drum-locked reroll the deck's repeated piano card leaves beat
  // three open. The bass re-enters on its offbeat for the turnaround.
  if (r.draftReroll && r.keptKickMask && r.kickFromKept && !r.hasKeptBass && depth && r.liveliness && r.press % 13u == 12u) {
    bar.bass &= ~0x0100u;
    bar.bassLength = 1;
  }
  // On alternate responses to a retained groove, anticipate an anchor
  // from below. A held bass remains untouched. Leave the closing beat clear.
  if (r.draftReroll && r.keptKickMask && r.kickFromKept && depth && r.liveliness && idea.answer && !r.hasKeptBass) {
    const uint16_t free = 0x0888u & ~(bar.bass | bar.answer | r.keptKickMask);
    const uint16_t pickup = free & -free;
    bar.bass |= pickup;
    bar.pickups |= pickup;
  }
  groove_detail::shape(bar, r.barFunction);
  const bool phrase = plan && r.barOrdinal != kNoBarOrdinal && r.phraseBars != 1;
  const uint8_t role = genre_lab::cells::roleOf(r);
  const uint16_t restA = phrase ? plan->protectedBassSilence[role] : 0;
  const uint16_t restB = phrase ? plan->protectedLeadSilence[role] : 0;
  uint16_t actual = r.keptBassMask;
  if (!r.hasKeptBass) {
    const uint16_t mask = groove_detail::fitBass(bar, r.kickFromKept ? r.keptKickMask : 0, restA);
    actual = groove_detail::writeVoice(r, bar, mask, restA, true, bass);
  }
  // Resolve collisions before projection so a moved reply uses its new chord.
  uint16_t replies = bar.answer & ~(restB | actual);
  for (unsigned s = 0; s < 16; ++s) {
    const unsigned bit = 1u << s;
    if (!(bar.answer & actual & bit) || (restB & bit)) continue;
    const unsigned free = 0xffffu & ~(restB | actual | replies);
    const auto adjacent = free & (bit << 1) ? bit << 1 : free & (bit >> 1);
    if (adjacent) {
      replies |= adjacent;
    } else if (depth && r.liveliness && r.hasKeptBass) {
      // A held bass can cover both neighbouring steps. Keep the reply
      // in its own half of the bar and resolve it on the destination chord.
      const uint16_t space = free & (s < 8 ? 0x00eeu : 0x6e00u) & ~keptKicks;
      replies |= space & -space;
    }
  }
  // If the retained bass crowds a short reply, give it a second stab
  // before the cadence. Never fill an intentional full-bar rest.
  if (r.draftReroll && actual && r.hasKeptBass && depth && r.liveliness && replies && !(replies & (replies - 1))) {
    const uint16_t room = 0x0aaau & ~(restB | actual | replies | (replies << 1) | (replies >> 1));
    replies |= room & -room;
  }
  // Echo the second bar off the retained bass, with space for its next attack.
  if (r.draftReroll && actual && r.hasKeptBass && depth && r.liveliness && role == 1 && replies && idea.answer) {
    const uint16_t room = 0x4444u & ~(restB | actual | replies | (actual >> 1));
    replies |= room & -room;
  }
  // When the hook returns, a high pickup answers the last bass attack.
  if (r.draftReroll && actual && r.hasKeptBass && depth && r.liveliness &&
      role == 2 && replies && !idea.answer) {
    const uint16_t room = 0xa800u & ~(restB | actual | replies);
    replies |= room & -room;
  }
  // Let one reply ring into a free subdivision. Leave the quarter pulses
  // and the last step clear. gate() also stops at a chord change.
  uint16_t sustain = 0;
  if (depth == 2 && r.liveliness && writesPairedGroove(r.generativeMode, r.recipe) &&
      r.barFunction != GroovePuterRhythm::BarFunction::Break) {
    const uint16_t kicks = r.kickFromKept ? r.keptKickMask :
        drums ? (genre_lab::cells::kickMaskOf(*drums) |
                 genre_lab::recipe22KickMask(r, r.barOrdinal == kNoBarOrdinal)) : 0;
    const uint16_t room = ~(0x9111u | kicks | actual | replies | restB);
    const uint16_t choices = replies & (room >> 1);
    // Match the articulation on the return, independent of the drum kit.
    const bool late = phrase && (role & 1u);
    sustain = choices & -choices;
    if (late && (choices & 0xff00u)) {
      const uint16_t second = choices & 0xff00u;
      sustain = second & -second;
    }
  }
  groove_detail::writeVoice(r, bar, replies, restB, false, lead, sustain);
}
} // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_PAIRED_GROOVE_WRITER_H
