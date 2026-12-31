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
using namespace GeneratedPhraseSong;
using namespace GroovePuterRhythm;
using Status = TakeRerollStatus;
constexpr auto guard = [](auto&& fn) { fn(); };

static void audit(int mode, int recipe, int strategy, int depth, bool placed) {
  SceneStorageSdl storage;
  MiniAcid e(44100, &storage);
  assert(PatternPagingService::setProjectName("protection"));
  assert(PatternPagingService::clearProjectPages());
  e.init();
  e.setSongMode(false);
  auto& scene = e.sceneManager().currentScene();
  scene.activeSongSlot = 0;
  scene.songs[0] = Song{};
  scene.songs[1] = Song{};
  scene.feel.patternBars = 1;
  scene.genre = {};
  e.genreManager().setGenerativeMode(static_cast<GenerativeMode>(mode));
  e.genreManager().setRecipe(recipe);
  e.modeManager().setGenerationSeed(654321);
  scene.genre.generativeMode = mode;
  scene.genre.recipe = recipe;
  scene.genre.harmonicAuto = false;
  scene.genre.harmonicStrategy = strategy;
  scene.genre.rhythmSelectionMode = static_cast<uint8_t>(RhythmSelectionMode::Auto);
  scene.generatorParams.scaleRoot = 0;
  scene.generatorParams.scale = static_cast<ScaleType>(kScaleMinor);
  GroovePuterState::setGenerationLevel(static_cast<RealizationLevel>(depth));
  GroovePuterState::setGenerationLiveliness(GroovePuterState::GenerationLiveliness::Normal);
  GroovePuterMaterial::TakeRerollSession session{};
  printf("CHECK %d %d %d %d %d\n", mode, recipe, strategy, depth+1, placed);
  fflush(stdout);
  if (placed) {
    assert(GeneratedPhraseSong::generate(e,4,0,guard).status == LifecycleStatus::CommittedNow);
    assert(beginTakeReroll(e,session) == Status::Applied);
  } else {
    assert(beginTakeDraft(e,session,scene.genre,guard) == Status::Applied);
  }
  assert(session.recipe.genre.generativeMode == mode && session.recipe.genre.recipe == recipe);
  assert(session.recipe.genre.harmonicStrategy == strategy);
  int applied = 0, fixed = 0, unchanged = 0;
  for (int off = 0; off < 4; ++off) {
    session.onBars = 15 ^ (1 << off);
    for (unsigned open : {0u,0xfu,0xf0u,0xf00u,0x5a5u,0xa5au,0xfffu}) {
      const auto before = scene;
      const auto previous = session;
      const auto status = rerollOpenTakeCells(e,session,open,guard);
      std::printf("REQUEST %d %d %d %d %d %d %u %d\n",mode,recipe,strategy,depth+1,placed,off,open,int(status));
      if (!open) assert(status == Status::NoOpenCells);
      else if (status == Status::Applied) ++applied;
      else if (status == Status::DrumsFixed) { assert(open == 15); ++fixed; }
      else { assert(status == Status::NoVariation); ++unchanged; }
      const unsigned allowed = status == Status::Applied ? open & previous.enabledCells() : 0;
      assert(session.onBars == previous.onBars);
      if (status != Status::Applied) assert(session.sceneRevision == previous.sceneRevision);
      bool changed = false;
      for (int bar = 0; bar < 4; ++bar) {
        const int slot = previous.recipe.firstLocalSlot + bar;
        const int bank = slot / Bank<SynthPattern>::kPatterns;
        const int idx = slot % Bank<SynthPattern>::kPatterns;
        const auto check = [&](int lane, const auto& from, const auto& to) {
          const int cell = 4*lane + bar;
          const bool different = std::memcmp(&from, &to, sizeof from) != 0;
          if (!(allowed & (1u << cell))) {
            assert(!different);
            assert(previous.rerollOrdinal[cell] == session.rerollOrdinal[cell]);
          }
          // A draft may audition several candidates. Only a published change
          // consumes a draw, including when another lane in the bar changed.
          const uint32_t advance = session.rerollOrdinal[cell] - previous.rerollOrdinal[cell];
          assert(advance <= 20 && (advance != 0) == different);
          changed |= different;
        };
        if (placed && status == Status::Applied && (recipe == 38 || recipe == 39)) {
          using namespace GenreIdiom::genre_lab::cells;
          const auto bass = onsetMask(scene.synthABanks[bank].patterns[idx]);
          if (allowed & (1u << (4 + bar))) {
            if (recipe == 38) {
              const auto kick = kickMaskOf(scene.drumBanks[bank].patterns[idx]);
              assert(!(bass & 0x1010u));
              assert(!(kick & ~0x1010u & ~bass));
            } else {
              assert(bass & 1u);
            }
          }
          if (recipe == 38 && (allowed & (1u << (8 + bar)))) {
            const auto lead = onsetMask(scene.synthBBanks[bank].patterns[idx]);
            assert(!(bass & lead));
          }
        }
        check(0,before.drumBanks[bank].patterns[idx],scene.drumBanks[bank].patterns[idx]);
        check(1,before.synthABanks[bank].patterns[idx],scene.synthABanks[bank].patterns[idx]);
        check(2,before.synthBBanks[bank].patterns[idx],scene.synthBBanks[bank].patterns[idx]);
      }
      assert(changed == (status == Status::Applied));
    }
  }
  assert(applied > 0);
  // The two-build harness checks the candidate against the control requests.
  printf("KEEP %d %d %d %d %d %d %d %d\n", mode, recipe, strategy, depth+1, placed, applied, fixed, unchanged);
  if (placed) assert(cancelTakeReroll(e,session,guard) == GroovePuterUndo::UndoResult::Restored);
  else discardTakeDraft(e,session,guard);
}

int main() {
  const int variants[16][7] = {
    {0,6,7,25}, {0,29,43}, {0,28}, {0,26}, {0,4,24}, {0,5,10,11,30},
    {0,31,41}, {0,1,2,3,8,9,32}, {0,33,39}, {0,22}, {0,23}, {0,16,17,34,42},
    {0,35}, {0,36,38}, {0,18,19,20,21,27}, {0,12,13,14,15,37,40}
  };
  for (int mode = 0; mode < 16; ++mode)
    for (int i = 0; i < 7 && (!i || variants[mode][i]); ++i)
      for (int graph : {0,1}) for (int level : {1,2}) for (bool placed : {false,true})
        audit(mode,variants[mode][i],graph,level,placed);
}
