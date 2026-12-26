#ifndef GROOVEPUTER_GENERATION_IDIOM_PAIRED_GROOVE_WRITER_H
#define GROOVEPUTER_GENERATION_IDIOM_PAIRED_GROOVE_WRITER_H

// Included after genre_lab_cell_synths.h in genre_idiom.h.
#include "paired_groove_ideas.h"
#include "paired_groove_register.h"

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

// Project a melodic target onto the chord under this attack. Prefer the
// indicated direction and register. A sparse chord can force a wider leap.
inline int hookPitch(const StepChord& chord, int target, int low, int high) {
  const uint16_t pcs = chord.chordPcs ? chord.chordPcs : 1u << chord.rootPc;
  int best = 60, cost = 1000;
  for (int pitch = 60; pitch <= 79; ++pitch) {
    if (!(pcs & (1u << (pitch % 12)))) continue;
    const int outside = pitch < low ? low - pitch : pitch > high ? pitch - high : 0;
    const int score = 20 * outside + std::abs(target - pitch);
    if (score < cost) {
      best = pitch;
      cost = score;
    }
  }
  return best;
}

enum class Turn : uint8_t { Lift, Dip, Walk };

struct HookLine {
  Turn turn;
  int8_t distance;  // Signed target in semitones, before chord projection.
};

inline HookLine chooseLine(const Request& r, int role) {
  const bool club = r.recipe == 22;
  const bool falling = club != (role == 1);
  const HookLine original{Turn::Lift, static_cast<int8_t>(falling ? -3 : 4)};
  if (r.liveliness != 1 || role == 3 || r.barFunction == GroovePuterRhythm::BarFunction::Break)
    return original;
  // This cycle runs across the 13 rhythm cards. The same press gives the
  // same outer pitches to P2, P3 and the reprise, even on a different slot.
  constexpr HookLine lines[] = {
      {Turn::Lift, 4}, {Turn::Dip, 4}, {Turn::Walk, 7}, {Turn::Lift, -2},
      {Turn::Walk, -7}, {Turn::Dip, 2}, {Turn::Lift, 5}, {Turn::Dip, -4},
      {Turn::Walk, 6}, {Turn::Lift, 3}, {Turn::Walk, -5}};
  const auto index = r.press % (sizeof lines / sizeof *lines);
  if (!index) return original;
  auto line = lines[index];
  // Club answers from the other end of the chord. Keep its first motion
  // distinct even on a returning figure with the same two endpoints.
  if (club) {
    line.distance = -line.distance;
    if (line.turn == Turn::Lift) line.turn = Turn::Dip;
    else if (line.turn == Turn::Dip) line.turn = Turn::Lift;
  }
  if (role == 1) {
    line.distance = line.distance > 0 ? -3 : 4;
    line.turn = Turn::Lift;
  }
  return line;
}

inline int turnPitch(const StepChord& chord, Turn turn, int bottom, int top) {
  if (turn == Turn::Dip) return hookPitch(chord, top - 7, top - 9, bottom - 1);
  if (turn == Turn::Walk)
    return hookPitch(chord, (bottom + top) / 2, bottom + 1, top - 1);
  return hookPitch(chord, bottom + 7, top + 1, bottom + 9);
}

// Estimate the middle pitch of the three-note version on its own chord.
inline int writeHook(const Request& r, GrooveIdea idea, const GrooveBar& bar,
                     uint16_t mask, uint16_t silence, uint16_t sustain, SynthPattern& out,
                     uint8_t guideStep = kNoBarOrdinal) {
  detail::clear(out);
  if (!mask) return -1;
  const auto fallback = synth::tonicChord(r);
  const auto at = [&](uint8_t s) -> const StepChord& { return synth::chordAt(r, fallback, s); };
  const uint8_t first = __builtin_ctz(mask);
  const uint8_t last = 31 - __builtin_clz(mask);
  const bool club = r.recipe == 22;
  const auto role = r.barFunction == GroovePuterRhythm::BarFunction::Return ? 0 : synth::roleOf(r);
  // The three bass families start their line in different parts of the
  // keyboard. An alternate reply changes the voicing, not the drum pattern.
  constexpr int8_t offset[] = {0, 3, -4};
  const auto shift = offset[(idea.bass / 2 + idea.answer) % 3];
  const auto line = chooseLine(r, role);
  const bool falling = line.distance < 0;
  // Choose the pair together. At the reprise a new chord can put the
  // nearest opening note in the wrong inversion for the original interval.
  const int target = (falling ? 70 : 65) + shift;
  const int reach = line.turn == Turn::Walk ? 8 : 6;
  int call = 0, end = 0, best = 1000;
  for (int pitch = falling ? 64 : 60; pitch <= (falling ? 73 : 68); ++pitch) {
    if (!(at(first).chordPcs & (1u << (pitch % 12)))) continue;
    const int destination = pitch + line.distance;
    const int next = falling ? hookPitch(at(last), destination, pitch - reach, pitch - 1)
                             : hookPitch(at(last), destination, pitch + 1, pitch + reach);
    // Leave a chord tone below both ends for a downward turn.
    const int room = line.turn == Turn::Dip && (falling ? next : pitch) < 64 ? 9 : 0;
    const int cost = std::abs(target - pitch) + 3 * std::abs(next - destination) + room;
    if (cost < best) {
      best = cost;
      call = pitch;
      end = next;
    }
  }
  if (!call) {
    call = hookPitch(at(first), target, 60, 79);
    end = hookPitch(at(last), call + line.distance, 60, 79);
  }
  if (role == 3) {
    // Resolve to the local root. When auditioning over a kept groove,
    // an alternate accent card leaves the next downbeat open on the fifth.
    const bool open = r.draftReroll && r.kickFromKept && r.keptKickMask && idea.accents;
    const auto tone = chordTone(at(last), open ? synth::kFifth : synth::kRoot, false);
    end = synth::tonePitch(at(last), tone, false, {63, 74});
  }
  const int top = call > end ? call : end;
  const int bottom = call < end ? call : end;
  for (uint8_t s = first; s <= last; ++s) {
    if (!(mask & (1u << s))) continue;
    int pitch = call;
    uint8_t velocity = club ? 78 : 86;
    if (s == last && (first != last || role == 3)) {
      pitch = end;
      velocity = role == 3 ? 80 : 72;
    } else if (role == 3) {
      pitch = hookPitch(at(s), end + 3, end + 1, end + 7);
    } else if (s != first) {
      if (bar.exchange) {
        pitch = turnPitch(at(s), line.turn, bottom, top);
        velocity = club ? 90 : 80;
      } else {
        const bool echo = __builtin_popcount(mask & ((1u << s) - 1)) % 2 == 0;
        if (echo) pitch = hookPitch(at(s), call, bottom, top);
        else if (falling || call < 65) pitch = hookPitch(at(s), call + 3, call + 1, call + 6);
        else pitch = hookPitch(at(s), call - 3, call - 6, call - 1);
        velocity = 66;
      }
    }
    const uint8_t len = gate(r, fallback, s, (sustain & (1u << s)) ? 2 : 1, silence | mask);
    detail::place(out, s, pitch, len, velocity, false);
  }
  if (guideStep < 16 && __builtin_popcount(mask) == 2)
    return turnPitch(at(guideStep), line.turn, bottom, top);
  return -1;
}

inline uint16_t writeVoice(const Request& r, const GrooveBar& bar, uint16_t mask,
                           uint16_t silence, bool bass, SynthPattern& out) {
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
    // Without a progression the closing reply resolves on the tonic or fifth.
    if (!bass && !r.chords && synth::roleOf(r) == 3 && !(mask >> (s + 1)))
      tone = synth::kFifth;
    // Over a retained rhythm, let the second half answer in another register.
    // Keep the opening tone and chord boundaries under writePart's control.
    if (r.draftReroll && r.keptKickMask && r.kickFromKept && r.realizationDepth && r.liveliness && s >= 8 && count) {
      const auto idea = chooseGrooveIdea(r);
      if (bass && (idea.answer != idea.accents) && !pickup)
        tone = (tone == synth::kOctave) ? synth::kRoot : synth::kOctave;
    }
    // Echo the alternate response one octave up on the opening root.
    if (r.draftReroll && r.keptKickMask && r.kickFromKept && r.realizationDepth && r.liveliness && bass && !count &&
        (chooseGrooveIdea(r).answer ^ ((r.press / 13u) % 2u))) tone = synth::kOctave;
    const uint8_t velocity = bass ? (accent ? 104 : pickup ? 72 : 90) : (count % 2 ? 68 : 78);
    const uint8_t length = bass && !pickup ? bar.bassLength : 1;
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
  const bool opening = reprise || ((role == 0 || role == 2) &&
      (r.barOrdinal == kNoBarOrdinal || r.phraseBars < 8 || !(r.barOrdinal & 4u)));
  uint8_t guideStep = kNoBarOrdinal;
  if (depth && r.liveliness == 1 && opening && bar.answer && !restB) {
    const auto* moved = groove_detail::placeReply(idea, r.press, r.recipe == 22, depth == 2,
                                                 bar.bass | actual);
    if (moved) bar.answer = groove_detail::replyMask(*moved, depth == 2);
    if (depth == 1)
      guideStep = moved ? moved->lift : groove_detail::cells[idea.bass].hook[idea.answer].lift;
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
  if (depth && r.liveliness) {
    const int guide = groove_detail::writeHook(r, idea, bar, replies, restB, sustain, lead, guideStep);
    // The statement and its return must agree even when different chords
    // follow them. Only a reply or cadence may use that chord as a tie-break.
    if (r.liveliness == 1)
      paired_register::voice(lead, (reprise || !(role & 1u)) ? kNoPc : r.nextRootPc,
                            false, guide);
  } else {
    groove_detail::writeVoice(r, bar, replies, restB, false, lead);
  }
}
} // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_PAIRED_GROOVE_WRITER_H
