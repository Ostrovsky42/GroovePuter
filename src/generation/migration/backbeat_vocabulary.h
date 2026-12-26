#ifndef GROOVEPUTER_GENERATION_MIGRATION_BACKBEAT_VOCABULARY_H
#define GROOVEPUTER_GENERATION_MIGRATION_BACKBEAT_VOCABULARY_H

#include "../idiom/genre_idiom.h"

namespace GroovePuterRhythm::backbeat_vocabulary {
namespace cells = GenreIdiom::genre_lab::cells;

// Keep the source phrasing and feel. A return may ring for a second or
// third sixteenth, stopping before a new harmony, a kick, a bass or a stab.
inline void ring(SynthPattern& lead, int s, int length, StepMask harmony, uint16_t blocked) {
  if (lead.steps[s].note < 0) return;
  for (int j = s + 1; j < s + length && j < 16; ++j) {
    if ((harmony & stepBit(j)) || (blocked & (1u << j)) || lead.steps[j].note != -1) break;
    lead.steps[j] = lead.steps[s];
    lead.steps[j].slide = true;
    lead.steps[j].accent = false;
  }
}

inline int chordPitch(const GenreIdiom::Request& r, int s, uint8_t tone, int anchor) {
  const auto& chord = r.chords->steps[s];
  const int pitch = cells::tonePitch(chord, GenreIdiom::groove_detail::chordTone(chord, tone, false),
                                     false, {55, 71});
  if (pitch - anchor > 7 && pitch - 12 >= 53) return pitch - 12;
  if (anchor - pitch > 7 && pitch + 12 <= 71) return pitch + 12;
  return pitch;
}

// In a skank keep the weak beats as the frame. Dotted delays decay from
// an actual stroke in this chord. A dry return leaves a hole instead.
inline void skank(const GenreIdiom::Request& r, StepMask harmony, uint16_t blocked,
                  unsigned turn, uint16_t attacks, SynthPattern& lead) {
  const uint16_t offbeats = attacks & 0x4444u;
  if (!offbeats) return;
  const int early = __builtin_ctz(offbeats);
  const int late = 31 - __builtin_clz(static_cast<unsigned>(offbeats));
  const bool rework = r.realizationDepth == 2;
  const unsigned shape = turn % 7;
  const int anchor = shape == 2 || shape == 5 ? late : early;
  // Deep Chord often has just one late skank. Its earlier cut is a
  // pickup to voice, never a delay projected beyond the end of the bar.
  const int answer = early == late ? __builtin_ctz(attacks & ~(1u << anchor))
                                    : anchor == early ? late : early;
  // Shorten the source selectively. At least the chosen skank survives.
  for (int i = 0; i < 16; ++i) {
    if (i == anchor || !(attacks & (1u << i))) continue;
    const bool interior = (offbeats & (1u << i)) && i != answer;
    const bool dry = rework ? shape == 2 || shape == 4 : shape == 5;
    if (i == answer && early == late) continue;
    if ((i == answer && dry) || (rework && interior && shape != 0) ||
        (rework && !(offbeats & (1u << i)) && (shape == 1 || shape == 3 || shape == 6)))
      lead.steps[i] = SynthStep{};
  }
  if (answer != anchor && lead.steps[answer].note >= 0) {
    const cells::Tone tones[] = {cells::kRoot, cells::kThird, cells::kFifth, cells::kSeventh};
    // P2 stays near the root and fifth, leaving the gaps to the player.
    // P3 can thin the backbeat and answer with the third or seventh.
    const uint8_t tone = rework ? tones[turn % 4] : (turn & 1u ? cells::kRoot : cells::kFifth);
    lead.steps[answer].note = chordPitch(r, answer, tone, lead.steps[anchor].note);
  }
  if (shape == 1 || shape == 3 || shape == 6) {
    const int delay = shape == 6 ? 6 : rework ? 3 : 4;
    const int to = anchor + delay;
    if (to < 16 && !(blocked & (1u << to)) && lead.steps[to].note == -1) {
      bool same = true;
      for (int j = anchor + 1; j <= to; ++j)
        if (harmony & stepBit(j)) same = false;
      if (same) {
        lead.steps[to] = lead.steps[anchor];
        lead.steps[to].velocity = lead.steps[anchor].velocity * 2u / 3u;
      }
    }
  }
  ring(lead, anchor, 1 + turn % 3, harmony, blocked);
}

// Trip-Hop keeps one sample cut intact. Move its quieter partner to the
// front or back edge of the cut, sometimes with a second, clipped reply.
inline void chop(const GenreIdiom::Request& r, StepMask harmony, uint16_t blocked,
                 unsigned turn, uint16_t attacks, SynthPattern& lead) {
  const auto loudest = [&](uint16_t mask) {
    int selected = __builtin_ctz(mask);
    for (int i = selected + 1; i < 16; ++i)
      if ((mask & (1u << i)) && lead.steps[i].velocity > lead.steps[selected].velocity)
        selected = i;
    return selected;
  };
  const int head = loudest(attacks);
  const int tail = loudest(attacks & ~(1u << head));
  const bool rework = r.realizationDepth == 2;
  const int pivot = (turn % 2 == 0) != rework ? head : tail;
  const int other = pivot == head ? tail : head;
  const int direction = pivot < other ? 1 : -1;
  const int distance = 1 + turn % 3;
  const int target = pivot + direction * distance;
  if (target < 0 || target > 15 || target == other || (blocked & (1u << target))) return;
  const bool leaveGap = turn % 5 == 1;
  for (int i = 0; i < 16; ++i)
    if (i != pivot && (i != other || leaveGap) && (attacks & (1u << i)))
      lead.steps[i] = SynthStep{};
  auto cut = [&](int s, int velocity) {
    if (s < 0 || s > 15 || (blocked & (1u << s)) || lead.steps[s].note != -1) return;
    auto& step = lead.steps[s];
    const uint8_t tones[] = {cells::kFifth, cells::kThird, cells::kRoot, cells::kSeventh};
    step.note = chordPitch(r, s, tones[turn % 4], lead.steps[pivot].note);
    step.velocity = velocity;
    step.timing = lead.steps[pivot].timing;
  };
  cut(target, 72);
  if (turn % 5 >= 3) cut(target + direction * (rework ? 2 : 1), 51);
  ring(lead, turn % 3 ? other : pivot, 2, harmony, blocked);
}

inline void apply(const GenreIdiom::Request& r, StepMask harmony, uint16_t silence,
                  uint16_t bass, const SynthPattern& low, const DrumPatternSet& kit,
                  SynthPattern& lead) {
  if (!r.genreVocabulary || !r.realizationDepth || r.liveliness != 1 ||
      r.barFunction == BarFunction::Break || r.barFunction == BarFunction::Reduction) return;
  const bool techno = GenreIdiom::writesOstinato(r.generativeMode, r.recipe);
  const bool dub = r.generativeMode == 5 &&
      (!r.recipe || r.recipe == 5 || r.recipe == 10 || r.recipe == 11 || r.recipe == 30);
  const bool trip = r.generativeMode == 6 && (!r.recipe || r.recipe == 31);
  if (!techno && !dub && !trip) return;
  // Choosing another open TAKE draw can displace a completely silent
  // bar. Dub and Trip-Hop develop the single-bar cuts only.
  if (!techno && r.takeReply) return;
  // A TAKE already supplies all sounding bass steps, including holds.
  if (!r.takeReply)
    for (int i = 0; i < 16; ++i)
      if (low.steps[i].note != -1) bass |= 1u << i;
  const uint16_t blocked = silence | bass | cells::kickMaskOf(kit);
  if (techno) return GenreIdiom::ostinato::varyStabs(r, blocked, lead);
  if (!r.chords || !r.chords->valid) return;
  const uint16_t attacks = cells::onsetMask(lead);
  if (__builtin_popcount(attacks) < 2 || !(attacks & ~blocked)) return;
  // Only the short, unaccented profile strokes are candidates. Never
  // break a held line or re-articulate a protected or explicitly tied step.
  for (const auto& note : lead.steps)
    if (note.slide || note.accent || note.note == -2) return;
  const unsigned turn = r.press;
  if (dub) skank(r, harmony, blocked, turn, attacks, lead);
  else chop(r, harmony, blocked, turn, attacks, lead);
}

}  // namespace GroovePuterRhythm::backbeat_vocabulary
#endif  // GROOVEPUTER_GENERATION_MIGRATION_BACKBEAT_VOCABULARY_H
