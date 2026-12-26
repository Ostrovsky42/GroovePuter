#pragma once

#include "../src/generation/idiom/genre_idiom.h"

namespace hook_test {

// The runtime extends a note through consecutive TIE (-2) steps, including
// the loop boundary. A rest breaks the chain. An all-TIE bar has no source.
inline int soundingPitch(const SynthPattern& pattern, int s) {
  for (int n = 0; n < SynthPattern::kSteps; ++n) {
    const int note = pattern.steps[s].note;
    if (note != -2) return note;
    s = (s + SynthPattern::kSteps - 1) % SynthPattern::kSteps;
  }
  return -1;
}
}  // namespace hook_test

namespace house_test {
using GenreIdiom::genre_lab::cells::onsetMask;
using hook_test::soundingPitch;

// These cases all have room for a reply unless the plan reserves the bar.
// Check every sounding step, including ties that an attack mask omits.
inline bool validLead(const GenreIdiom::Request& r, const SynthPattern& lead,
                      uint16_t bass, uint16_t silence = 0) {
  if (silence != 0xffffu && !onsetMask(lead)) return false;
  const auto tonic = GenreIdiom::genre_lab::cells::tonicChord(r);
  for (int s = 0; s < SynthPattern::kSteps; ++s) {
    const int note = soundingPitch(lead, s);
    if (note < 0) continue;
    if ((bass | silence) & (1u << s)) return false;
    const int low = r.realizationDepth && r.liveliness == 1 ? 53 : 60;
    if (note < low || note > 79) return false;
    const auto& chord = r.chords && r.chords->valid ? r.chords->steps[s] : tonic;
    if (!(chord.chordPcs & (1u << (note % 12)))) return false;
  }
  return true;
}

// Free NORMAL openings share at least one pitch. A new placement, pitch or
// duration develops the call. Velocity alone leaves the phrase unchanged.
inline bool developsCall(const SynthPattern& p2, const SynthPattern& p3) {
  const auto a = onsetMask(p2), b = onsetMask(p3);
  if (__builtin_popcount(a) < 2 || __builtin_popcount(b) < 2) return false;
  bool shared = false, changed = a != b;
  for (int i = 0; i < SynthPattern::kSteps; ++i) {
    if (soundingPitch(p2, i) != soundingPitch(p3, i)) changed = true;
    if (!(a & (1u << i))) continue;
    for (int j = 0; j < SynthPattern::kSteps; ++j) {
      if ((b & (1u << j)) && p2.steps[i].note == p3.steps[j].note) shared = true;
    }
  }
  return shared && changed;
}

// M2 specifically keeps the call, displaces the tail, and inserts a high
// point within nine semitones of both ends on a stationary chord.
inline bool isM2Lift(const SynthPattern& p2, const SynthPattern& p3, int recipe) {
  const auto a = onsetMask(p2), b = onsetMask(p3);
  if (__builtin_popcount(a) != 2 || __builtin_popcount(b) != 3) return false;
  const int call = __builtin_ctz(a), answer = 31 - __builtin_clz(a);
  const int middle = __builtin_ctz(b & (b - 1)), end = 31 - __builtin_clz(b);
  if (__builtin_ctz(b) != call || (a & b) != (1u << call)) return false;
  if (call >= 8 || answer < 8 || end < 8) return false;
  const int first = p2.steps[call].note, last = p2.steps[answer].note;
  if (p3.steps[call].note != first || p3.steps[end].note != last) return false;
  const int peak = p3.steps[middle].note;
  return (recipe == 0 ? first < last : first > last) &&
         peak > first && peak > last && peak - first <= 9 && peak - last <= 9;
}
}  // namespace house_test
