#ifndef GROOVEPUTER_GENERATION_MIGRATION_RHYTHM_VOCABULARY_H
#define GROOVEPUTER_GENERATION_MIGRATION_RHYTHM_VOCABULARY_H

#include "response_variation.h"

namespace GroovePuterRhythm::rhythm_vocabulary {

// The 303 can sing through two attacks or hold a stab for an extra sixteenth.
// Both preserve the attack sequence, including repeated pitches.
inline void glideOrHold(unsigned draw, StepMask harmony, SynthPattern& b) {
  uint16_t slides = 0, holds = 0;
  for (int i = 1; i < 16; ++i) {
    const auto& from = b.steps[i-1];
    const auto& to = b.steps[i];
    if (from.note < 0 || from.slide || to.slide || to.accent ||
        (harmony & stepBit(i)) || (i < 15 && b.steps[i+1].slide)) continue;
    if (to.note >= 0 && to.note != from.note) slides |= 1u << i;
    if (to.note == -1 && i % 4) holds |= 1u << i;
  }
  const bool glide = slides && (!holds || draw % 5 < 3);
  const int i = response_variation::select(glide ? slides : holds, draw / 2);
  if (i < 0) return;
  if (!glide) b.steps[i] = b.steps[i-1];
  b.steps[i].slide = true;
  b.steps[i].accent = false;
}

// Push one two-step chord stab a sixteenth ahead of the break. A clipped
// anticipation leaves a whole eighth for the drums. Never move the melody.
inline void anticipateStab(unsigned draw, StepMask harmony, uint16_t blocked, SynthPattern& b) {
  uint16_t stabs = 0;
  for (int i = 1; i < 15; ++i) {
    const auto& n = b.steps[i];
    if (n.note < 0 || n.accent || n.slide || b.steps[i-1].note != -1 ||
        !b.steps[i+1].slide || b.steps[i+1].note != n.note ||
        (i < 14 && b.steps[i+2].slide) || (harmony & stepBit(i)) ||
        (blocked & (1u << (i-1)))) continue;
    stabs |= 1u << i;
  }
  const int i = response_variation::select(stabs, draw / 2);
  if (i < 0) return;
  b.steps[i-1] = b.steps[i];
  if (draw % 5 < 3) b.steps[i].slide = true;
  else b.steps[i] = SynthStep{};
  b.steps[i+1] = SynthStep{};
}

// Cut a sixteenth or an eighth from the sample, then catch its quieter tail.
// No new pitch or extra sounding time. The original release stays put.
inline void sampleChop(unsigned draw, StepMask harmony, uint16_t blocked, SynthPattern& b) {
  uint16_t tails = 0;
  for (int i = 2; i < 16; ++i) {
    const auto& n = b.steps[i];
    if (!n.slide || n.note < 0 || !b.steps[i-1].slide || n.note != b.steps[i-1].note ||
        n.note != b.steps[i-2].note || n.velocity < 3 || (blocked & (1u << i)) ||
        (harmony & (stepBit(i-1) | stepBit(i)))) continue;
    tails |= 1u << i;
  }
  const int i = response_variation::select(tails, draw / 3);
  if (i < 0) return;
  if (draw % 5 > 2 && i >= 3 && b.steps[i-2].slide &&
      b.steps[i-3].note == b.steps[i].note && !(harmony & stepBit(i-2)))
    b.steps[i-2] = SynthStep{};
  b.steps[i-1] = SynthStep{};
  b.steps[i].slide = false;
  b.steps[i].velocity = b.steps[i].velocity * 2u / 3u;
}

// A guitar upstroke can ring on, or be answered by a muted stroke in the
// same space. The accented bass pops and the kick keep their own slots.
inline void mutedUpstroke(unsigned draw, StepMask harmony, uint16_t blocked, SynthPattern& b) {
  uint16_t gaps = 0;
  for (int i = 1; i < 16; ++i) {
    const auto& n = b.steps[i-1];
    if (n.note < 0 || n.slide || n.velocity < 3 || b.steps[i].note != -1 ||
        i % 4 == 0 || (harmony & stepBit(i)) || (blocked & (1u << i)) ||
        (i < 15 && b.steps[i+1].slide)) continue;
    gaps |= 1u << i;
  }
  const int i = response_variation::select(gaps, draw / 2);
  if (i < 0) return;
  auto& n = b.steps[i];
  n = b.steps[i-1];
  n.accent = false;
  n.slide = draw % 5 < 3;
  if (!n.slide) n.velocity /= 2;
}

// Let the snare speak alone by delaying a stab, or close the gate early
// on a unison hit. Never add a sixteenth run at drum & bass tempos.
inline void twoStep(unsigned draw, StepMask harmony, uint16_t blocked,
                    const DrumPattern& snare, SynthPattern& b) {
  uint16_t clips = 0, delays = 0;
  for (int i = 0; i < 15; ++i) {
    const auto& n = b.steps[i];
    const auto& tail = b.steps[i+1];
    if (!snare.steps[i].hit || n.note < 0 || n.accent || n.slide ||
        (i < 14 && b.steps[i+2].slide)) continue;
    const bool tied = tail.slide && tail.note == n.note;
    if (tied) clips |= 1u << i;
    if ((tied || tail.note == -1) && !(harmony & stepBit(i+1)) &&
        !(blocked & (1u << (i+1)))) delays |= 1u << i;
  }
  const bool delay = delays && (!clips || draw % 5 > 2);
  const int i = response_variation::select(delay ? delays : clips, draw / 2);
  if (i < 0) return;
  if (delay) {
    b.steps[i+1] = b.steps[i];
    b.steps[i] = SynthStep{};
  } else b.steps[i+1] = SynthStep{};
}

inline void apply(const GenreIdiom::Request& r, StepMask harmony, uint16_t rest, uint16_t low,
                  const SynthPattern&, const DrumPatternSet& kit, SynthPattern& b) {
  if (!r.genreVocabulary || r.takeReply || r.barFunction == BarFunction::Break || rest) return;
  // Keep a straight reading in the rotation. An odd cycle runs independently
  // of the alternating Acid templates and the eight phrase ideas.
  const unsigned draw = r.press + (r.realizationDepth == 2 ? 2u : 0u);
  if (draw % 5 == 0) return;
  const uint16_t blocked = low | GenreIdiom::genre_lab::cells::kickMaskOf(kit);
  switch (r.generativeMode) {
    case 0:
      if (r.recipe == 0 || r.recipe == 25) glideOrHold(draw, harmony, b);
      break;
    case 7:
      if (r.recipe == 0 || r.recipe == 32) anticipateStab(draw, harmony, blocked, b);
      break;
    case 11:
      if (r.recipe == 0 || r.recipe == 16 || r.recipe == 34)
        sampleChop(draw, harmony, blocked, b);
      break;
    case 12:
      if (r.recipe == 0 || r.recipe == 35) mutedUpstroke(draw, harmony, blocked, b);
      break;
    case 14:
      if (r.recipe == 0 || r.recipe == 20 || r.recipe == 27)
        twoStep(draw, harmony, blocked, kit.voices[1], b);
      break;
  }
}
}  // namespace GroovePuterRhythm::rhythm_vocabulary
#endif  // GROOVEPUTER_GENERATION_MIGRATION_RHYTHM_VOCABULARY_H
