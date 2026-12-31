#include "legacy_generation_fixture.h"
// Exercise the final notes published by migration, after any graph projection.
// The range of the written score is independent from the internal oscillator.
#include <cassert>
#include <cstdio>
#include <cstring>

#include "src/dsp/miniacid_engine.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "src/dsp/generated_phrase_song.h"
#include "src/generation/migration/step_chord_builder.h"
#include "src/state/generation_request_state.h"
#include "src/state/take_reroll_session.h"

SerialMock Serial;
SDMock SD;

namespace {
using namespace GeneratedPhraseSong;
using namespace GroovePuterRhythm;
namespace H = GroovePuterHarmony;
const auto guard = [](auto&& run) { run(); };

struct Stats {
  unsigned phrases = 0, changes = 0, notes = 0, folded = 0, low = 0;
};

void exercise(int recipe, int root, int scale, int graph, int depth, Stats& stats) {
  assert(PatternPagingService::clearProjectPages());
  SceneStorageSdl storage;
  MiniAcid engine(44100, &storage);
  engine.init();
  engine.setSongMode(false);
  auto& scene = engine.sceneManager().currentScene();
  scene.activeSongSlot = 0;
  scene.songs[0] = Song{};
  scene.songs[1] = Song{};
  engine.genreManager().setGenerativeMode(GenerativeMode::House);
  engine.genreManager().setRecipe(recipe);
  engine.modeManager().setGenerationSeed(123456);
  scene.genre.harmonicAuto = false;
  scene.genre.harmonicStrategy = graph;
  scene.generatorParams.scale = static_cast<ScaleType>(scale);
  scene.generatorParams.scaleRoot = root;
  GroovePuterState::setGenerationLevel(static_cast<RealizationLevel>(depth));
  GroovePuterState::setGenerationLiveliness(GroovePuterState::GenerationLiveliness::Normal);
  assert(generate(engine, 4, 0, guard).status == LifecycleStatus::CommittedNow);
  GroovePuterMaterial::TakeRerollSession session{};
  assert(beginTakeReroll(engine, session) == TakeRerollStatus::Applied);
  const auto& rec = session.recipe;
  assert(rec.genre.generativeMode == 9 && rec.genre.recipe == recipe);
  assert(rec.genre.harmonicStrategy == graph);
  assert(rec.materialization.rootPitchClass == root && rec.materialization.scaleTypeValue == scale);
  H::SongHarmonicState state{};
  if (graph) {
    assert(loadGraphSongHarmonicStateAt(engine, scene, rec.songSlot, rec.songStart, 4, state));
    assert(state.harmony.eventCount > 0);
  }
  const auto* source = graph ? &state.harmony : nullptr;
  PreparedPhraseExecution execution{};
  PhraseExecutionScratch scratch{};
  assert(preparePhraseExecution(rec.genre, rec.materialization, rec.phraseGenerationIdentity, 4,
                                scratch, execution, source) == PhraseExecutionStatus::Ready);
  for (int bar = 0; bar < 4; ++bar) {
    const auto result = materializePreparedPhraseBar(execution, bar, bar, scratch.drums,
                                                     scratch.synthA, scratch.synthB, source);
    assert(result.status == StrongRhythmMigrationStatus::Applied);
    assert((result.harmonicAuthority == H::HarmonicAuthority::Graph) == bool(graph));
    const auto& clock = execution.harmonicClock.bars[bar];
    GenreIdiom::StepChords chords{};
    assert(step_chords::build(source, clock.eventRange.firstOrdinal, clock.harmonicRhythm,
                              result.harmonicProgression, root, scale, chords));
    const int slot = rec.firstLocalSlot + bar;
    constexpr int slots = Bank<SynthPattern>::kPatterns;
    const auto& b = scene.synthBBanks[slot / slots].patterns[slot % slots];
    for (int s = 0; s < SynthPattern::kSteps; ++s) {
      if (s && chords.steps[s].chordPcs != chords.steps[s - 1].chordPcs) ++stats.changes;
      const auto& note = b.steps[s];
      assert(note.note == scratch.synthB.steps[s].note);
      if (note.note < 0) continue;
      assert(note.note >= 53 && note.note <= 79);
      assert(chords.steps[s].chordPcs & (1u << (note.note % 12)));
      if (note.slide) {
        assert(s > 0 && note.note == b.steps[s - 1].note);
        continue;
      }
      ++stats.notes;
      stats.folded += MiniAcid::legacyLeadRegisterNote(note.note) != note.note;
      stats.low += note.note < 60;
    }
  }
  ++stats.phrases;
  assert(cancelTakeReroll(engine, session, guard) == GroovePuterUndo::UndoResult::Restored);
}
}  // namespace

int main() {
  static_assert(MiniAcid::legacyLeadRegisterNote(71) == 71 && MiniAcid::legacyLeadRegisterNote(72) == 60);
  assert(PatternPagingService::setProjectName("m3-house-register"));
  Stats stats[2]{};
  for (int graph : {0, 1}) {
    for (int recipe : {0, 22})
      for (int root = 0; root < 12; ++root)
        for (ScaleType scale : {MINOR, MAJOR, DORIAN})
          for (int depth : {1, 2}) exercise(recipe, root, scale, graph, depth, stats[graph]);
    const auto& t = stats[graph];
    std::printf("House %s: %u phrases, %u chord changes, %u attacks, %u below 60, %u folded\n",
                graph ? "GRAPH" : "LEGACY", t.phrases, t.changes, t.notes, t.low, t.folded);
    assert(t.phrases == 144 && t.notes && t.changes);
  }
  // A fixed sub-range above the bass should now be reachable from the actual
  // generators, including when a prepared graph supplies the chord sequence.
  assert(stats[0].low && stats[1].low);
}
