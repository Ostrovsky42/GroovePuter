#include "legacy_generation_fixture.h"
#include "src/state/generation_shape_state.h"
#include <cassert>
#include <cstdio>
#include <cstring>

#include "src/dsp/miniacid_engine.h"

#include "platform_sdl/scene_storage_sdl.h"
#include "src/dsp/generated_phrase_song.h"
#include "src/state/take_reroll_session.h"
#include "src/input/musical_event_queue.h"
#include <vector>

SerialMock Serial;
SDMock SD;

namespace {
constexpr auto kGuard = [](auto&& fn) { fn(); };
constexpr float kSampleRate = 44100.0f;

struct Fixture {
  SceneStorageSdl storage;
  MiniAcid engine{kSampleRate, &storage};
  Fixture() {
    assert(PatternPagingService::setProjectName("take-reroll"));
    assert(PatternPagingService::clearProjectPages());
    engine.init();
    engine.setSongMode(false);
    auto& scene = engine.sceneManager().currentScene();
    scene.genre.generativeMode = static_cast<uint8_t>(GenerativeMode::Techno);
    scene.genre.recipe = 0;
    scene.genre.harmonicAuto = false;
    scene.genre.harmonicStrategy = 0;
    scene.genre.rhythmSelectionMode = static_cast<uint8_t>(
        GroovePuterRhythm::RhythmSelectionMode::Manual);
    scene.genre.rhythmArchetypeId = 404;
    scene.activeSongSlot = 0;
    scene.songs[0] = Song{};
    scene.songs[1] = Song{};
    scene.feel.patternBars = 1;
    engine.genreManager().setGenerativeMode(GenerativeMode::Techno);
    engine.genreManager().setRecipe(0);
    GroovePuterState::setGenerationLevel(
        GroovePuterRhythm::RealizationLevel::P2Variation);
  }
};

using namespace GeneratedPhraseSong;

void assertRuntimeProjectionMatchesTake(
    MiniAcid& engine, const GroovePuterMaterial::GeneratedPhraseRecipe& recipe) {
  engine.setSongMode(true);
  for (uint8_t bar = 0; bar < recipe.bars; ++bar) {
    const int local = recipe.firstLocalSlot + bar;
    const int bank = local / Bank<SynthPattern>::kPatterns;
    const int index = local % Bank<SynthPattern>::kPatterns;
    engine.setSongPosition(recipe.songStart + bar);
    const auto& scene = engine.sceneManager().currentScene();
    for (int voice = 0; voice < 2; ++voice) {
      const SynthPattern& stored = voice == 0
          ? scene.synthABanks[bank].patterns[index]
          : scene.synthBBanks[bank].patterns[index];
      PhraseRuntime::RuntimePatternEventBuffer fresh{};
      assert(engine.preparePatternRuntimeEvents(voice, stored, fresh));
      const auto& published = engine.activePatternRuntimeEvents(voice);
      assert(published.count == fresh.count && published.onsetMask == fresh.onsetMask);
      assert(std::memcmp(published.events, fresh.events,
                         fresh.count * sizeof(fresh.events[0])) == 0);
    }
  }
  engine.setSongMode(false);
}

PhraseGenerator::PhraseBar rerollLaneExpected(
    MiniAcid& engine, const GroovePuterMaterial::TakeRerollSession& session,
    uint8_t bar, uint8_t lane) {
  GroovePuterRhythm::PreparedPhraseExecution execution{};
  GroovePuterRhythm::PhraseExecutionScratch prep{};
  assert(GroovePuterRhythm::preparePhraseExecution(
      session.recipe.genre, session.recipe.materialization,
      session.recipe.phraseGenerationIdentity, session.recipe.bars,
      prep, execution) == GroovePuterRhythm::PhraseExecutionStatus::Ready);
  const auto& scene = engine.sceneManager().currentScene();
  const int local = session.recipe.firstLocalSlot + bar;
  const int bank = local / Bank<SynthPattern>::kPatterns;
  const int index = local % Bank<SynthPattern>::kPatterns;
  PhraseGenerator::PhraseBar candidate{};
  assert(GeneratedPhraseP1R::prepareDestinationIndependentPitchSource(
      engine, execution, candidate));
  candidate.drums = scene.drumBanks[bank].patterns[index];
  candidate.synthA = scene.synthABanks[bank].patterns[index];
  candidate.synthB = scene.synthBBanks[bank].patterns[index];
  uint16_t bassMask = 0;
  for (uint8_t step = 0; step < SynthPattern::kSteps; ++step)
    if (candidate.synthA.steps[step].note >= 0)
      bassMask = static_cast<uint16_t>(bassMask | (1u << step));
  if (session.bars[bar].level) execution.materialization.level =
      static_cast<GroovePuterRhythm::RealizationLevel>(session.bars[bar].level - 1);
  PhraseGenerator::PhraseBar laneScratch = candidate;
  const auto result = GroovePuterRhythm::materializePreparedPhraseBar(
      execution, bar,
      static_cast<int16_t>(songPatternFromPageBankIndex(
          session.recipe.pageIndex, bank, index)),
      laneScratch.drums, laneScratch.synthA, laneScratch.synthB, nullptr,
      session.rerollOrdinal[lane * 4u + bar] + 1u,
      &candidate.drums, &bassMask, session.bars[bar].lively);
  assert(result.status == GroovePuterRhythm::StrongRhythmMigrationStatus::Applied);
  if (lane == 0) candidate.drums = laneScratch.drums;
  else if (lane == 1) candidate.synthA = laneScratch.synthA;
  else candidate.synthB = laneScratch.synthB;
  return candidate;
}
}

static void defaultPasteProbe() {
  SceneStorageSdl storage;
  MiniAcid engine(44100, &storage);
  assert(PatternPagingService::setProjectName("default-paste"));
  engine.init();
  auto& scene = engine.sceneManager().currentScene();
  scene.songs[0] = Song{};
  auto result = GeneratedPhraseSong::generate(engine, 4, 0, kGuard);
  assert(result.status == LifecycleStatus::CommittedNow);
  GroovePuterMaterial::TakeRerollSession grid{};
  auto status = beginTakeReroll(engine, grid);
  assert(status == TakeRerollStatus::Applied);
  const float bpm = engine.bpm();
  engine.setBpm(bpm + 1);
  assert(copyTakeCells(engine, grid, 0, 1));
  const auto drift = pasteTakeCells(engine, grid, 1, kGuard);
  assert(drift == TakeRerollStatus::Applied);
  engine.setBpm(bpm);
  for (int row : {1,2,0}) {
    assert(copyTakeCells(engine,grid,0,row));
    status = pasteTakeCells(engine,grid,1,kGuard);
    assert(status == TakeRerollStatus::Applied);
    assertRuntimeProjectionMatchesTake(engine, grid.recipe);
  }
  assert(cancelTakeReroll(engine,grid,kGuard) == GroovePuterUndo::UndoResult::Restored);
}

// Compare two realizations from the very same draft, including its ordinals.
// Changing only BAR2's recipe must reach the materializer on both routes.
static void compareBarRecipe() {
  Fixture f;
  auto& engine = f.engine;
  auto& scene = engine.sceneManager().currentScene();
  for (int graph : {0, 1}) {
    auto selected = scene.genre;
    selected.harmonicStrategy = graph;
    GroovePuterMaterial::TakeRerollSession draft{};
    assert(beginTakeDraft(engine, draft, selected, kGuard) == TakeRerollStatus::Applied);
    const int slot = draft.recipe.firstLocalSlot + 1;
    constexpr int n = Bank<SynthPattern>::kPatterns;
    auto& drums = scene.drumBanks[slot/n].patterns[slot%n];
    auto& bass = scene.synthABanks[slot/n].patterns[slot%n];
    auto& lead = scene.synthBBanks[slot/n].patterns[slot%n];
    const auto originalDrums = drums;
    const auto originalBass = bass;
    const auto originalLead = lead;
    auto run = [&](uint8_t recipe) {
      auto copy = draft;
      drums = originalDrums;
      bass = originalBass;
      lead = originalLead;
      copy.bars[1].recipe = recipe;
      const auto status = rerollOpenTakeCells(engine, copy, 0x222, kGuard);
      assert(status == TakeRerollStatus::Applied || status == TakeRerollStatus::NoVariation);
      assert(copy.recipe.genre.harmonicStrategy == graph);
      return GroovePuterMaterial::slotContentToken(scene, slot);
    };
    const auto base = run(0);
    const auto changed = run(kTechnoCorpusRecipeId + 1);
    assert(base != changed);
    assert(changed == run(kTechnoCorpusRecipeId + 1));
    discardTakeDraft(engine, draft, kGuard);
  }
}

static void chromaticBass() {
  Fixture f;
  auto& e = f.engine;
  auto& scene = e.sceneManager().currentScene();
  scene.genre = {};
  scene.genre.generativeMode = static_cast<uint8_t>(GenerativeMode::Acid);
  scene.generatorParams.scaleRoot = 0;
  scene.generatorParams.scale = static_cast<ScaleType>(GroovePuterRhythm::kScaleMinor);
  GroovePuterMaterial::TakeRerollSession draft{};
  assert(beginTakeDraft(e, draft, scene.genre, kGuard) == TakeRerollStatus::Applied);
  constexpr int n = Bank<SynthPattern>::kPatterns;
  const int slot = draft.recipe.firstLocalSlot;
  auto& bass = scene.synthABanks[slot/n].patterns[slot%n];
  bass = {};
  bass.steps[0].note = 40; // minor third + 1
  bass.steps[1].note = 45; // minor sixth + 1
  bass.steps[2].note = 46; // minor seventh
  bass.steps[3].note = 37;
  bass.steps[1].slide = true;
  for (auto scale : {GroovePuterRhythm::kScaleDorian, GroovePuterRhythm::kScaleMajor}) {
    bass.steps[1].note = 45;
    assert(transposeTakeDraft(e, draft, 0, scale, kGuard) == TakeRerollStatus::Applied);
    assert(bass.steps[0].note == (scale == GroovePuterRhythm::kScaleDorian ? 40 : 41));
    assert(bass.steps[1].note == 46 && bass.steps[1].slide);
    assert(bass.steps[2].note == (scale == GroovePuterRhythm::kScaleDorian ? 46 : 47));
    assert(bass.steps[3].note == 37 && bass.steps[4].note == -1);
    if (scale == GroovePuterRhythm::kScaleDorian)
      assert(transposeTakeDraft(e, draft, 0, GroovePuterRhythm::kScaleMinor, kGuard) == TakeRerollStatus::Applied);
  }
  discardTakeDraft(e, draft, kGuard);
}

static void overwritePlacement() {
  Fixture f;
  auto& e = f.engine;
  auto& scene = e.sceneManager().currentScene();
  auto& song = scene.songs[0];
  song.length = 10;
  song.positions[2].patterns[0] = 0;
  song.positions[3].patterns[0] = 0;
  song.positions[3].patterns[3] = 7;
  song.positions[3].dx = 16;
  song.positions[4].patterns[1] = 1;
  song.positions[4].patterns[2] = 0;
  song.positions[5].patterns[1] = 1;
  song.positions[6].dx = 7;
  song.setStepsOverride(0, 3, true);
  song.setStepsOverride(1, 4, true);
  scene.synthABanks[0].patterns[0].steps[0].note = 42;
  scene.synthBBanks[0].patterns[1].steps[1].note = 60;
  scene.drumBanks[0].patterns[0].voices[0].steps[3].hit = 1;
  const Scene original = scene;
  GroovePuterMaterial::TakeRerollSession draft{};
  using S = TakeRerollStatus;
  assert(beginTakeDraft(e, draft, scene.genre, kGuard) == S::Applied);
  const int first = draft.recipe.firstLocalSlot;
  draft.onBars = 5;
  assert(placeTakeDraft(e, draft, 0xfff, 127, kGuard, true) == S::RowRange);
  assert(placeTakeDraft(e, draft, 0xfff, 6, kGuard) == S::RowOccupied);
  assert(placeTakeDraft(e, draft, 0xfff, 3, kGuard) == S::RowOccupied);
  assert(!memcmp(&song, &original.songs[0], sizeof song));
  assert(placeTakeDraft(e, draft, 0xfff, 3, kGuard, true) == S::Applied);
  Song expected = original.songs[0];
  for (int row : {3, 4}) {
    const int slot = first + 2 * (row - 3);
    const int ref = songPatternFromPageBankIndex(e.currentPageIndex(),
        slot / Bank<SynthPattern>::kPatterns, slot % Bank<SynthPattern>::kPatterns);
    for (int t = 0; t < 3; ++t) expected.positions[row].patterns[t] = ref;
    expected.positions[row].patterns[3] = -1;
    expected.positions[row].dx = 0;
    for (int v = 0; v < 2; ++v) expected.setStepsOverride(v, row, false);
  }
  assert(!memcmp(&song, &expected, sizeof song));
  for (int slot : {0, 1}) {
    assert(!memcmp(&scene.synthABanks[0].patterns[slot], &original.synthABanks[0].patterns[slot], sizeof(SynthPattern)));
    assert(!memcmp(&scene.synthBBanks[0].patterns[slot], &original.synthBBanks[0].patterns[slot], sizeof(SynthPattern)));
    assert(!memcmp(&scene.drumBanks[0].patterns[slot], &original.drumBanks[0].patterns[slot], sizeof(DrumPatternSet)));
  }
  assert(undoLastGeneratedPhrase(e, kGuard) == GroovePuterUndo::UndoResult::Restored);
  assert(!memcmp(&song, &original.songs[0], sizeof song));
  for (int i = 0; i < 4; ++i) assert(SlotReuse::slotIsFree(scene, e.currentPageIndex(), first+i));
}

// A musician keeps the foundation and auditions three B parts before placing one.
static void houseKeepThreeReplies() {
  using S = TakeRerollStatus;
  for (const auto recipe : {kBaseRecipeId, kHouseCorpusRecipeId})
    for (const bool graph : {false, true}) {
      Fixture f;
      auto& e = f.engine;
      auto& scene = e.sceneManager().currentScene();
      e.genreManager().setGenerativeMode(GenerativeMode::House);
      e.genreManager().setRecipe(recipe);
      e.modeManager().setGenerationSeed(654321);
      scene.genre.rhythmSelectionMode = static_cast<uint8_t>(GroovePuterRhythm::RhythmSelectionMode::Auto);
      scene.genre.harmonicAuto = false;
      scene.genre.harmonicStrategy = graph;
      GroovePuterMaterial::TakeRerollSession draft{};
      assert(beginTakeDraft(e, draft, scene.genre, kGuard) == S::Applied);
      const Scene source = scene;
      const int first = draft.recipe.firstLocalSlot;
      constexpr int n = Bank<SynthPattern>::kPatterns;
      int8_t replies[4][64]{};
      for (int roll = 0; roll <= 3; ++roll) {
        if (roll) assert(rerollOpenTakeCells(e, draft, 0xf00, kGuard) == S::Applied);
        for (int bar = 0; bar < 4; ++bar) {
          const int b = (first + bar) / n, i = (first + bar) % n;
          assert(!memcmp(&source.drumBanks[b].patterns[i], &scene.drumBanks[b].patterns[i], sizeof(DrumPatternSet)));
          assert(!memcmp(&source.synthABanks[b].patterns[i], &scene.synthABanks[b].patterns[i], sizeof(SynthPattern)));
          for (int step = 0; step < 16; ++step)
            replies[roll][16*bar+step] = scene.synthBBanks[b].patterns[i].steps[step].note;
        }
        for (int prev = 0; prev < roll; ++prev) assert(memcmp(replies[prev], replies[roll], 64));
      }
      const Scene preview = scene;
      assert(placeTakeDraft(e, draft, 0xfff, 0, kGuard) == S::Applied);
      for (int i = first; i < first + 4; ++i)
        assert(GroovePuterMaterial::slotContentToken(preview, i) ==
               GroovePuterMaterial::slotContentToken(scene, i));
      assert(undoLastGeneratedPhrase(e, kGuard) == GroovePuterUndo::UndoResult::Restored);
    }
  std::puts("House TAKE: three replies, KEEP, placement and undo: PASS");
}

static void draftChecks() {
  Fixture f;
  auto& e = f.engine;
  auto& scene = e.sceneManager().currentScene();
  auto& project = scene.generatorParams;
  project.scaleRoot = 0;
  project.scale = static_cast<ScaleType>(GroovePuterRhythm::kScaleMinor);
  auto& song = scene.songs[0];
  song.length = 18;
  song.positions[2].patterns[3] = 3;
  song.positions[17].patterns[3] = 4;
  const Song original = song;
  GroovePuterMaterial::TakeRerollSession grid{};
  using S = TakeRerollStatus;
  assert(beginTakeDraft(e, grid, scene.genre, kGuard) == S::Applied);
  assert(!e.autoSaveSceneRecovery());
  assert(!e.tryManualPageSwitch(1));
  const int first = grid.recipe.firstLocalSlot;
  constexpr int n = Bank<SynthPattern>::kPatterns;
  auto& bass = scene.synthABanks[first/n].patterns[first%n];
  auto& drums = scene.drumBanks[first/n].patterns[first%n];
  const auto beat = drums;
  // Known degrees I, III, VII, including a degree not present in pentatonic.
  bass = {};
  bass.steps[0].note = 36;
  bass.steps[4].note = 39;
  bass.steps[8].note = 46;
  for (int slot = first; slot < first + 4; ++slot) {
    scene.synthABanks[slot/n].patterns[slot%n] = bass;
    scene.synthBBanks[slot/n].patterns[slot%n] = bass;
  }
  const auto originalDraft = scene;
  const auto prior = grid;
  int commits = 0;
  auto commit = [&](auto fn) { ++commits; fn(); };
  assert(transposeTakeDraft(e, grid, 2, GroovePuterRhythm::kScaleMinor, commit) == S::Applied);
  assert(bass.steps[0].note == 38 && bass.steps[4].note == 41 && bass.steps[8].note == 48);
  assert(transposeTakeDraft(e, grid, 2, GroovePuterRhythm::kScaleMajor, commit) == S::Applied);
  assert(commits == 2 && project.scaleRoot == 2);
  assert(!memcmp(prior.rerollOrdinal, grid.rerollOrdinal, sizeof grid.rerollOrdinal));
  assert(!memcmp(originalDraft.drumBanks, scene.drumBanks, sizeof scene.drumBanks));
  for (int bar = 0; bar < 4; ++bar) {
    const int slot = first + bar;
    e.setDraftPreview(first, 1u << bar);
    for (int v = 0; v < 2; ++v) {
      const auto& pattern = (v ? scene.synthBBanks : scene.synthABanks)[slot/n].patterns[slot%n];
      assert(pattern.steps[0].note == 38 && pattern.steps[4].note == 42 &&
             pattern.steps[8].note == 49);
      PhraseRuntime::RuntimePatternEventBuffer expected{};
      assert(e.preparePatternRuntimeEvents(v, pattern, expected));
      const auto& actual = e.activePatternRuntimeEvents(v);
      assert(expected.count == actual.count && expected.count);
      assert(!memcmp(expected.events, actual.events, expected.count * sizeof(expected.events[0])));
    }
  }
  assert(!memcmp(&beat, &drums, sizeof beat));
  const auto before = GroovePuterMaterial::slotContentToken(scene, first);
  auto& lastLead = scene.synthBBanks[(first+3)/n].patterns[(first+3)%n];
  lastLead.steps[1].note = 127;
  assert(transposeTakeDraft(e, grid, 3, GroovePuterRhythm::kScaleMajor, commit)
         == S::TransposeFailed);
  lastLead.steps[1].note = -1;
  assert(commits == 2 && project.scaleRoot == 2);
  auto pentatonic = grid.recipe.materialization;
  pentatonic.scaleTypeValue = GroovePuterRhythm::kScalePentatonicMinor;
  auto shortScale = bass;
  assert(TakeRerollDetail::transpose(shortScale, grid.recipe.materialization, pentatonic));
  assert(shortScale.steps[8].note == 48);
  assert(before == GroovePuterMaterial::slotContentToken(scene, first));
  e.setBpm(e.bpm() + 1);
  for (int lane : {1, 2, 0}) {
    assert(copyTakeCells(e, grid, 0, lane));
    assert(pasteTakeCells(e, grid, 1, kGuard) == S::Applied);
  }
  assert(before == GroovePuterMaterial::slotContentToken(scene, first+1));
  e.setDraftPreview(first, 2);
  PhraseRuntime::RuntimePatternEventBuffer fresh{};
  assert(e.preparePatternRuntimeEvents(0, bass, fresh));
  const auto& published = e.activePatternRuntimeEvents(0);
  assert(fresh.count && fresh.count == published.count);
  assert(!memcmp(fresh.events, published.events, fresh.count * sizeof(fresh.events[0])));
  grid.onBars = 13;
  assert(placeTakeDraft(e, grid, 0x110, 1, kGuard) == S::RowOccupied);
  assert(!memcmp(&original, &song, sizeof song));
  assert(placeTakeDraft(e, grid, 0x110, 125, kGuard) == S::Applied);
  assert(song.length == 128 && song.positions[17].patterns[3] == 4);
  assert(SlotReuse::slotIsFree(scene, e.currentPageIndex(), first+1));
  assert(undoLastGeneratedPhrase(e, kGuard) == GroovePuterUndo::UndoResult::Restored);
  assert(!memcmp(&original, &song, sizeof song));
  assert(project.scaleRoot == 0 && project.scale == static_cast<ScaleType>(GroovePuterRhythm::kScaleMinor));
  for (int i = 0; i < 4; ++i) assert(SlotReuse::slotIsFree(scene, e.currentPageIndex(), first+i));
  scene.genre.harmonicStrategy = 1;
  assert(beginTakeDraft(e, grid, scene.genre, kGuard) == S::Applied);
  assert(grid.recipe.genre.harmonicStrategy == 1);
  // An incompatible recipe from the same catalog must not silently change
  // the harmonic plan. Exercise a non-shared progression in the LoFi pool.
  auto localRecipe = grid.recipe;
  localRecipe.genre = {};
  localRecipe.genre.generativeMode = static_cast<uint8_t>(GenerativeMode::LoFi);
  GroovePuterMaterial::TakeBarSettings house{};
  house.recipe = kLoFiHouseRecipeId + 1;
  bool rejected = false;
  for (int ordinal = 0; ordinal < 16; ++ordinal) {
    localRecipe.phraseGenerationIdentity = GeneratedPhraseP1R::phraseIdentityForAttempt(ordinal);
    if (!TakeRerollDetail::compatibleRecipe(localRecipe, 1, house)) {
      rejected = true;
      break;
    }
  }
  assert(rejected);
  const auto genreBefore = scene.genre;
  const auto slotsBefore = scene;
  auto& bar2 = grid.bars[1];
  bar2.recipe = kHouseCorpusRecipeId + 1;
  assert(rerollOpenTakeCells(e, grid, 0x202, kGuard) == S::IncompatibleRecipe);
  bar2.recipe = kTechnoCorpusRecipeId + 1;
  bar2.level = 1;
  bar2.lively = 3;
  assert(TakeRerollDetail::compatibleRecipe(grid.recipe, 1, bar2));
  assert(rerollOpenTakeCells(e, grid, 0x202, kGuard) == S::Applied);
  assert(grid.recipe.genre.recipe == 0 && grid.recipe.genre.harmonicStrategy == 1);
  assert(!memcmp(&scene.genre, &genreBefore, sizeof genreBefore));
  for (int j = 0; j < 4; ++j) {
    const int slot = grid.recipe.firstLocalSlot + j;
    const int bank = slot / n, index = slot % n;
    assert(!memcmp(&slotsBefore.synthABanks[bank].patterns[index],
                   &scene.synthABanks[bank].patterns[index], sizeof(SynthPattern)));
    if (j == 1) continue;
    assert(!memcmp(&slotsBefore.synthBBanks[bank].patterns[index],
                   &scene.synthBBanks[bank].patterns[index], sizeof(SynthPattern)));
    assert(!memcmp(&slotsBefore.drumBanks[bank].patterns[index],
                   &scene.drumBanks[bank].patterns[index], sizeof(DrumPatternSet)));
  }
  assert(transposeTakeDraft(e, grid, 3, GroovePuterRhythm::kScaleMinor, kGuard) == S::Applied);
  assert(placeTakeDraft(e, grid, 0xfff, 5, kGuard) == S::Applied);
  GroovePuterHarmony::SongHarmonicState graph{};
  assert(loadGraphSongHarmonicStateAt(e, scene, 0, 5, 4, graph));
  assert(undoLastGeneratedPhrase(e, kGuard) == GroovePuterUndo::UndoResult::Restored);
  assert(beginTakeDraft(e, grid, scene.genre, kGuard) == S::Applied);
  assert(!grid.bars[1].recipe && !grid.bars[1].level && !grid.bars[1].lively);
  discardTakeDraft(e, grid, kGuard);
  assert(!memcmp(&original, &song, sizeof song));
  for (int i = 0; i < 4; ++i) assert(SlotReuse::slotIsFree(scene, e.currentPageIndex(), first+i));
}

static void pinnedDrums() {
  Fixture f;
  auto& e = f.engine;
  auto settings = e.sceneManager().currentScene().genre;
  GroovePuterMaterial::TakeRerollSession draft{};
  assert(beginTakeDraft(e, draft, settings, kGuard) == TakeRerollStatus::Applied);
  // A pinned canonical archetype with no additional hit masks.
  draft.bars[0].level = 1;
  bool fixed = false;
  auto roll = [&](uint16_t mask) {
    return rerollOpenTakeCells(e, draft, mask, kGuard, nullptr, &fixed);
  };
  (void)roll(1);
  assert(roll(1) == TakeRerollStatus::DrumsFixed && fixed);
  assert(roll(0x111) == TakeRerollStatus::Applied && fixed);
  draft.bars[0].recipe = kTechnoCorpusRecipeId + 1;
  for (int i = 0; i < 8; ++i)
    assert(roll(1) == TakeRerollStatus::Applied && !fixed);
  discardTakeDraft(e, draft, kGuard);
}

static void optionalGhosts() {
  Fixture f;
  auto& e = f.engine;
  GenreSettings settings{};
  settings.generativeMode = static_cast<uint8_t>(GenerativeMode::DrumAndBass);
  GroovePuterMaterial::TakeRerollSession draft{};
  assert(beginTakeDraft(e, draft, settings, kGuard) == TakeRerollStatus::Applied);
  const int slot = draft.recipe.firstLocalSlot;
  constexpr int n = Bank<SynthPattern>::kPatterns;
  const auto& kit = e.sceneManager().currentScene().drumBanks[slot/n].patterns[slot%n];
  const auto initial = kit;
  for (int roll = 0; roll < 8; ++roll) {
    assert(rerollOpenTakeCells(e, draft, 1, kGuard) == TakeRerollStatus::Applied);
    for (int v = 0; v < DrumPatternSet::kVoices; ++v)
      for (int step = 0; step < DrumPattern::kSteps; ++step) {
        const auto& original = initial.voices[v].steps[step];
        if (original.hit && original.probability == 100)
          assert(kit.voices[v].steps[step].hit);
      }
  }
  discardTakeDraft(e, draft, kGuard);
}

// Compare eight successive rolls, including the transition from the initial draft.
// Drum denominator is the union of occupied (voice,step) pairs, excluding silence.
static void draftVariety(bool automatic, unsigned houseSeed = 0) {
  struct Case { GenerativeMode mode; GenreRecipeId corpus; const char* name; };
  constexpr Case cases[] = {
    {GenerativeMode::Acid, kAcidCorpusRecipeId, "Acid"},
    {GenerativeMode::Techno, kTechnoCorpusRecipeId, "Techno"},
    {GenerativeMode::House, kHouseCorpusRecipeId, "House"},
    {GenerativeMode::LoFi, kLoFiCorpusRecipeId, "Lo-Fi"},
    {GenerativeMode::HipHop, kHipHopCorpusRecipeId, "Hip-Hop"},
    {GenerativeMode::Outrun, kOutrunCorpusRecipeId, "Synthwave"},
  };
  Fixture f;
  auto& e = f.engine;
  auto& scene = e.sceneManager().currentScene();
  GroovePuterState::setGenerationLiveliness(GroovePuterState::GenerationLiveliness::Normal);
  bool passed = true;
  for (const auto& sample : cases) for (auto id : {kBaseRecipeId, sample.corpus}) {
    if (houseSeed) {
      if (sample.mode != GenerativeMode::House) continue;
      e.modeManager().setGenerationSeed(houseSeed);
    }
    scene.genre = {};
    scene.genre.generativeMode = static_cast<uint8_t>(sample.mode);
    scene.genre.recipe = id;
    scene.genre.harmonicAuto = automatic;
    scene.genre.harmonicStrategy = 0;
    e.genreManager().setGenerativeMode(sample.mode);
    e.genreManager().setRecipe(id);
    GroovePuterMaterial::TakeRerollSession draft{};
    assert(beginTakeDraft(e, draft, scene.genre, kGuard) == TakeRerollStatus::Applied);
    double metrics[3][8]{};
    int8_t lines[2][8][64]{};
    for (int roll = 0; roll < 8; ++roll) {
      const Scene before = scene;
      const auto status = rerollOpenTakeCells(e, draft, 0xfff, kGuard);
      assert(status == TakeRerollStatus::Applied);
      int bass = 0, lead = 0, hits = 0, changes = 0;
      constexpr int n = Bank<SynthPattern>::kPatterns;
      for (int bar = 0; bar < 4; ++bar) {
        const int slot = draft.recipe.firstLocalSlot + bar, b = slot/n, i = slot%n;
        for (int s = 0; s < 16; ++s) {
          lines[0][roll][16*bar+s] = scene.synthABanks[b].patterns[i].steps[s].note;
          lines[1][roll][16*bar+s] = scene.synthBBanks[b].patterns[i].steps[s].note;
          bass += before.synthABanks[b].patterns[i].steps[s].note != scene.synthABanks[b].patterns[i].steps[s].note;
          lead += before.synthBBanks[b].patterns[i].steps[s].note != scene.synthBBanks[b].patterns[i].steps[s].note;
          for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
            const bool a = before.drumBanks[b].patterns[i].voices[v].steps[s].hit;
            const bool z = scene.drumBanks[b].patterns[i].voices[v].steps[s].hit;
            hits += a || z;
            changes += a != z;
          }
        }
      }
      metrics[0][roll] = 100.0*bass/64;
      metrics[1][roll] = 100.0*lead/64;
      metrics[2][roll] = hits ? 100.0*changes/hits : 0;
      passed &= bass >= 16 && lead >= 16 && hits && changes*100 >= 15*hits;
    }
    for (const auto& lane : lines)
      for (int i = 1; i < 8; ++i)
        for (int j = 0; j < i; ++j) assert(memcmp(lane[i], lane[j], 64));
    std::printf("DRAFT %s %-10s %2u", draft.recipe.genre.harmonicStrategy ? "GRAPH" : "LEGACY", sample.name, id);
    for (auto& scores : metrics) {
      std::sort(scores, scores+8);
      std::printf(" %5.1f/%5.1f", scores[0], (scores[3]+scores[4])/2);
    }
    std::puts("");
    std::fflush(stdout);
    discardTakeDraft(e, draft, kGuard);
  }
  assert(passed);
}


// A key change with an open draft keeps PLAY running. Playback is rendered on
// the real engine with a MIDI queue, so the NoteOff of a note sounding at the
// change is checked against its original pitch.
float readPlayPhase(void* context) {
  return static_cast<MiniAcid*>(context)->transportPhaseSteps();
}

struct PlayedNote {
  MusicalEventType type;
  uint8_t note;
  uint32_t block;
};

struct PlayHarness {
  static constexpr int kFrames = 512;
  static constexpr float kPlayRate = 44100.0f;
  MiniAcid& engine;
  MusicalEventQueue queue;
  std::vector<int16_t> buffer = std::vector<int16_t>(kFrames);
  std::vector<PlayedNote> seen;
  uint32_t block = 1;

  explicit PlayHarness(MiniAcid& e) : engine(e) {
    engine.setPatternEventQueue(&queue);
    queue.setPhaseReader(readPlayPhase, &engine);
  }
  void render(int blocks) {
    for (int i = 0; i < blocks; ++i, ++block) {
      queue.beginMidiRenderBlock(block, kFrames, engine.transportPhaseSteps(),
                                 engine.bpm(), kPlayRate, engine.isPlaying(),
                                 false, true);
      engine.generateAudioBuffer(buffer.data(), kFrames);
      queue.endMidiRenderBlock();
      ScheduledMusicalEvent e{};
      while (queue.tryPop(e)) {
        if (e.event.source != MusicalEventSource::PatternPlayer ||
            e.event.target != MusicalEventTarget::SynthA) continue;
        seen.push_back({e.event.type, e.event.note, block});
      }
    }
  }
  bool renderUntil(MusicalEventType type, uint8_t note, int maxBlocks) {
    for (int i = 0; i < maxBlocks; ++i) {
      const auto first = seen.size();
      render(1);
      for (auto j = first; j < seen.size(); ++j)
        if (seen[j].type == type && seen[j].note == note) return true;
    }
    return false;
  }
  int count(MusicalEventType type, uint8_t note, uint32_t afterBlock) const {
    int c = 0;
    for (const auto& n : seen)
      if (n.type == type && n.note == note && n.block > afterBlock) ++c;
    return c;
  }
  int countType(MusicalEventType type, uint32_t afterBlock) const {
    int c = 0;
    for (const auto& n : seen) if (n.type == type && n.block > afterBlock) ++c;
    return c;
  }
};

// Bass C3 on step 0 for all four bars of an open draft, both voices.
void setPlayableBass(MiniAcid& e, const GroovePuterMaterial::TakeRerollSession& draft,
                     uint8_t note) {
  auto& scene = e.sceneManager().currentScene();
  constexpr int n = Bank<SynthPattern>::kPatterns;
  for (int bar = 0; bar < 4; ++bar) {
    const int slot = draft.recipe.firstLocalSlot + bar;
    SynthPattern bass{};
    bass.steps[0].note = note;
    scene.synthABanks[slot/n].patterns[slot%n] = bass;
    scene.synthBBanks[slot/n].patterns[slot%n] = bass;
    assert(e.refreshPatternRuntimeEvents(0, slot/n, slot%n));
    assert(e.refreshPatternRuntimeEvents(1, slot/n, slot%n));
  }
}

static void keyChangeDuringPlay() {
  using S = TakeRerollStatus;
  Fixture f;
  auto& e = f.engine;
  auto& scene = e.sceneManager().currentScene();
  scene.generatorParams.scaleRoot = 0;
  scene.generatorParams.scale = static_cast<ScaleType>(GroovePuterRhythm::kScaleMinor);
  GroovePuterMaterial::TakeRerollSession draft{};
  assert(beginTakeDraft(e, draft, scene.genre, kGuard) == S::Applied);
  assert(draft.onBars == 15);
  constexpr int n = Bank<SynthPattern>::kPatterns;
  const int first = draft.recipe.firstLocalSlot;
  setPlayableBass(e, draft, 48);

  PlayHarness play(e);
  e.start();
  assert(play.renderUntil(MusicalEventType::NoteOn, 48, 200));
  // render() advances block to the NEXT block. Its events already belong
  // to the post-change window, even when the gate ends in that very block.
  const uint32_t lastRendered = play.block - 1;
  assert(play.count(MusicalEventType::NoteOn, 48, 0) == 1);
  assert(play.countType(MusicalEventType::NoteOff, 0) == 0);
  const float phaseBefore = e.transportPhaseSteps();

  // (1) Key change while PLAY with the C3 still sounding.
  assert(transposeTakeDraft(e, draft, 2, GroovePuterRhythm::kScaleMinor, kGuard) == S::Applied);
  assert(e.isPlaying());
  assert(e.transportPhaseSteps() >= phaseBefore);
  assert(scene.generatorParams.scaleRoot == 2);
  assert(scene.generatorParams.scale == static_cast<ScaleType>(GroovePuterRhythm::kScaleMinor));
  for (int bar = 0; bar < 4; ++bar) {
    const int slot = first + bar;
    assert(scene.synthABanks[slot/n].patterns[slot%n].steps[0].note == 50);
    assert(scene.synthBBanks[slot/n].patterns[slot%n].steps[0].note == 50);
  }
  // The projection helper switches to song mode, which ends PLAY; it runs
  // only after stop (step 5).

  // (2) The note that was sounding ends at its original pitch; the new key plays on.
  assert(play.renderUntil(MusicalEventType::NoteOff, 48, 200));
  assert(play.count(MusicalEventType::NoteOff, 48, lastRendered) == 1);
  assert(play.count(MusicalEventType::NoteOff, 50, lastRendered) == 0);
  assert(play.countType(MusicalEventType::AllNotesOff, lastRendered) == 0);
  assert(play.renderUntil(MusicalEventType::NoteOn, 50, 200));
  assert(e.isPlaying());

  // (3) A refused key change changes nothing, while still playing.
  for (int bar = 0; bar < 4; ++bar) {
    const int slot = first + bar;
    e.sceneManager().currentScene().synthABanks[slot/n].patterns[slot%n].steps[0].note = 127;
    assert(e.refreshPatternRuntimeEvents(0, slot/n, slot%n));
  }
  const Scene beforeRefusal = e.sceneManager().currentScene();
  const auto sessionBefore = draft;
  const float phaseRefusal = e.transportPhaseSteps();
  assert(transposeTakeDraft(e, draft, 4, GroovePuterRhythm::kScaleMinor, kGuard) ==
         S::TransposeFailed);
  assert(e.isPlaying());
  assert(e.transportPhaseSteps() >= phaseRefusal);
  assert(!memcmp(&beforeRefusal.synthABanks, &e.sceneManager().currentScene().synthABanks,
                 sizeof beforeRefusal.synthABanks));
  assert(!memcmp(&beforeRefusal.synthBBanks, &e.sceneManager().currentScene().synthBBanks,
                 sizeof beforeRefusal.synthBBanks));
  assert(e.sceneManager().currentScene().generatorParams.scaleRoot == 2);
  assert(!memcmp(&sessionBefore.recipe.materialization, &draft.recipe.materialization,
                 sizeof draft.recipe.materialization));
  assert(e.sceneManager().currentScene().generatorParams.scale ==
         static_cast<ScaleType>(GroovePuterRhythm::kScaleMinor));

  // (4) Every other draft edit still refuses while PLAY.
  const uint16_t mask = 1u;
  assert(rerollOpenTakeCells(e, draft, mask, kGuard) == S::TargetChanged);
  assert(e.isPlaying());

  // (5) The same key change while stopped gives the same result.
  e.stop();
  for (int bar = 0; bar < 4; ++bar) {
    const int slot = first + bar;
    e.sceneManager().currentScene().synthABanks[slot/n].patterns[slot%n].steps[0].note = 50;
    assert(e.refreshPatternRuntimeEvents(0, slot/n, slot%n));
  }
  assert(transposeTakeDraft(e, draft, 4, GroovePuterRhythm::kScaleMinor, kGuard) == S::Applied);
  assert(!e.isPlaying());
  assert(e.sceneManager().currentScene().generatorParams.scaleRoot == 4);
  for (int bar = 0; bar < 4; ++bar) {
    const int slot = first + bar;
    assert(e.sceneManager().currentScene().synthABanks[slot/n].patterns[slot%n].steps[0].note == 52);
  }
  assertRuntimeProjectionMatchesTake(e, draft.recipe);
  discardTakeDraft(e, draft, kGuard);
}

// Rolling B1 and B3 together must use the same opening as rolling B1,
// keeping the result and then rolling only B3. The old opening is a control.
static void checkDraftReturn() {
  using S = TakeRerollStatus;
  Fixture f;
  auto& e = f.engine;
  auto& scene = e.sceneManager().currentScene();
  scene.genre = {};
  scene.genre.harmonicAuto = false;
  e.genreManager().setGenerativeMode(GenerativeMode::House);
  e.genreManager().setRecipe(kBaseRecipeId);
  e.modeManager().setGenerationSeed(123456);
  GroovePuterState::setGenerationLiveliness(GroovePuterState::GenerationLiveliness::Normal);
  GroovePuterMaterial::TakeRerollSession draft{};
  assert(beginTakeDraft(e, draft, scene.genre, kGuard) == S::Applied);
  const int first = draft.recipe.firstLocalSlot;
  constexpr int n = Bank<SynthPattern>::kPatterns;
  auto& b1 = scene.synthBBanks[first / n].patterns[first % n];
  auto& b3 = scene.synthBBanks[(first + 2) / n].patterns[(first + 2) % n];
  bool openingMatters = false;
  for (int roll = 0; roll < 16; ++roll) {
    const auto initial1 = b1, initial3 = b3;
    auto together = draft;
    assert(rerollOpenTakeCells(e, together, 0x500, kGuard) == S::Applied);
    const auto chosen1 = b1, chosen3 = b3;
    for (int cell : {8, 10})
      assert(together.rerollOrdinal[cell] - draft.rerollOrdinal[cell] <= 20);
    b1 = initial1;
    b3 = initial3;
    auto control = draft;
    assert(rerollOpenTakeCells(e, control, 0x400, kGuard) == S::Applied);
    for (int s = 0; s < SynthPattern::kSteps; ++s)
      openingMatters |= b3.steps[s].note != chosen3.steps[s].note;
    b3 = initial3;
    assert(rerollOpenTakeCells(e, draft, 0x100, kGuard) == S::Applied);
    assert(rerollOpenTakeCells(e, draft, 0x400, kGuard) == S::Applied);
    assert(!memcmp(&chosen1, &b1, sizeof b1));
    assert(!memcmp(&chosen3, &b3, sizeof b3));
    assert(!memcmp(together.rerollOrdinal, draft.rerollOrdinal, sizeof draft.rerollOrdinal));
  }
  assert(openingMatters);
  discardTakeDraft(e, draft, kGuard);
}

static void checkLeadChoice() {
  using namespace TakeRerollDetail;
  auto make = [](int first, int second, int third, int offset = 0) {
    SynthPattern line{};
    for (auto& step : line.steps) step.note = -1;
    line.steps[1 + offset].note = first;
    line.steps[5 + offset].note = second;
    line.steps[10 + offset].note = third;
    return line;
  };
  const auto prior = make(60, 64, 62);
  const auto moved = make(60, 64, 62, 2);
  const auto higher = make(65, 69, 67);
  const auto answer = make(68, 65, 70);
  const auto kept = make(65, 62, 67, 2);
  const auto unrelated = make(67, 69, 65);
  auto score = [&](const SynthPattern& line, uint8_t bar, const SynthPattern& first) {
    PhraseGenerator::PhraseBar a{}, b{};
    a.synthB = prior;
    b.synthB = line;
    return leadContrast(leadFigure(prior), leadFigure(line), leadFigure(first),
                        bar, contrast(a, b, 2));
  };
  // A wholesale shift changes six grid positions. A fresh answer only changes three.
  assert(score(answer, 0, {}) > score(moved, 0, {}));
  assert(score(answer, 0, {}) > score(higher, 0, {}));
  // KEEP must not lock B3 to the same interval sequence on every G.
  assert(score(answer, 2, prior) > score(moved, 2, prior));
  assert(score(answer, 2, prior) > score(higher, 2, prior));
  assert(score(answer, 0, kept) == score(unrelated, 0, kept));
  assert(score(answer, 2, kept) > score(unrelated, 2, kept));
  assert(score(unrelated, 2, unrelated) > score(answer, 2, unrelated));
  auto pause = moved;
  pause.steps[8] = pause.steps[7];
  pause.steps[7] = SynthStep{};
  assert(score(pause, 0, {}) > score(moved, 0, {}));
  assert(!score({}, 0, {}));
  assert(!score(prior, 0, {}));
  auto repeated = make(60, 60, 64);
  repeated.steps[2].note = 60;
  repeated.steps[2].slide = true;
  repeated.steps[3].note = -2;
  const auto held = leadFigure(repeated);
  assert(held.count == 3);
  repeated.steps[2].slide = false;
  const auto retrigger = leadFigure(repeated);
  assert(retrigger.count == 4);
  // The pitch grid itself is identical. Removing the tie adds an attack.
  assert(leadContrast(held, retrigger, {}, 0, 0) > 0);
  assert(leadContrast(retrigger, held, {}, 0, 0) > 0);
  assert(!leadContrast(held, held, {}, 0, 0));
  const auto one = leadFigure(make(60, -1, -1));
  const auto fresh = leadFigure(make(64, -1, -1));
  const auto shifted = leadFigure(make(60, -1, -1, 3));
  assert(leadContrast(one, fresh, {}, 1, 6) > leadContrast(one, shifted, {}, 1, 12));
  assert(leadContrast(one, shifted, {}, 1, 12) > 0); // Fallback when no new pitch exists.
  assert(!leadContrast(one, {}, {}, 1, 6));
  assert(!leadContrast({}, {}, {}, 1, 0));
  std::puts("TAKE lead choice: movement, transposition, pause, actual return and silence passed");
}

int main(int argc, char** argv) {
  checkLeadChoice();
  if (argc == 2 && !std::strcmp(argv[1], "--house-matrix")) {
    for (unsigned seed = 1; seed <= 32; ++seed) {
      draftVariety(true, seed);
      draftVariety(false, seed);
    }
    std::puts("House TAKE: 32 seeds x 2 harmonies x 2 recipes x 8 rerolls: PASS");
    return 0;
  }
  defaultPasteProbe();
  Fixture f;
  const auto revisionBeforeTake = GroovePuterState::sceneRevisionSnapshot();
  const Scene beforeTake = f.engine.sceneManager().currentScene();
  const auto generated = GeneratedPhraseSong::generate(f.engine, 4, 0, kGuard);
  assert(generated.status == LifecycleStatus::CommittedNow);
  const Scene before = f.engine.sceneManager().currentScene();
  GroovePuterMaterial::TakeRerollSession session{};
  assert(beginTakeReroll(f.engine, session) == TakeRerollStatus::Applied);
  static_assert(sizeof(session) <= 128);
  // This exact P1R sample has no distinct drum realization; the engine must
  // report that fact instead of claiming a drum cell was applied.
  assert(rerollOpenTakeCells(f.engine, session, 1u, kGuard) ==
         TakeRerollStatus::NoVariation);
  const auto liveRevision = GroovePuterState::sceneRevisionSnapshot();
  assert(rerollOpenTakeCells(f.engine, session, 0, kGuard) ==
         TakeRerollStatus::NoOpenCells);
  const int savedFlavor = f.engine.modeManager().flavor();
  f.engine.modeManager().setFlavorLocal((savedFlavor + 1) % 5);
  assert(rerollOpenTakeCells(f.engine, session, 0x0200u, kGuard) ==
         TakeRerollStatus::ContextChanged);
  assert(GroovePuterUndo::undoOwner().hasUndo());
  assert(GroovePuterState::sceneRevisionSnapshot().currentRevision ==
         liveRevision.currentRevision);
  f.engine.modeManager().setFlavorLocal(savedFlavor);
  // A second Song acquiring one of the TAKE slots refuses before publication
  // and leaves the original Generation receipt usable.
  auto& refusalScene = f.engine.sceneManager().currentScene();
  const int sharedLocal = session.recipe.firstLocalSlot + 1;
  const int sharedGlobal = songPatternFromPageBankIndex(
      session.recipe.pageIndex,
      sharedLocal / Bank<SynthPattern>::kPatterns,
      sharedLocal % Bank<SynthPattern>::kPatterns);
  refusalScene.songs[1] = Song{};
  refusalScene.songs[1].length = 1;
  refusalScene.songs[1].positions[0].patterns[0] =
      static_cast<int16_t>(sharedGlobal);
  assert(rerollOpenTakeCells(f.engine, session, 1u << 9u, kGuard) ==
         TakeRerollStatus::SharedSlot);
  assert(GroovePuterUndo::undoOwner().hasUndo());
  refusalScene.songs[1] = Song{};
  GroovePuterRhythm::PreparedPhraseExecution prepared{};
  GroovePuterRhythm::PhraseExecutionScratch prepScratch{};
  assert(GroovePuterRhythm::preparePhraseExecution(
      session.recipe.genre, session.recipe.materialization,
      session.recipe.phraseGenerationIdentity, session.recipe.bars,
      prepScratch, prepared) == GroovePuterRhythm::PhraseExecutionStatus::Ready);
  // The frozen execution owns both the step harmony clock and bar function.
  // Rebuilding it from the TAKE recipe after each reroll must reproduce them.
  const auto harmonyBarTwo = prepared.harmonicClock.bars[1];
  const auto roleBarTwo = prepared.phrasePlan.bars[1];
  PhraseGenerator::PhraseBar implicitZero{}, explicitZero{};
  assert(GeneratedPhraseP1R::prepareDestinationIndependentPitchSource(
      f.engine, prepared, implicitZero));
  explicitZero = implicitZero;
  const int testSlot = session.recipe.firstLocalSlot + 1;
  const int testBank = testSlot / Bank<SynthPattern>::kPatterns;
  const int testIndex = testSlot % Bank<SynthPattern>::kPatterns;
  const auto physical = static_cast<int16_t>(songPatternFromPageBankIndex(
      session.recipe.pageIndex, testBank, testIndex));
  const Scene& generatedScene = f.engine.sceneManager().currentScene();
  const DrumPatternSet keptDrums = generatedScene.drumBanks[testBank].patterns[testIndex];
  const SynthPattern keptBass = generatedScene.synthABanks[testBank].patterns[testIndex];
  const SynthPattern keptLead = generatedScene.synthBBanks[testBank].patterns[testIndex];
  uint16_t keptBassMask = 0;
  for (uint8_t step = 0; step < SynthPattern::kSteps; ++step)
    if (keptBass.steps[step].note >= 0)
      keptBassMask = static_cast<uint16_t>(keptBassMask | (1u << step));
  int variety[3]{};
  DrumPatternSet previousDrums = keptDrums;
  SynthPattern previousBass = keptBass;
  SynthPattern previousLead = keptLead;
  SynthPattern bassOrdinalEight{};
  for (uint32_t ordinal = 1; ordinal <= 8; ++ordinal) {
    PhraseGenerator::PhraseBar candidate{};
    assert(GeneratedPhraseP1R::prepareDestinationIndependentPitchSource(
        f.engine, prepared, candidate));
    candidate.drums = keptDrums;
    candidate.synthA = keptBass;
    candidate.synthB = keptLead;
    auto measured = GroovePuterRhythm::materializePreparedPhraseBar(
        prepared, 1, physical, candidate.drums, candidate.synthA,
        candidate.synthB, nullptr, ordinal, &keptDrums, &keptBassMask);
    assert(measured.status == GroovePuterRhythm::StrongRhythmMigrationStatus::Applied);
    if (std::memcmp(&candidate.drums, &previousDrums, sizeof(keptDrums)) != 0)
      ++variety[0];
    if (std::memcmp(&candidate.synthA, &previousBass, sizeof(keptBass)) != 0)
      ++variety[1];
    if (std::memcmp(&candidate.synthB, &previousLead, sizeof(keptLead)) != 0)
      ++variety[2];
    previousDrums = candidate.drums;
    previousBass = candidate.synthA;
    previousLead = candidate.synthB;
    if (ordinal == 8) bassOrdinalEight = candidate.synthA;
  }
  std::printf("VARIETY mode=0 recipe=0 harmony=LEGACY level=P2 new/8 D=%d B=%d L=%d\n",
              variety[0], variety[1], variety[2]);
  unsigned shared = 0;
  for (uint8_t step = 0; step < SynthPattern::kSteps; ++step)
    if (bassOrdinalEight.steps[step].note >= 0 && keptLead.steps[step].note >= 0)
      ++shared;
  std::printf("COLLISION mode=0 recipe=0 harmony=LEGACY level=P2 LEAD-kept/BASS-rerolled shared=%u/16\n",
              shared);
  auto implicitResult = GroovePuterRhythm::materializePreparedPhraseBar(
      prepared, 1, physical, implicitZero.drums, implicitZero.synthA,
      implicitZero.synthB);
  auto explicitResult = GroovePuterRhythm::materializePreparedPhraseBar(
      prepared, 1, physical, explicitZero.drums, explicitZero.synthA,
      explicitZero.synthB, nullptr, 0);
  assert(implicitResult.status == GroovePuterRhythm::StrongRhythmMigrationStatus::Applied);
  assert(explicitResult.status == implicitResult.status);
  assert(std::memcmp(&implicitZero, &explicitZero, sizeof(implicitZero)) == 0);
  GroovePuterState::markSceneSaveSucceeded();
  const uint16_t leadBar2 = static_cast<uint16_t>(1u << (8u + 1u));
  const auto firstStatus = rerollOpenTakeCells(f.engine, session, leadBar2, kGuard);
  assert(firstStatus == TakeRerollStatus::Applied);
  const Scene once = f.engine.sceneManager().currentScene();
  assert(std::memcmp(&once.songs[0], &before.songs[0], sizeof(Song)) == 0);
  assert(once.feel.patternBars == before.feel.patternBars);
  assert(std::memcmp(once.materialSlots, before.materialSlots,
                     sizeof(before.materialSlots)) == 0);
  for (int bar = 0; bar < 4; ++bar) {
    const int slot = session.recipe.firstLocalSlot + bar;
    const int bank = slot / Bank<SynthPattern>::kPatterns;
    const int index = slot % Bank<SynthPattern>::kPatterns;
    assert(std::memcmp(&once.drumBanks[bank].patterns[index],
                       &before.drumBanks[bank].patterns[index],
                       sizeof(DrumPatternSet)) == 0);
    assert(std::memcmp(&once.synthABanks[bank].patterns[index],
                       &before.synthABanks[bank].patterns[index],
                       sizeof(SynthPattern)) == 0);
    if (bar != 1)
      assert(std::memcmp(&once.synthBBanks[bank].patterns[index],
                         &before.synthBBanks[bank].patterns[index],
                         sizeof(SynthPattern)) == 0);
    assert(std::memcmp(&once.materialSlots[0][slot],
                       &before.materialSlots[0][slot],
                       sizeof(before.materialSlots[0][slot])) == 0);
  }
  const int slot = session.recipe.firstLocalSlot + 1;
  const int bank = slot / Bank<SynthPattern>::kPatterns;
  const int index = slot % Bank<SynthPattern>::kPatterns;
  const SynthPattern first = once.synthBBanks[bank].patterns[index];
  assert(std::memcmp(&first, &before.synthBBanks[bank].patterns[index],
                     sizeof(first)) != 0);
  assert(rerollOpenTakeCells(f.engine, session, leadBar2, kGuard) ==
         TakeRerollStatus::Applied);
  GroovePuterRhythm::PreparedPhraseExecution afterRerollPlan{};
  GroovePuterRhythm::PhraseExecutionScratch afterRerollScratch{};
  assert(GroovePuterRhythm::preparePhraseExecution(
      session.recipe.genre, session.recipe.materialization,
      session.recipe.phraseGenerationIdentity, session.recipe.bars,
      afterRerollScratch, afterRerollPlan) ==
      GroovePuterRhythm::PhraseExecutionStatus::Ready);
  assert(std::memcmp(&harmonyBarTwo, &afterRerollPlan.harmonicClock.bars[1],
                     sizeof(harmonyBarTwo)) == 0);
  assert(std::memcmp(&roleBarTwo, &afterRerollPlan.phrasePlan.bars[1],
                     sizeof(roleBarTwo)) == 0);
  const auto& twice = f.engine.sceneManager().currentScene();
  assert(std::memcmp(&twice.synthBBanks[bank].patterns[index], &first,
                     sizeof(first)) != 0);
  assert(std::memcmp(&twice.synthBBanks[bank].patterns[index],
                     &before.synthBBanks[bank].patterns[index],
                     sizeof(first)) != 0);
  const Scene beforeRandomMask = twice;
  constexpr uint16_t randomMask = 0x0A95u;
  assert(rerollOpenTakeCells(f.engine, session, randomMask, kGuard) ==
         TakeRerollStatus::Applied);
  const Scene afterRandomMask = f.engine.sceneManager().currentScene();
  for (uint8_t cell = 0; cell < 12; ++cell) {
    if ((randomMask & (1u << cell)) != 0) continue;
    const int local = session.recipe.firstLocalSlot + cell % 4;
    const int b = local / Bank<SynthPattern>::kPatterns;
    const int i = local % Bank<SynthPattern>::kPatterns;
    if (cell / 4 == 0)
      assert(std::memcmp(&afterRandomMask.drumBanks[b].patterns[i],
                         &beforeRandomMask.drumBanks[b].patterns[i],
                         sizeof(DrumPatternSet)) == 0);
    else if (cell / 4 == 1)
      assert(std::memcmp(&afterRandomMask.synthABanks[b].patterns[i],
                         &beforeRandomMask.synthABanks[b].patterns[i],
                         sizeof(SynthPattern)) == 0);
    else
      assert(std::memcmp(&afterRandomMask.synthBBanks[b].patterns[i],
                         &beforeRandomMask.synthBBanks[b].patterns[i],
                         sizeof(SynthPattern)) == 0);
  }
  // Exercise the single original receipt after eight distinct engine calls.
  uint8_t appliedAfterRandom = 0;
  for (uint8_t call = 0; call < 5; ++call) {
    const auto status = rerollOpenTakeCells(f.engine, session, 0x0FFFu, kGuard);
    if (status == TakeRerollStatus::Applied) ++appliedAfterRandom;
    else assert(status == TakeRerollStatus::NoVariation);
  }
  assert(appliedAfterRandom > 0);
  assert(GroovePuterUndo::undoOwner().hasUndo());
  const auto takeRecipe = session.recipe;
  assert(cancelTakeReroll(f.engine, session, kGuard) ==
         GroovePuterUndo::UndoResult::Restored);
  assert(!session.active);
  const auto& undone = f.engine.sceneManager().currentScene();
  assert(std::memcmp(undone.songs, beforeTake.songs, sizeof(beforeTake.songs)) == 0);
  assert(undone.feel.patternBars == beforeTake.feel.patternBars);
  for (int bar = 0; bar < 4; ++bar) {
    const int local = takeRecipe.firstLocalSlot + bar;
    const int b = local / Bank<SynthPattern>::kPatterns;
    const int i = local % Bank<SynthPattern>::kPatterns;
    assert(std::memcmp(&undone.drumBanks[b].patterns[i],
                       &beforeTake.drumBanks[b].patterns[i], sizeof(DrumPatternSet)) == 0);
    assert(std::memcmp(&undone.synthABanks[b].patterns[i],
                       &beforeTake.synthABanks[b].patterns[i], sizeof(SynthPattern)) == 0);
    assert(std::memcmp(&undone.synthBBanks[b].patterns[i],
                       &beforeTake.synthBBanks[b].patterns[i], sizeof(SynthPattern)) == 0);
    for (int voice = 0; voice < Scene::kMaterialVoices; ++voice)
      assert(std::memcmp(&undone.materialSlots[voice][local],
                         &beforeTake.materialSlots[voice][local],
                         sizeof(beforeTake.materialSlots[voice][local])) == 0);
  }
  const auto undoRevision = GroovePuterState::sceneRevisionSnapshot();
  assert(undoRevision.currentRevision == revisionBeforeTake.currentRevision);
  assert(undoRevision.persistedRevision != undoRevision.currentRevision);
  assert(GroovePuterState::sceneDirty());
  finishTakeReroll(session);

  const auto legacyAllOpenTake = GeneratedPhraseSong::generate(f.engine, 4, 0, kGuard);
  assert(legacyAllOpenTake.status == LifecycleStatus::CommittedNow);
  GroovePuterMaterial::TakeRerollSession legacyAllOpen{};
  assert(beginTakeReroll(f.engine, legacyAllOpen) == TakeRerollStatus::Applied);
  std::printf("PhraseBar bytes=%zu\n", sizeof(PhraseGenerator::PhraseBar));
  assert(rerollOpenTakeCells(f.engine, legacyAllOpen, 0x0FFFu, kGuard) ==
         TakeRerollStatus::Applied);
  assertRuntimeProjectionMatchesTake(f.engine, legacyAllOpen.recipe);
  assert(rerollOpenTakeCells(f.engine, legacyAllOpen, 0x0FFFu, kGuard) ==
         TakeRerollStatus::Applied);
  assertRuntimeProjectionMatchesTake(f.engine, legacyAllOpen.recipe);
  static_assert(sizeof(GroovePuterMaterial::TakeClipboard) <= 3);
  const auto& pasted = f.engine.sceneManager().currentScene();
  const int firstSlot = legacyAllOpen.recipe.firstLocalSlot;
  const int destBank = (firstSlot + 1) / Bank<SynthPattern>::kPatterns;
  const int destIndex = (firstSlot + 1) % Bank<SynthPattern>::kPatterns;
  const auto& destA = pasted.synthABanks[destBank].patterns[destIndex];
  const auto& destB = pasted.synthBBanks[destBank].patterns[destIndex];
  const auto& destD = pasted.drumBanks[destBank].patterns[destIndex];
  const auto priorA = destA;
  const auto priorD = destD;
  auto snapshot = [&](int bar) {
    const int slot = firstSlot + bar;
    const int b = slot / Bank<SynthPattern>::kPatterns, i = slot % Bank<SynthPattern>::kPatterns;
    return PhraseGenerator::PhraseBar{pasted.synthABanks[b].patterns[i],
        pasted.synthBBanks[b].patterns[i], pasted.drumBanks[b].patterns[i]};
  };
  auto expected = snapshot(0);
  assert(copyTakeCells(f.engine, legacyAllOpen, 0, 3));
  const auto ordinal = legacyAllOpen.rerollOrdinal[9];
  assert(pasteTakeCells(f.engine, legacyAllOpen, 1, kGuard) == TakeRerollStatus::Applied);
  assert(!memcmp(&destB, &expected.synthB, sizeof destB));
  assert(!memcmp(&destA, &priorA, sizeof destA) && !memcmp(&destD, &priorD, sizeof destD));
  assert(ordinal == legacyAllOpen.rerollOrdinal[9]);
  assertRuntimeProjectionMatchesTake(f.engine, legacyAllOpen.recipe);
  expected = snapshot(2);
  assert(copyTakeCells(f.engine, legacyAllOpen, 2, 0));
  assert(pasteTakeCells(f.engine, legacyAllOpen, 1, kGuard) == TakeRerollStatus::Applied);
  assert(!memcmp(&destA, &expected.synthA, sizeof destA));
  assert(!memcmp(&destB, &expected.synthB, sizeof destB));
  assert(!memcmp(&destD, &expected.drums, sizeof destD));
  assertRuntimeProjectionMatchesTake(f.engine, legacyAllOpen.recipe);
  auto checkSave = [&](auto& grid) {
    auto& scene = f.engine.sceneManager().currentScene();
    auto& song = scene.songs[0];
    const int start = grid.recipe.firstLocalSlot;
    const Song original = song;
    grid.onBars = 0xA;
    assert(rerollOpenTakeCells(f.engine, grid, 0x111, kGuard) == TakeRerollStatus::NoOpenCells);
    song.length = 5;
    song.positions[4].patterns[3] = 3;
    assert(saveTakeGrid(f.engine, grid, 0x82, kGuard) == TakeRerollStatus::FollowingRows);
    assert(grid.active && song.positions[4].patterns[3] == 3);
    song.positions[4] = SongPosition{};
    song.positions[4].dx = 9;
    assert(saveTakeGrid(f.engine, grid, 0x82, kGuard) == TakeRerollStatus::FollowingRows);
    assert(grid.active && song.positions[4].dx == 9);
    song = original;
    song.positions[0].dx = 8;
    assert(saveTakeGrid(f.engine, grid, 0x82, kGuard) == TakeRerollStatus::FollowingRows);
    assert(grid.active && song.positions[0].dx == 8);
    song = original;
    assert(saveTakeGrid(f.engine, grid, 0x82, kGuard) == TakeRerollStatus::Applied);
    assert(!grid.active && song.length == 2);
    for (int bar = 0; bar < 4; ++bar) {
      int local = start + bar, b = local / Bank<SynthPattern>::kPatterns;
      int i = local % Bank<SynthPattern>::kPatterns;
      const SynthPattern empty{};
      const DrumPatternSet silent{};
      if (bar != 1) assert(!memcmp(&scene.drumBanks[b].patterns[i], &silent, sizeof silent));
      if (bar != 3) assert(!memcmp(&scene.synthABanks[b].patterns[i], &empty, sizeof empty));
      assert(!memcmp(&scene.synthBBanks[b].patterns[i], &empty, sizeof empty));
      if (bar % 2) assert(!memcmp(&song.positions[bar / 2], &original.positions[bar], sizeof(SongPosition)));
      else {
        assert(!f.engine.generatedLedgerForReuseModule().has(local));
        for (int v = 0; v < 2; ++v)
          assert(!memcmp(&scene.materialSlots[v][local], &beforeTake.materialSlots[v][local],
                         sizeof(scene.materialSlots[v][local])));
      }
    }
    f.engine.setSongMode(true);
    f.engine.setSongPosition(0);
    for (int v = 0; v < 2; ++v) assert(!f.engine.activePatternRuntimeEvents(v).count);
    f.engine.setSongMode(false);
    assert(undoLastGeneratedPhrase(f.engine, kGuard) == GroovePuterUndo::UndoResult::Restored);
    assert(!memcmp(&song, &beforeTake.songs[0], sizeof song));
    assert(!GroovePuterUndo::undoOwner().hasUndo());
  };
  checkSave(legacyAllOpen);

  auto& contextScene = f.engine.sceneManager().currentScene();
  contextScene.genre.generativeMode = static_cast<uint8_t>(GenerativeMode::UkGarage);
  contextScene.genre.recipe = 38;
  contextScene.genre.harmonicStrategy = static_cast<uint8_t>(
      GroovePuterHarmony::HarmonicStrategy::Legacy);
  contextScene.genre.harmonicAuto = false;
  f.engine.genreManager().setGenerativeMode(GenerativeMode::UkGarage);
  f.engine.genreManager().setRecipe(38);
  const auto keptKickTake = GeneratedPhraseSong::generate(f.engine, 4, 0, kGuard);
  assert(keptKickTake.status == LifecycleStatus::CommittedNow);
  GroovePuterMaterial::TakeRerollSession keptKickSession{};
  assert(beginTakeReroll(f.engine, keptKickSession) == TakeRerollStatus::Applied);
  const int contextLocal = keptKickSession.recipe.firstLocalSlot;
  const int contextBank = contextLocal / Bank<SynthPattern>::kPatterns;
  const int contextIndex = contextLocal % Bank<SynthPattern>::kPatterns;
  const DrumPatternSet drumsKeptForBass =
      contextScene.drumBanks[contextBank].patterns[contextIndex];
  keptKickSession.bars[0].level = 1;
  const Scene priorLevel = f.engine.sceneManager().currentScene();
  const auto expectedBass = rerollLaneExpected(f.engine, keptKickSession, 0, 1);
  assert(rerollOpenTakeCells(f.engine, keptKickSession, 1u << 4u, kGuard) ==
         TakeRerollStatus::Applied);
  const auto& bassResultScene = f.engine.sceneManager().currentScene();
  assert(std::memcmp(&bassResultScene.drumBanks[contextBank].patterns[contextIndex],
                     &drumsKeptForBass, sizeof(drumsKeptForBass)) == 0);
  assert(std::memcmp(&bassResultScene.synthABanks[contextBank].patterns[contextIndex],
                     &expectedBass.synthA, sizeof(expectedBass.synthA)) == 0);
  for (int bar = 1; bar < 4; ++bar) {
    const int slot = keptKickSession.recipe.firstLocalSlot + bar;
    assert(GroovePuterMaterial::slotContentToken(priorLevel, slot) ==
           GroovePuterMaterial::slotContentToken(contextScene, slot));
  }
  assert(cancelTakeReroll(f.engine, keptKickSession, kGuard) ==
         GroovePuterUndo::UndoResult::Restored);

  const auto keptBassTake = GeneratedPhraseSong::generate(f.engine, 4, 0, kGuard);
  assert(keptBassTake.status == LifecycleStatus::CommittedNow);
  GroovePuterMaterial::TakeRerollSession keptBassSession{};
  assert(beginTakeReroll(f.engine, keptBassSession) == TakeRerollStatus::Applied);
  const int bassLocal = keptBassSession.recipe.firstLocalSlot;
  const int bassBank = bassLocal / Bank<SynthPattern>::kPatterns;
  const int bassIndex = bassLocal % Bank<SynthPattern>::kPatterns;
  const SynthPattern bassKeptForLead =
      f.engine.sceneManager().currentScene().synthABanks[bassBank].patterns[bassIndex];
  assert(rerollOpenTakeCells(f.engine, keptBassSession, 1u << 8u, kGuard) ==
         TakeRerollStatus::Applied);
  assert(std::memcmp(
      &f.engine.sceneManager().currentScene().synthABanks[bassBank].patterns[bassIndex],
      &bassKeptForLead, sizeof(bassKeptForLead)) == 0);
  assert(cancelTakeReroll(f.engine, keptBassSession, kGuard) ==
         GroovePuterUndo::UndoResult::Restored);

  // Exercise GRAPH/AUTO harmonic persistence: a Synth lane edit advances the
  // participant's version and leaves the same stored chord route loadable.
  auto& graphScene = f.engine.sceneManager().currentScene();
  graphScene.genre.generativeMode = static_cast<uint8_t>(GenerativeMode::HipHop);
  graphScene.genre.recipe = 42;
  graphScene.genre.harmonicStrategy = static_cast<uint8_t>(
      GroovePuterHarmony::HarmonicStrategy::Graph);
  graphScene.genre.harmonicAuto = false;
  f.engine.genreManager().setGenerativeMode(GenerativeMode::HipHop);
  f.engine.genreManager().setRecipe(42);
  GroovePuterState::setGenerationLevel(
      GroovePuterRhythm::RealizationLevel::P3Transformation);
  const auto graphTake = GeneratedPhraseSong::generate(f.engine, 4, 0, kGuard);
  assert(graphTake.status == LifecycleStatus::CommittedNow);
  GroovePuterMaterial::TakeRerollSession graphSession{};
  assert(beginTakeReroll(f.engine, graphSession) == TakeRerollStatus::Applied);
  GroovePuterHarmony::SongHarmonicState graphBefore{};
  assert(loadGraphSongHarmonicStateAt(f.engine, graphScene,
      graphSession.recipe.songSlot, graphSession.recipe.songStart,
      graphSession.recipe.bars, graphBefore));
  const auto graphRerollStatus = rerollOpenTakeCells(
      f.engine, graphSession, 0x0FFFu, kGuard);
  std::fprintf(stderr, "GRAPH_REROLL status=%u\n",
               static_cast<unsigned>(graphRerollStatus));
  assert(graphRerollStatus == TakeRerollStatus::Applied);
  assert(rerollOpenTakeCells(f.engine, graphSession, 0x0FFFu, kGuard) ==
         TakeRerollStatus::Applied);
  assertRuntimeProjectionMatchesTake(f.engine, graphSession.recipe);
  GroovePuterHarmony::SongHarmonicState graphAfter{};
  GroovePuterHarmony::SongHarmonicParticipant graphParticipants[
      GroovePuterHarmony::kMaxSongHarmonyParticipants]{};
  uint8_t graphParticipantCount = 0;
  assert(f.engine.tryCaptureSongHarmonicParticipants(
      static_cast<uint8_t>(graphSession.recipe.songSlot),
      static_cast<uint8_t>(graphSession.recipe.songStart),
      graphSession.recipe.bars, graphParticipants,
      GroovePuterHarmony::kMaxSongHarmonyParticipants, graphParticipantCount));
  const auto rawGraphStatus = PatternPagingService::loadSongHarmonicState(
      static_cast<uint8_t>(graphSession.recipe.songSlot),
      static_cast<uint8_t>(graphSession.recipe.songStart), graphParticipants,
      graphParticipantCount, graphAfter);
  std::fprintf(stderr, "GRAPH_STORAGE status=%u participants=%u\n",
               static_cast<unsigned>(rawGraphStatus), graphParticipantCount);
  assert(loadGraphSongHarmonicStateAt(f.engine, graphScene,
      graphSession.recipe.songSlot, graphSession.recipe.songStart,
      graphSession.recipe.bars, graphAfter));
  assert(std::memcmp(&graphBefore.harmony, &graphAfter.harmony,
                     sizeof(graphBefore.harmony)) == 0);
  for (int target = 1; target < 4; ++target) {
    assert(copyTakeCells(f.engine, graphSession, 0, 2));
    assert(pasteTakeCells(f.engine, graphSession, target, kGuard) == TakeRerollStatus::Applied);
    assertRuntimeProjectionMatchesTake(f.engine, graphSession.recipe);
    assert(loadGraphSongHarmonicStateAt(f.engine, graphScene,
        graphSession.recipe.songSlot, graphSession.recipe.songStart, 4, graphAfter));
  }
  checkSave(graphSession);
  assert(PatternPagingService::loadSongHarmonicState(
      graphAfter.songSlot, graphAfter.startPosition, graphAfter.participants,
      graphAfter.participantCount, graphBefore) == SongHarmonicStorageStatus::NotFound);
  assert(!graphSession.active);
  GroovePuterHarmony::SongHarmonicState graphAfterUndo{};
  assert(PatternPagingService::loadSongHarmonicState(
      graphBefore.songSlot, graphBefore.startPosition, graphBefore.participants,
      graphBefore.participantCount, graphAfterUndo) ==
      SongHarmonicStorageStatus::NotFound);
  draftChecks();
  compareBarRecipe();
  draftVariety(true);
  draftVariety(false);
  chromaticBass();
  pinnedDrums();
  optionalGhosts();
  overwritePlacement();
  keyChangeDuringPlay();
  houseKeepThreeReplies();
  checkDraftReturn();
  std::puts("0.9.40 TAKE reroll core: PASS");
  return 0;
}
