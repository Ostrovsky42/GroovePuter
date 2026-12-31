#include "legacy_generation_fixture.h"
// Build with tools/gen_probe/build.sh tests/test_house_controls.cpp /tmp/test_house_controls.
// Run in an isolated working directory. The SDL paging service writes to the current directory.
#include <cassert>
#include <cstdio>
#include <cstring>
#include "src/state/generation_shape_state.h"
#include "src/dsp/miniacid_engine.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "src/dsp/generated_phrase_song.h"
#include "src/generation/migration/step_chord_builder.h"

SerialMock Serial;
SDMock SD;

namespace {
using namespace GeneratedPhraseSong;
using namespace GroovePuterRhythm;
using namespace GroovePuterState;
using Session = GroovePuterMaterial::TakeRerollSession;
constexpr auto guard = [](auto&& fn) { fn(); };
constexpr int width = Bank<SynthPattern>::kPatterns;

struct Result {
  SynthPattern a, b;
  uint32_t ordinalA, ordinalB;
  uint8_t leadVoicing;
  uint16_t attacks(int voice) const {
    return GenreIdiom::genre_lab::cells::onsetMask(voice ? b : a);
  }
};

struct Statistics {
  int attacks[3][3][2]{};
  int thinnerReply[3]{};
  int removedBass[3]{};
  int boundaryCount = 0;
  int calls = 0;
  int activeBars = 0;
  int contrast[3]{};
};

// Resolve the original harmony once, before any control changes. Following a
// different harmony in a later preview would invalidate the paired comparison.
void baseline(MiniAcid& engine, const Session& session, GenreIdiom::StepChords (&chords)[4],
              Statistics& stats) {
  const auto& r = session.recipe;
  const auto& scene = engine.sceneManager().currentScene();
  GroovePuterHarmony::PreparedGraphHarmony graph{};
  GroovePuterHarmony::PreparedPhraseGraphMetadata metadata{};
  PhraseExecutionStatus failure{};
  if (r.genre.harmonicStrategy) {
    assert(GeneratedPhraseP1R::prepareGraphRoute(engine, scene, r.genre, 4,
        r.materialization.generationAttemptOrdinal, nullptr, nullptr, nullptr, graph, metadata, failure));
  }
  auto* source = r.genre.harmonicStrategy ? &graph : nullptr;
  PreparedPhraseExecution execution{};
  PhraseExecutionScratch scratch{};
  assert(preparePhraseExecution(r.genre, r.materialization, r.phraseGenerationIdentity, 4,
      scratch, execution, source) == PhraseExecutionStatus::Ready);
  for (int bar = 0; bar < 4; ++bar) {
    const auto result = materializePreparedPhraseBar(execution, bar, bar, scratch.drums,
        scratch.synthA, scratch.synthB, source);
    assert(result.status == StrongRhythmMigrationStatus::Applied);
    const auto& clock = execution.harmonicClock.bars[bar];
    assert(step_chords::build(source, clock.eventRange.firstOrdinal, clock.harmonicRhythm,
        result.harmonicProgression, r.materialization.rootPitchClass,
        r.materialization.scaleTypeValue, chords[bar]));
    for (int s = 1; s < 16; ++s)
      stats.boundaryCount += chords[bar].steps[s-1].chordPcs != chords[bar].steps[s].chordPcs;
  }
}

void checkNotes(const SynthPattern& p, const GenreIdiom::StepChords& chords) {
  for (int s = 0; s < 16; ++s) {
    const auto& n = p.steps[s];
    if (n.note < 0) continue;
    assert(chords.steps[s].chordPcs & (1u << (n.note % 12)));
    if (n.slide && s && n.note == p.steps[s-1].note)
      assert(chords.steps[s-1].chordPcs == chords.steps[s].chordPcs);
  }
}

void checkTrial(int recipe, int graph, Statistics& stats) {
  SceneStorageSdl storage;
  MiniAcid engine(44100.0f, &storage);
  assert(PatternPagingService::setProjectName("house-controls"));
  assert(PatternPagingService::clearProjectPages());
  engine.init();
  engine.setSongMode(false);
  auto& scene = engine.sceneManager().currentScene();
  scene.activeSongSlot = 0;
  scene.songs[0] = scene.songs[1] = Song{};
  scene.feel.patternBars = 1;
  scene.genre = {};
  engine.genreManager().setGenerativeMode(GenerativeMode::House);
  engine.genreManager().setRecipe(recipe);
  engine.modeManager().setGenerationSeed(654321);
  scene.genre.generativeMode = static_cast<uint8_t>(GenerativeMode::House);
  scene.genre.recipe = recipe;
  scene.genre.harmonicAuto = false;
  scene.genre.harmonicStrategy = graph;
  scene.genre.rhythmSelectionMode = static_cast<uint8_t>(RhythmSelectionMode::Auto);
  scene.generatorParams.scaleRoot = 0;
  scene.generatorParams.scale = static_cast<ScaleType>(kScaleMinor);
  setGenerationLevel(RealizationLevel::P2Variation);
  setGenerationLiveliness(GenerationLiveliness::Normal);
  Session draft{};
  assert(beginTakeDraft(engine, draft, scene.genre, guard) == TakeRerollStatus::Applied);
  assert(draft.recipe.genre.recipe == recipe && draft.recipe.genre.harmonicStrategy == graph);
  GenreIdiom::StepChords chords[4]{};
  baseline(engine, draft, chords, stats);
  const auto original = scene;
  Result results[3][3][4]{};
  Result keptReturn[3][3]{};
  // Compare the very same draft and starting ordinals each time. All drums
  // stay KEEP. Test all four bars, each single bar, then all but bar 4 (OFF).
  // Repeat bar 3 with the original B1 under both global and local controls.
  constexpr int all = 4, offLast = 5, keptGlobal = 6, keptLocal = 7;
  for (int scope : {all, 0, 1, 2, 3, offLast, keptGlobal, keptLocal}) {
    for (int depth = 0; depth < 3; ++depth) for (int density = 0; density < 3; ++density) {
      auto session = draft;
      const bool kept = scope == keptGlobal || scope == keptLocal;
      const bool local = scope < 4 || scope == keptLocal;
      const int target = kept ? 2 : scope;
      const unsigned open = target < 4 ? (0x110u << target) : 0xff0u;
      if (scope == offLast) session.onBars = 7;
      const unsigned active = open & session.enabledCells();
      // B3 consults the opening, and B2/B4 fit their register between
      // the sounding neighbours. Compare single bars to ALL with the same
      // neighbours, including the opposite bar across a rest. The KEEP
      // trials still compare local and global controls on the original take.
      const auto& reference = results[depth][density];
      auto fromAll = [&](int bar) { return scope < 4 && bar != scope; };
      auto initialLead = [&](int bar) -> const SynthPattern& {
        const int slot = session.recipe.firstLocalSlot + bar;
        return fromAll(bar) ? reference[bar].b :
            original.synthBBanks[slot / width].patterns[slot % width];
      };
      for (int bar = 0; bar < 4; ++bar) {
        const int slot = session.recipe.firstLocalSlot + bar, b = slot / width, i = slot % width;
        scene.synthABanks[b].patterns[i] = original.synthABanks[b].patterns[i];
        scene.synthBBanks[b].patterns[i] = initialLead(bar);
        if (fromAll(bar)) session.bars[bar].leadVoicing = reference[bar].leadVoicing;
      }
      // Deliberately disagree with both global controls in the local case.
      setGenerationLevel(static_cast<RealizationLevel>(local ? (depth + 1) % 3 : depth));
      setGenerationLiveliness(static_cast<GenerationLiveliness>(local ? (density + 1) % 3 : density));
      if (local) {
        session.bars[target].level = depth + 1;
        session.bars[target].lively = density + 1;
      }
      assert(rerollOpenTakeCells(engine, session, open, guard) == TakeRerollStatus::Applied);
      ++stats.calls;
      for (int bar = 0; bar < 4; ++bar) {
        const int slot = session.recipe.firstLocalSlot + bar, b = slot / width, i = slot % width;
        const auto& drums = scene.drumBanks[b].patterns[i];
        const auto& a = scene.synthABanks[b].patterns[i];
        const auto& lead = scene.synthBBanks[b].patterns[i];
        assert(!std::memcmp(&drums, &original.drumBanks[b].patterns[i], sizeof drums));
        for (int lane = 0; lane < 3; ++lane) {
          const int cell = lane * 4 + bar;
          if (!(active & (1u << cell))) assert(draft.rerollOrdinal[cell] == session.rerollOrdinal[cell]);
        }
        if (!(active & (16u << bar))) {
          assert(!std::memcmp(&a, &original.synthABanks[b].patterns[i], sizeof a));
          assert(!std::memcmp(&lead, &initialLead(bar), sizeof lead));
          assert(session.bars[bar].leadVoicing ==
              (fromAll(bar) ? reference[bar].leadVoicing : draft.bars[bar].leadVoicing));
          continue;
        }
        ++stats.activeBars;
        checkNotes(a, chords[bar]);
        checkNotes(lead, chords[bar]);
        auto& ref = kept ? keptReturn[depth][density] : results[depth][density][bar];
        if (scope == all || scope == keptGlobal) {
          ref = {a, lead, session.rerollOrdinal[bar+4], session.rerollOrdinal[bar+8],
                 session.bars[bar].leadVoicing};
        } else {
          assert(!std::memcmp(&a, &ref.a, sizeof a) && !std::memcmp(&lead, &ref.b, sizeof lead));
          assert(ref.ordinalA == session.rerollOrdinal[bar+4]);
          assert(ref.ordinalB == session.rerollOrdinal[bar+8]);
          assert(ref.leadVoicing == session.bars[bar].leadVoicing);
        }
      }
    }
  }
  for (int d = 0; d < 3; ++d) {
    int totals[3][2]{};
    bool removed = false;
    for (int bar = 0; bar < 4; ++bar) {
      removed |= (results[d][1][bar].attacks(0) & ~results[d][2][bar].attacks(0)) != 0;
      for (int l = 0; l < 3; ++l) for (int v = 0; v < 2; ++v) {
        const int count = __builtin_popcount(results[d][l][bar].attacks(v));
        totals[l][v] += count;
        stats.attacks[d][l][v] += count;
      }
    }
    auto count = [&](int l) { return totals[l][0] + totals[l][1]; };
    assert(count(0) < count(1) && count(1) < count(2));
    stats.thinnerReply[d] += totals[2][1] < totals[1][1];
    stats.removedBass[d] += removed;
  }
  for (int l = 0; l < 3; ++l) {
    int moved = 0;
    for (int bar = 0; bar < 4; ++bar) for (int v = 0; v < 2; ++v)
      moved += __builtin_popcount(results[1][l][bar].attacks(v) ^ results[2][l][bar].attacks(v));
    stats.contrast[l] += moved >= 2;
  }
  discardTakeDraft(engine, draft, guard);
}
} // namespace

int main() {
  for (int recipe : {0, 22}) for (int graph : {0, 1}) {
    Statistics stats{};
    for (int trial = 0; trial < 16; ++trial) checkTrial(recipe, graph, stats);
    assert(stats.calls == 1152 && stats.activeBars == 1872 && stats.boundaryCount > 0);
    std::printf("House recipe=%d graph=%d calls=%d active-bars=%d chord-changes=%d\n",
                recipe, graph, stats.calls, stats.activeBars, stats.boundaryCount);
    for (int d = 0; d < 3; ++d) {
      std::printf("P%d A+B", d+1);
      for (int l = 0; l < 3; ++l)
        std::printf(" %d+%d", stats.attacks[d][l][0], stats.attacks[d][l][1]);
      std::printf(" thinner-B=%d lost-A-onsets=%d\n", stats.thinnerReply[d], stats.removedBass[d]);
      assert(stats.contrast[d] >= 12);
    }
    std::printf("P2/P3 contrasts %d %d %d of 16\n", stats.contrast[0], stats.contrast[1], stats.contrast[2]);
  }
  std::puts("House TAKE 3x3 controls: PASS");
}
