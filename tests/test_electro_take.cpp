#include "legacy_generation_fixture.h"
#include <cassert>
#include <cstdio>
#include <cstring>

#include "src/dsp/miniacid_engine.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "src/dsp/generated_phrase_song.h"
#include "src/state/generation_shape_state.h"
#include "src/state/take_reroll_session.h"

SerialMock Serial;
SDMock SD;

namespace {
using namespace GeneratedPhraseSong;
using namespace GroovePuterRhythm;
using Status = TakeRerollStatus;
constexpr auto guard = [](auto&& fn) { fn(); };

void checkKeptLead(const GroovePuterMaterial::GeneratedPhraseRecipe& recipe,
                   int address, const DrumPatternSet& kit) {
  PreparedPhraseExecution execution{};
  PhraseExecutionScratch prep{};
  assert(preparePhraseExecution(recipe.genre, recipe.materialization,
      recipe.phraseGenerationIdentity, 4, prep, execution) == PhraseExecutionStatus::Ready);
  const auto draw = [&](SynthPattern lead, DraftVariation variation, const uint16_t* bass) {
    DrumPatternSet drums{};
    SynthPattern low{};
    const auto result = materializePreparedPhraseBar(execution, 0, address, drums, low,
        lead, nullptr, 1, &kit, bass, 0, variation);
    assert(result.status == StrongRhythmMigrationStatus::Applied);
    return low;
  };
  const auto dry = draw({}, DraftVariation::None, nullptr);
  const int dest = dry.steps[11].note >= 0 ? 11 : 13;
  assert(dry.steps[dest].note == 48 && dry.steps[12].note < 0);
  // The kept B may differ from the candidate lead. Protect the whole gate
  // of a held note, whether it covers the source or the destination.
  for (int held : {dest, 12}) {
    SynthPattern kept{};
    kept.steps[held-1].note = kept.steps[held].note = 72;
    kept.steps[held].slide = true;
    const auto wet = draw(kept, DraftVariation::None, nullptr);
    assert(wet.steps[held].note == (held == dest ? -1 : 36));
  }
  // A profile draw owns its own bass part, without Electro template edits.
  const uint16_t empty = 0;
  const auto reference = draw({}, DraftVariation::Profile, &empty);
  const auto profile = draw({}, DraftVariation::Profile, nullptr);
  assert(!std::memcmp(&reference, &profile, sizeof profile));
}

void checkTake(uint8_t recipe, bool graph, bool placed) {
  SceneStorageSdl storage;
  MiniAcid engine(44100, &storage);
  assert(PatternPagingService::setProjectName("electro-take"));
  assert(PatternPagingService::clearProjectPages());
  engine.init();
  engine.setSongMode(false);
  auto& scene = engine.sceneManager().currentScene();
  scene.activeSongSlot = 0;
  scene.songs[0] = scene.songs[1] = Song{};
  scene.feel.patternBars = 1;
  engine.genreManager().setGenerativeMode(GenerativeMode::Electro);
  engine.genreManager().setRecipe(recipe);
  engine.modeManager().setGenerationSeed(654321);
  scene.genre = {};
  scene.genre.generativeMode = static_cast<uint8_t>(GenerativeMode::Electro);
  scene.genre.recipe = recipe;
  scene.genre.harmonicAuto = false;
  scene.genre.harmonicStrategy = graph;
  scene.genre.rhythmSelectionMode = static_cast<uint8_t>(RhythmSelectionMode::Auto);
  scene.generatorParams.scaleRoot = 0;
  scene.generatorParams.scale = static_cast<ScaleType>(kScaleMinor);
  GroovePuterState::setGenerationLiveliness(GroovePuterState::GenerationLiveliness::Normal);
  GroovePuterState::setGenerationLevel(placed ? RealizationLevel::P2Variation
                                             : RealizationLevel::P3Transformation);
  GroovePuterMaterial::TakeRerollSession session{};
  if (placed) {
    assert(generate(engine, 4, 0, guard).status == LifecycleStatus::CommittedNow);
    assert(beginTakeReroll(engine, session) == Status::Applied);
  } else {
    assert(beginTakeDraft(engine, session, scene.genre, guard) == Status::Applied);
  }
  const int slot = session.recipe.firstLocalSlot;
  const int bank = slot / Bank<SynthPattern>::kPatterns;
  const int idx = slot % Bank<SynthPattern>::kPatterns;
  const auto& bass = scene.synthABanks[bank].patterns[idx];
  const auto& lead = scene.synthBBanks[bank].patterns[idx];
  const auto& drums = scene.drumBanks[bank].patterns[idx];
  if (placed) {
    // Override just the first bar of a P2 phrase and open only its bass cell.
    const auto keptLead = lead;
    const auto keptKit = drums;
    assert(bass.steps[12].note >= 0);
    session.bars[0].level = 3;
    assert(rerollOpenTakeCells(engine, session, 1u << 4, guard) == Status::Applied);
    assert(!std::memcmp(&keptKit, &drums, sizeof drums));
    assert(!std::memcmp(&keptLead, &lead, sizeof lead));
  } else if (!graph) {
    checkKeptLead(session.recipe,
        songPatternFromPageBankIndex(session.recipe.pageIndex, bank, idx), drums);
  }

  const int dest = bass.steps[11].note >= 0 ? 11 : 13;
  assert(bass.steps[12].note < 0);
  assert(bass.steps[dest].note >= bass.steps[0].note + 7);
  assert(!drums.voices[0].steps[dest].hit && lead.steps[dest].note < 0);
  if (placed) assert(cancelTakeReroll(engine, session, guard) == GroovePuterUndo::UndoResult::Restored);
  else discardTakeDraft(engine, session, guard);
}
}  // namespace

int main() {
  for (int recipe : {0, 26})
    for (bool graph : {false, true})
      for (bool placed : {false, true}) checkTake(recipe, graph, placed);
  std::puts("Electro TAKE draft and placed A-only overrides passed");
}
