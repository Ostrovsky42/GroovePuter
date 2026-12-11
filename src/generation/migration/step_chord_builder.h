#ifndef GROOVEPUTER_GENERATION_MIGRATION_STEP_CHORD_BUILDER_H
#define GROOVEPUTER_GENERATION_MIGRATION_STEP_CHORD_BUILDER_H
// The chord of every step of one bar (GenreIdiom::StepChords), for idioms whose synths are
// written as chord functions (genre-lab "Corpus+"): from the Graph route when it is active,
// otherwise from the bar's progression events. Header-only, fixed-size output, no allocation.

#include <cstdint>
#include <initializer_list>

#include "../harmony/harmonic_source.h"
#include "../idiom/genre_idiom.h"
#include "../rhythm/rhythm_types.h"
#include "../roles/chord_progression.h"
#include "../roles/harmonic_rhythm.h"
#include "../tonal/scale_catalog.h"

namespace GroovePuterRhythm {
namespace step_chords {

// Index of the harmonic event sounding at `step` (`onsets` in the stepBit convention: step 0
// is bit 15): the number of event onsets up to and including `step`, minus one (the steps
// before the first onset belong to event 0).
inline uint8_t harmonicEventForStep(StepMask onsets, uint8_t eventCount, uint8_t step) {
  if (eventCount <= 1) return 0;
  uint8_t started = 0;
  for (uint8_t s = 0; s <= step && s < kStepsPerBar; ++s)
    if ((onsets & stepBit(s)) != 0) ++started;
  const uint8_t index = started == 0 ? 0 : static_cast<uint8_t>(started - 1);
  return index < eventCount ? index : static_cast<uint8_t>(eventCount - 1);
}

inline uint8_t pcOf(int value) { return static_cast<uint8_t>(((value % 12) + 12) % 12); }

// A chord from its root and pitch-class set; colours (second, fourth) come from the scale set.
inline GenreIdiom::StepChord stepChordFromSets(uint8_t rootPc, uint16_t chordPcs,
                                               uint16_t scalePcs) {
  auto has = [](uint16_t set, int pc) { return (set >> pcOf(pc) & 1u) != 0; };
  auto first = [&](uint16_t set, std::initializer_list<int> intervals, uint8_t fallback) {
    for (int interval : intervals)
      if (has(set, rootPc + interval)) return pcOf(rootPc + interval);
    return fallback;
  };
  GenreIdiom::StepChord chord{};
  chord.rootPc = rootPc;
  chord.chordPcs = chordPcs;
  chord.scalePcs = scalePcs;
  chord.fourthPc = first(scalePcs | chordPcs, {5, 6, 4}, pcOf(rootPc + 5));
  chord.thirdPc = first(chordPcs, {3, 4, 5, 2}, first(scalePcs, {3, 4}, pcOf(rootPc + 3)));
  chord.fifthPc = first(chordPcs, {7, 6, 8}, pcOf(rootPc + 7));
  chord.seventhPc = first(chordPcs, {10, 11, 9}, GenreIdiom::kNoPc);
  chord.ninthPc = first(chordPcs | scalePcs, {2, 1, 3}, pcOf(rootPc + 2));
  return chord;
}

// A progression event as the chord it declares: root = degree of the project scale plus its
// root offset, third / fifth / seventh from chordQualityIntervals(event.quality) over that root
// (the same tones PERFORM and Smart Play use). The scale only supplies the colours (ninth,
// fourth); a five-note or chromatic scale lends its parent major or minor scale. A quality
// without intervals falls back to the diatonic stack over the scale.
inline GenreIdiom::StepChord stepChordFromEvent(const HarmonicEvent& event, uint8_t tonicPc,
                                         ScaleTypeValue scale) {
  const int rootPc = pcOf(tonicPc + scaleDegreeToSemitone(scale, event.degree) +
                          event.rootOffsetSemitones);
  ScaleDefinitionView parent = scaleDefinitionFor(scale);
  if (parent.intervals == nullptr || parent.count != 7)
    parent = scaleDefinitionFor(scale == kScalePentatonicMajor ? kScaleMajor : kScaleMinor);
  uint16_t scalePcs = 0;
  int rootIndex = -1;
  for (uint8_t i = 0; i < parent.count; ++i) {
    const uint8_t pc = pcOf(tonicPc + parent.intervals[i]);
    scalePcs = static_cast<uint16_t>(scalePcs | (1u << pc));
    if (pc == rootPc) rootIndex = i;
  }
  uint16_t chordPcs = 0;
  uint8_t intervals[6]{};
  uint8_t count = 0;
  if (chordQualityIntervals(event.quality, intervals, 6, count) && count > 0) {
    for (uint8_t i = 0; i < count; ++i)
      chordPcs = static_cast<uint16_t>(chordPcs | (1u << pcOf(rootPc + intervals[i])));
  } else if (rootIndex >= 0) {
    for (int stack : {0, 2, 4, 6})
      chordPcs = static_cast<uint16_t>(
          chordPcs | (1u << pcOf(tonicPc + parent.intervals[(rootIndex + stack) % 7])));
  } else {
    for (int interval : {0, 4, 7})  // unknown quality on a borrowed root: its major triad
      chordPcs = static_cast<uint16_t>(chordPcs | (1u << pcOf(rootPc + interval)));
  }
  return stepChordFromSets(static_cast<uint8_t>(rootPc), chordPcs, scalePcs);
}

// The step chords of one bar. `graph` != nullptr: event `firstOrdinal + i` of the prepared
// graph for the i-th harmonic onset of the bar; otherwise the bar's legacy progression events.
inline bool build(const GroovePuterHarmony::PreparedGraphHarmony* graph, uint32_t firstOrdinal,
                  const HarmonicRhythmPlan& rhythm, const ChordProgressionPlan& progression,
                  uint8_t tonicPc, ScaleTypeValue scale, GenreIdiom::StepChords& out) {
  // Readers look at the steps only when `valid` is set. Assigning a StepChords{} temporary here
  // crashes the Xtensa GCC of the device build (gimple_add_tmp_var).
  out.valid = false;
  const uint8_t eventCount = graph != nullptr ? rhythm.eventCount : progression.eventCount;
  for (uint8_t step = 0; step < kStepsPerBar; ++step) {
    const uint8_t index = harmonicEventForStep(rhythm.onsets, eventCount, step);
    if (graph != nullptr) {
      const uint32_t ordinal = firstOrdinal + index;
      if (eventCount == 0 || ordinal >= graph->eventCount) return false;
      const auto& event = graph->events[ordinal];
      out.steps[step] = stepChordFromSets(static_cast<uint8_t>(event.state.rootPc % 12u),
                                          event.state.pitchMask, event.tonal.scaleMask);
    } else {
      const HarmonicEvent event = eventCount == 0 ? HarmonicEvent{} : progression.events[index];
      out.steps[step] = stepChordFromEvent(event, tonicPc, scale);
    }
  }
  out.valid = true;
  return true;
}

}  // namespace step_chords
}  // namespace GroovePuterRhythm

#endif  // GROOVEPUTER_GENERATION_MIGRATION_STEP_CHORD_BUILDER_H
