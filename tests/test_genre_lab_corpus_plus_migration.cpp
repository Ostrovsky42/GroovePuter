// Genre-lab "Corpus+" (recipes 38..43) inside the rhythm migration: the step chords
// (step_chord_builder.h: harmonicEventForStep, stepChordFromEvent with the declared chord
// quality, the legacy and Graph builds) and what migrateStrongRhythmMaterial hands the idiom:
// the kick of the kept drums (DRUMS: KEEP), the kick of the drums a Melody keeps
// (idiomKickSource) and the bass a regenerated Synth B steps around (idiomBassMask).
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "src/generation/harmony/harmonic_quality.h"
#include "src/generation/harmony/harmonic_scale.h"
#include "src/generation/idiom/genre_idiom.h"
#include "src/generation/migration/step_chord_builder.h"
#include "src/generation/migration/strong_rhythm_migration.h"

using namespace GroovePuterRhythm;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
  if (!ok && failures < 30) std::printf("FAIL: %s\n", what);
  if (!ok) ++failures;
}

uint16_t onsets(const SynthPattern& p) { return GenreIdiom::genre_lab::cells::onsetMask(p); }

void eventIndex() {
  // No onsets or one event: event 0 everywhere.
  check(step_chords::harmonicEventForStep(0, 1, 9) == 0, "one event: event 0");
  // Onset masks use the rhythm convention (stepBit: step 0 is bit 15).
  const StepMask half = static_cast<StepMask>(stepBit(0) | stepBit(8));
  // Half-bar onsets 0 and 8: steps 0..7 event 0, 8..15 event 1.
  check(step_chords::harmonicEventForStep(half, 2, 7) == 0, "half bar: step 7 in event 0");
  check(step_chords::harmonicEventForStep(half, 2, 8) == 1, "half bar: step 8 in event 1");
  check(step_chords::harmonicEventForStep(half, 2, 15) == 1, "half bar: step 15 in event 1");
  // An onset not on step 0: the steps before it belong to event 0.
  const StepMask late = static_cast<StepMask>(stepBit(3) | stepBit(8));
  check(step_chords::harmonicEventForStep(late, 2, 2) == 0, "before the first onset: event 0");
  check(step_chords::harmonicEventForStep(late, 2, 8) == 1, "second onset: event 1");
  // More onsets than events: clamped to the last event.
  check(step_chords::harmonicEventForStep(
            static_cast<StepMask>(stepBit(0) | stepBit(4) | stepBit(8) | stepBit(12)), 2, 14) == 1, "clamped to the last event");
}

void declaredQuality() {
  // UK garage BorrowedLift: degree 3 of C Dorian (F) raised a semitone, Major7 -> F#maj7.
  HarmonicEvent lift{};
  lift.degree = 3;
  lift.quality = ChordQuality::Major7;
  lift.rootOffsetSemitones = 1;
  const auto fSharp = step_chords::stepChordFromEvent(lift, 0, kScaleDorian);
  check(fSharp.rootPc == 6, "BorrowedLift root F#");
  check(fSharp.thirdPc == 10, "F#maj7: major third A#");
  check(fSharp.fifthPc == 1, "F#maj7: fifth C#");
  check(fSharp.seventhPc == 5, "F#maj7: major seventh F (not the minor seventh E)");
  check(fSharp.chordPcs == ((1u << 6) | (1u << 10) | (1u << 1) | (1u << 5)), "F#maj7 tones");

  // Minor key, degree 4 (G) Dominant7 -> G7, not the diatonic Gm7.
  HarmonicEvent five{};
  five.degree = 4;
  five.quality = ChordQuality::Dominant7;
  const auto g7 = step_chords::stepChordFromEvent(five, 0, kScaleMinor);
  check(g7.rootPc == 7, "minor V root G");
  check(g7.thirdPc == 11, "G7: major third B (not B flat)");
  check(g7.seventhPc == 5, "G7: minor seventh F");

  // A triad has no seventh; Minor7 on the tonic of A minor.
  HarmonicEvent triad{};
  triad.degree = 0;
  triad.quality = ChordQuality::Triad;
  const auto cMajor = step_chords::stepChordFromEvent(triad, 0, kScaleMajor);
  check(cMajor.thirdPc == 4 && cMajor.fifthPc == 7, "C triad: E and G");
  check(cMajor.seventhPc == GenreIdiom::kNoPc, "a triad has no seventh");
  check(cMajor.ninthPc == 2, "the ninth comes from the scale");
  HarmonicEvent am7{};
  am7.quality = ChordQuality::Minor7;
  const auto a = step_chords::stepChordFromEvent(am7, 9, kScaleMinor);
  check(a.rootPc == 9 && a.thirdPc == 0 && a.seventhPc == 7, "Am7: C and G");
}

void buildLegacyAndGraph() {
  HarmonicRhythmPlan rhythm{};
  rhythm.onsets = static_cast<StepMask>(stepBit(0) | stepBit(8));
  rhythm.eventCount = 2;
  ChordProgressionPlan progression{};
  progression.eventCount = 2;
  progression.events[0].degree = 0;
  progression.events[0].quality = ChordQuality::Minor7;
  progression.events[1].degree = 3;
  progression.events[1].quality = ChordQuality::Major7;
  progression.events[1].rootOffsetSemitones = 1;
  GenreIdiom::StepChords out{};
  check(step_chords::build(nullptr, 0, rhythm, progression, 0, kScaleDorian, out), "legacy build");
  check(out.valid, "legacy build is valid");
  check(out.steps[0].rootPc == 0 && out.steps[7].rootPc == 0, "first half: C");
  check(out.steps[8].rootPc == 6 && out.steps[8].seventhPc == 5, "second half: F#maj7");

  GroovePuterHarmony::PreparedGraphHarmony graph{};
  graph.eventCount = 3;
  graph.events[1].state.rootPc = 2;  // D minor
  graph.events[1].state.pitchMask = (1u << 2) | (1u << 5) | (1u << 9);
  graph.events[1].tonal.scaleMask = 0x0AB5;  // C major
  graph.events[2].state.rootPc = 7;  // G7
  graph.events[2].state.pitchMask = (1u << 7) | (1u << 11) | (1u << 2) | (1u << 5);
  graph.events[2].tonal.scaleMask = 0x0AB5;
  check(step_chords::build(&graph, 1, rhythm, progression, 0, kScaleDorian, out), "graph build");
  check(out.steps[0].rootPc == 2 && out.steps[0].thirdPc == 5, "graph event 1: D minor");
  check(out.steps[0].seventhPc == GenreIdiom::kNoPc, "graph triad: no seventh");
  check(out.steps[9].rootPc == 7 && out.steps[9].thirdPc == 11 && out.steps[9].seventhPc == 5,
        "graph event 2: G7");
  check(!step_chords::build(&graph, 2, rhythm, progression, 0, kScaleDorian, out),
        "graph ordinal past the prepared events: no chords");
  check(!out.valid, "a failed build is not valid");
}

// HARMONY GRAPH re-pitches the finished bar (projectPatternToGraphHarmony): the bass to the
// chord tones, Synth B to the scale and the chord. Every tone the step chords can name must
// already be allowed there, so the projection changes no note of these recipes (and cannot
// fold a slide onto its own pitch).
void graphProjectionHasNothingToMove() {
  namespace H = GroovePuterHarmony;
  for (uint16_t q = 0; q < H::kBootstrapQualityCount; ++q) {
    const auto* quality = H::qualityDefinition(static_cast<H::QualityId>(q));
    for (uint16_t sc = 0; sc < H::kBootstrapScaleCount; ++sc) {
      const uint16_t scale = H::scaleDefinition(static_cast<H::ScaleId>(sc))->intervalMask;
      if (__builtin_popcount(scale) != 7) continue;  // GRAPH knows seven-note scales only
      for (uint8_t root = 0; root < 12; ++root) {
        const uint16_t chord = H::transposePitchSet(quality->intervalMask, root);
        const auto c = step_chords::stepChordFromSets(root, chord, scale);
        auto in = [](uint16_t set, uint8_t pc) { return (set >> pc & 1u) != 0; };
        check(in(chord, c.rootPc) && in(chord, c.thirdPc) && in(chord, c.fifthPc),
              "graph: root, third and fifth are chord tones");
        check(c.seventhPc == GenreIdiom::kNoPc || in(chord, c.seventhPc),
              "graph: the seventh is a chord tone");
        check(in(chord | scale, c.ninthPc) && in(chord | scale, c.fourthPc),
              "graph: ninth and fourth are in the scale or the chord");
      }
    }
  }
}

GenreSettings settingsFor(uint8_t mode, uint8_t recipe) {
  GenreSettings settings{};
  settings.generativeMode = mode;
  settings.recipe = recipe;
  settings.morphTarget = recipe;
  settings.morphAmount = 0;
  settings.harmonicStrategy = 0;  // LEGACY, pinned: this test calls the migration directly
  settings.harmonicAuto = false;
  return settings;
}

StrongRhythmMigrationContext contextFor(uint32_t press) {
  StrongRhythmMigrationContext context{};
  context.patternAddress = 7;
  context.level = RealizationLevel::P2Variation;
  context.tonalMaterializationEnabled = true;
  context.rootPitchClass = 0;
  context.scaleTypeValue = kScaleDorian;
  context.ideaPress = press;
  context.ideaPhraseBars = 4;
  context.phraseBarOrdinal = 0;
  return context;
}

DrumPatternSet drumsWithKick(uint16_t kick) {
  DrumPatternSet drums{};
  for (int s = 0; s < 16; ++s) {
    drums.voices[0].steps[s].hit = (kick >> s & 1u) != 0;
    drums.voices[0].steps[s].velocity = 100;
  }
  return drums;
}

void migrationHandsTheIdiomWhatIsKept() {
  int applied = 0;
  for (uint32_t press = 1; press <= 12; ++press) {
    // DRUMS: KEEP: no drums written, the bass locks to the kept kick.
    const uint16_t keptKick = (1u << 0) | (1u << 6) | (1u << 10);
    DrumPatternSet drums = drumsWithKick(keptKick);
    const DrumPatternSet before = drums;
    SynthPattern bass{}, lead{};
    const auto keep = migrateStrongRhythmSynths(settingsFor(13, 38), contextFor(press), drums,
                                                bass, lead);
    if (keep.status != StrongRhythmMigrationStatus::Applied) continue;
    ++applied;
    check((onsets(bass) & keptKick) == keptKick, "KEEP: a bass note on every kept kick");
    check(drums.voices[0].steps[6].hit == before.voices[0].steps[6].hit, "KEEP: drums kept");

    // Melody: the bar is rebuilt with drums, but the bass locks to the drums the slot keeps.
    const uint16_t slotKick = (1u << 0) | (1u << 3) | (1u << 10) | (1u << 14);
    const DrumPatternSet slotDrums = drumsWithKick(slotKick);
    auto melody = contextFor(press);
    melody.idiomKickSource = &slotDrums;
    DrumPatternSet rebuilt = drumsWithKick(1u);
    SynthPattern mBass{}, mLead{};
    const auto rebuiltBar = migrateStrongRhythmMaterial(settingsFor(13, 38), melody, rebuilt,
                                                        mBass, mLead);
    check(rebuiltBar.status == StrongRhythmMigrationStatus::Applied, "Melody bar applied");
    check((onsets(mBass) & slotKick) == slotKick, "Melody: the bass locks to the slot's kick");

    // Synth B alone: it steps around the bass that keeps playing.
    SynthPattern playingBass{};
    for (int s : {1, 2, 5, 9, 13}) playingBass.steps[s].note = 36;
    auto leadOnly = contextFor(press);
    const uint16_t playingMask = onsets(playingBass);
    leadOnly.idiomBassMask = &playingMask;
    DrumPatternSet leadDrums = drumsWithKick(keptKick);
    SynthPattern lBass{}, lLead{};
    const auto leadBar = migrateStrongRhythmSynths(settingsFor(13, 38), leadOnly, leadDrums, lBass,
                                                   lLead);
    check(leadBar.status == StrongRhythmMigrationStatus::Applied, "Synth B bar applied");
    check((onsets(lLead) & onsets(playingBass)) == 0,
          "Synth B alone: never on a step of the bass that keeps playing");

    // Chip 39: the kept kick family picks the bass cell; the bass starts on the chord root.
    DrumPatternSet chipDrums = drumsWithKick(0x1111);
    SynthPattern cBass{}, cLead{};
    auto chip = contextFor(press);
    chip.scaleTypeValue = kScaleMinor;
    const auto chipBar = migrateStrongRhythmSynths(settingsFor(8, 39), chip, chipDrums, cBass, cLead);
    check(chipBar.status == StrongRhythmMigrationStatus::Applied, "Chip 39 bar applied");
    check(cBass.steps[0].note >= 0, "Chip 39: a bass note on the downbeat");
  }
  check(applied == 12, "every UK garage 38 KEEP bar applied");
}

void nextBarApproach() {
  namespace H = GroovePuterHarmony;
  H::PreparedGraphHarmony graph{};
  graph.materialId = 1;
  graph.publicationGeneration = 1;
  graph.modelVersion = 1;
  graph.authority = H::HarmonicAuthority::Graph;
  graph.eventCount = 3;
  const auto scaleMask = H::scaleDefinition(kScaleMajor)->intervalMask;
  const uint8_t roots[] = {0, 5, 9};  // C and F this bar, A next bar
  for (uint8_t i = 0; i < graph.eventCount; ++i) {
    auto& event = graph.events[i];
    event.state.rootPc = roots[i];
    event.state.qualityId = H::kQualityMajor;
    event.state.pitchMask = H::transposePitchSet(
        H::qualityDefinition(H::kQualityMajor)->intervalMask, roots[i]);
    event.tonal.scaleId = event.tonal.homeScaleId = kScaleMajor;
    event.tonal.scaleMask = event.tonal.homeScaleMask = scaleMask;
  }
  H::HarmonicSourceView source{H::HarmonicStrategy::Graph, nullptr, &graph};
  HarmonicRhythmPlan rhythm{};
  rhythm.eventCount = 2;
  rhythm.onsets = stepBit(0) | stepBit(8);
  StrongRhythmPhraseExecutionOverride execution{};
  execution.harmonicRhythm = &rhythm;
  execution.harmonicSourceView = &source;
  auto settings = settingsFor(15, 40);
  settings.harmonicStrategy = 1;
  auto context = contextFor(2);  // B3
  context.scaleTypeValue = kScaleMajor;
  context.phraseExecutionOverride = &execution;
  DrumPatternSet drums{};
  SynthPattern bass{}, lead{};
  auto result = migrateStrongRhythmSynths(settings, context, drums, bass, lead);
  check(result.status == StrongRhythmMigrationStatus::Applied, "recipe 40 GRAPH bar applied");
  check(bass.steps[14].note % 12 == 7 && bass.steps[15].slide,
        "bass anticipates A with G, outside the current F chord");
  graph.eventCount = 2;
  result = migrateStrongRhythmSynths(settings, context, drums, bass, lead);
  check(result.status == StrongRhythmMigrationStatus::Applied, "recipe 40 final GRAPH bar applied");
  check(bass.steps[14].note % 12 == 0 && bass.steps[15].slide,
        "without a following event, bass uses the fifth of F");
}

}  // namespace

int main() {
  eventIndex();
  declaredQuality();
  buildLegacyAndGraph();
  graphProjectionHasNothingToMove();
  migrationHandsTheIdiomWhatIsKept();
  nextBarApproach();
  if (failures != 0) {
    std::printf("genre-lab Corpus+ migration: %d FAIL\n", failures);
    return 1;
  }
  std::printf("genre-lab Corpus+ migration: PASS\n");
  return 0;
}
