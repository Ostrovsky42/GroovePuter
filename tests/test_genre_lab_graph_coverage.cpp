#include "legacy_generation_fixture.h"
// Genre-lab GRAPH coverage: every generative mode has a harmonic style on BASE, its own
// genre-lab Corpus recipe and the Psytrance / Chicago Jack / LoFi House variants.
// Real engine, real MATERIAL G transaction (GeneratedPhraseSong::generate) with
// HARMONY=GRAPH, every device scale (0..6), several project seeds. A scale the style
// policy does not allow must read N/A (UnsupportedScale); every allowed one must
// commit a phrase with a stored graph harmonic state of the expected style.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "src/dsp/generated_melody.h"
#include "src/dsp/miniacid_engine.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/dsp/generated_phrase_song.h"
#include "src/generation/harmony/genre_harmonic_policy.h"
#include "src/generation/migration/genre_harmony_selection.h"
#include "src/state/generation_request_state.h"

SerialMock Serial;
SDMock SD;

namespace {

namespace R = GroovePuterRhythm;
namespace H = GroovePuterHarmony;
using GeneratedPhraseSong::LifecycleStatus;

constexpr float kSampleRate = 44100.0f;
const auto kGuard = [](auto&& body) { body(); };
constexpr uint32_t kSeeds[] = {1u, 0x9E3779B9u, 12345u, 0xC0FFEEu};
constexpr uint8_t kScaleCount = 7;  // MIN MAJ DOR PHR LYD MIX LOC
constexpr const char* kScaleName[kScaleCount] = {"MIN", "MAJ", "DOR", "PHR",
                                                 "LYD", "MIX", "LOC"};

int g_failures = 0;
#define CHECK(cond, ...)                                                    \
  do {                                                                      \
    if (!(cond)) {                                                          \
      std::fprintf(stderr, "CHECK FAILED %s:%d: %s: ", __FILE__, __LINE__, \
                   #cond);                                                  \
      std::fprintf(stderr, __VA_ARGS__);                                    \
      std::fprintf(stderr, "\n");                                           \
      ++g_failures;                                                         \
    }                                                                       \
  } while (0)

struct Case {
  GenerativeMode mode;
  GenreRecipeId recipe;
  H::HarmonicStyleId style;
};

// The approved mapping (docs/design/2026-12-09-genre-lab-graph-coverage.md).
constexpr Case kCases[] = {
    {GenerativeMode::Acid, 0, H::HarmonicStyleId::Acid},
    {GenerativeMode::Acid, kAcidCorpusRecipeId, H::HarmonicStyleId::Acid},
    {GenerativeMode::Acid, 6, H::HarmonicStyleId::Acid},  // Chicago Jack
    {GenerativeMode::Outrun, 0, H::HarmonicStyleId::Synthwave},
    {GenerativeMode::Outrun, kOutrunCorpusRecipeId, H::HarmonicStyleId::Synthwave},
    {GenerativeMode::Outrun, kOutrunCorpusPlusRecipeId, H::HarmonicStyleId::Synthwave},
    {GenerativeMode::Darksynth, 0, H::HarmonicStyleId::EBM},
    {GenerativeMode::Darksynth, kDarksynthCorpusRecipeId, H::HarmonicStyleId::EBM},
    {GenerativeMode::Electro, 0, H::HarmonicStyleId::Electro},
    {GenerativeMode::Electro, kElectroCorpusRecipeId, H::HarmonicStyleId::Electro},
    {GenerativeMode::Rave, 0, H::HarmonicStyleId::Jungle},
    {GenerativeMode::Rave, kRaveCorpusRecipeId, H::HarmonicStyleId::Jungle},
    {GenerativeMode::Rave, 4, H::HarmonicStyleId::Acid},  // Psytrance
    {GenerativeMode::Reggae, 0, H::HarmonicStyleId::DubTechno},
    {GenerativeMode::Reggae, kReggaeCorpusRecipeId, H::HarmonicStyleId::DubTechno},
    {GenerativeMode::TripHop, 0, H::HarmonicStyleId::Chillout},
    {GenerativeMode::TripHop, kTripHopCorpusRecipeId, H::HarmonicStyleId::Chillout},
    {GenerativeMode::TripHop, kTripHopCorpusPlusRecipeId, H::HarmonicStyleId::Chillout},
    {GenerativeMode::Broken, 0, H::HarmonicStyleId::UkGarage},
    {GenerativeMode::Broken, kBrokenCorpusRecipeId, H::HarmonicStyleId::UkGarage},
    {GenerativeMode::Chip, 0, H::HarmonicStyleId::Synthwave},
    {GenerativeMode::Chip, kChipCorpusRecipeId, H::HarmonicStyleId::Synthwave},
    {GenerativeMode::Chip, kChipCorpusPlusRecipeId, H::HarmonicStyleId::Synthwave},
    {GenerativeMode::House, 0, H::HarmonicStyleId::DeepHouse},
    {GenerativeMode::House, kHouseCorpusRecipeId, H::HarmonicStyleId::DeepHouse},
    {GenerativeMode::Techno, 0, H::HarmonicStyleId::DubTechno},
    {GenerativeMode::Techno, kTechnoCorpusRecipeId, H::HarmonicStyleId::DubTechno},
    {GenerativeMode::HipHop, 0, H::HarmonicStyleId::HipHop},
    {GenerativeMode::HipHop, kHipHopCorpusRecipeId, H::HarmonicStyleId::HipHop},
    {GenerativeMode::HipHop, kHipHopCorpusPlusRecipeId, H::HarmonicStyleId::HipHop},
    {GenerativeMode::FunkSoul, 0, H::HarmonicStyleId::Salsa},
    {GenerativeMode::FunkSoul, kFunkSoulCorpusRecipeId, H::HarmonicStyleId::Salsa},
    {GenerativeMode::UkGarage, 0, H::HarmonicStyleId::UkGarage},
    {GenerativeMode::UkGarage, kUkGarageCorpusRecipeId, H::HarmonicStyleId::UkGarage},
    {GenerativeMode::UkGarage, kUkGarageCorpusPlusRecipeId, H::HarmonicStyleId::UkGarage},
    {GenerativeMode::DrumAndBass, 0, H::HarmonicStyleId::DnB},
    {GenerativeMode::DrumAndBass, kDnbCorpusRecipeId, H::HarmonicStyleId::DnB},
    {GenerativeMode::LoFi, 0, H::HarmonicStyleId::LoFi},
    {GenerativeMode::LoFi, kLoFiCorpusRecipeId, H::HarmonicStyleId::LoFi},
    {GenerativeMode::LoFi, kLoFiCorpusPlusRecipeId, H::HarmonicStyleId::LoFi},
    {GenerativeMode::LoFi, kLoFiHouseRecipeId, H::HarmonicStyleId::DeepHouse},
};

void clearMaterial(Scene& scene) {
  scene.activeSongSlot = 0;
  scene.songs[0] = Song{};
  scene.songs[1] = Song{};
  for (int b = 0; b < kBankCount; ++b) {
    for (int i = 0; i < Bank<SynthPattern>::kPatterns; ++i) {
      scene.synthABanks[b].patterns[i] = SynthPattern{};
      scene.synthBBanks[b].patterns[i] = SynthPattern{};
      scene.drumBanks[b].patterns[i] = DrumPatternSet{};
    }
  }
  for (int v = 0; v < Scene::kMaterialVoices; ++v) {
    for (int slot = 0; slot < Scene::kMaterialSlotsPerVoice; ++slot) {
      scene.materialSlots[v][slot] = GroovePuterMaterial::MaterialSlotDescriptor{};
    }
  }
}

uint8_t chordChanges(const H::PreparedGraphHarmony& harmony) {
  uint8_t changes = 0;
  for (uint8_t i = 1; i < harmony.eventCount; ++i) {
    const auto& a = harmony.events[i - 1].state;
    const auto& b = harmony.events[i].state;
    if (a.rootPc != b.rootPc || a.qualityId != b.qualityId) ++changes;
  }
  return changes;
}

struct Totals {
  int phrases = 0;
  int notApplicable = 0;
  int failures = 0;
  int events = 0;
  int changes = 0;
};

void runCase(const Case& c, Totals& modeTotals) {
  const uint8_t mode = static_cast<uint8_t>(c.mode);
  char project[48];
  std::snprintf(project, sizeof project, "graph-cov-%u-%u", mode, c.recipe);
  if (!PatternPagingService::setProjectName(project)) {
    CHECK(false, "project %s", project);
    return;
  }
  SceneStorageSdl storage;
  MiniAcid engine{kSampleRate, &storage};
  engine.init();
  engine.setSongMode(false);
  engine.genreManager().setGenerativeMode(c.mode);
  engine.genreManager().setRecipe(c.recipe);
  engine.setBpm(120.0f);
  GroovePuterState::setGenerationLevel(R::RealizationLevel::P3Transformation);

  const H::GenreHarmonicPolicy* policy = H::policyFor(c.style);
  CHECK(policy != nullptr, "policy for style %u", static_cast<unsigned>(c.style));
  if (policy == nullptr) return;

  int caseChanges = 0, caseEvents = 0, casePhrases = 0, caseNa = 0, caseFail = 0;
  for (uint8_t scale = 0; scale < kScaleCount; ++scale) {
    for (uint32_t seed : kSeeds) {
      CHECK(PatternPagingService::clearProjectPages(), "clear pages");
      Scene& scene = engine.sceneManager().currentScene();
      clearMaterial(scene);
      scene.genre.generativeMode = mode;
      scene.genre.recipe = c.recipe;
      scene.genre.morphTarget = 0;
      scene.genre.morphAmount = 0;
      scene.genre.harmonicStrategy = 1;
      scene.genre.harmonicAuto = false;
      scene.genre.regenerateOnApply = false;
      scene.genre.applyTempoOnApply = false;
      scene.generatorParams.scale = static_cast<ScaleType>(scale);
      scene.generatorParams.scaleRoot = static_cast<int>(seed % 12u);
      engine.modeManager().setGenerationSeed(seed);

      H::HarmonicStyleId style{};
      CHECK(H::harmonicStyleFor(scene.genre, style) == H::HarmonyStatus::Ready &&
                style == c.style,
            "mode %u recipe %u: style %u expected %u", mode, c.recipe,
            static_cast<unsigned>(style), static_cast<unsigned>(c.style));

      const auto capability = R::resolveGenreHarmony(scene.genre, scale).graphCapability;
      const bool allowed = (policy->scaleMask & (1u << scale)) != 0;
      if (!allowed) {
        CHECK(capability == H::PhraseGraphRouteBuildStatus::UnsupportedScale,
              "mode %u recipe %u scale %s: N/A must be UnsupportedScale (got %d)",
              mode, c.recipe, kScaleName[scale], static_cast<int>(capability));
        ++caseNa;
        continue;
      }
      CHECK(capability == H::PhraseGraphRouteBuildStatus::Ready,
            "mode %u recipe %u scale %s: capability %d", mode, c.recipe,
            kScaleName[scale], static_cast<int>(capability));

      const auto result = GeneratedPhraseSong::generate(engine, 4, 0, kGuard);
      const bool committed = result.status == LifecycleStatus::CommittedNow;
      const bool graphFailure =
          result.p1r.executionStatus == R::PhraseExecutionStatus::GraphSourceFailure;
      CHECK(committed && !graphFailure,
            "mode %u recipe %u scale %s seed %08x: status=%d p1r=%d phrase=%d",
            mode, c.recipe, kScaleName[scale], seed, static_cast<int>(result.status),
            static_cast<int>(result.p1r.executionStatus),
            static_cast<int>(result.phrase.error));
      if (!committed || graphFailure) {
        ++caseFail;
        continue;
      }
      H::SongHarmonicState state{};
      const bool loaded = GeneratedPhraseSong::loadGraphSongHarmonicStateAt(
          engine, scene, 0, 0, scene.songs[0].length, state);
      CHECK(loaded, "mode %u recipe %u scale %s seed %08x: no graph harmonic state",
            mode, c.recipe, kScaleName[scale], seed);
      if (!loaded) {
        ++caseFail;
        continue;
      }
      CHECK(state.style == c.style, "mode %u recipe %u: stored style %u", mode,
            c.recipe, static_cast<unsigned>(state.style));
      CHECK(state.harmony.eventCount > 0, "mode %u recipe %u: empty route", mode,
            c.recipe);
      ++casePhrases;
      caseEvents += state.harmony.eventCount;
      caseChanges += chordChanges(state.harmony);
    }
  }
  std::printf("GRAPH mode=%-10s recipe=%-2u style=%-2u phrases=%-2d na=%-2d fail=%d "
              "events/phrase=%.1f changes/phrase=%.2f\n",
              GenreCatalog::generativeModeName(c.mode), c.recipe,
              static_cast<unsigned>(c.style), casePhrases, caseNa, caseFail,
              casePhrases ? static_cast<double>(caseEvents) / casePhrases : 0.0,
              casePhrases ? static_cast<double>(caseChanges) / casePhrases : 0.0);
  modeTotals.phrases += casePhrases;
  modeTotals.notApplicable += caseNa;
  modeTotals.failures += caseFail;
  modeTotals.events += caseEvents;
  modeTotals.changes += caseChanges;
}

// The motif recipes 40..43 on the product paths: an eight-bar TAKE gets the second half of the
// form (bar 5 is bar 1 turned upside down), a two-bar TAKE is phrase and cadence like a two-bar
// Melody, and an eight-bar Melody keeps the line inside its register. Which of the two lengths a
// genre takes in Song is its phrase profile, the same as for its Corpus recipe.
void motifForms() {
  struct Motif { GenerativeMode mode; GenreRecipeId recipe; int low, high, bars; };
  for (const Motif& m : {Motif{GenerativeMode::LoFi, kLoFiCorpusPlusRecipeId, 60, 79, 8},
                         Motif{GenerativeMode::TripHop, kTripHopCorpusPlusRecipeId, 55, 74, 8},
                         Motif{GenerativeMode::HipHop, kHipHopCorpusPlusRecipeId, 60, 77, 2},
                         Motif{GenerativeMode::Outrun, kOutrunCorpusPlusRecipeId, 64, 84, 2}}) {
    CHECK(PatternPagingService::setProjectName("motif-forms"), "project");
    SceneStorageSdl storage;
    MiniAcid engine{kSampleRate, &storage};
    engine.init();
    engine.setSongMode(false);
    engine.genreManager().setGenerativeMode(m.mode);
    engine.genreManager().setRecipe(m.recipe);
    GroovePuterState::setGenerationLevel(R::RealizationLevel::P1Canonical);
    for (const bool graph : {false, true}) {
      int takes = 0, changed = 0;
      for (uint32_t seed = 1; seed <= 40; ++seed) {
        {
          const int bars = m.bars;
          CHECK(PatternPagingService::clearProjectPages(), "clear pages");
          Scene& scene = engine.sceneManager().currentScene();
          clearMaterial(scene);
          scene.genre.generativeMode = static_cast<uint8_t>(m.mode);
          scene.genre.recipe = m.recipe;
          scene.genre.harmonicStrategy = graph ? 1 : 0;
          scene.genre.harmonicAuto = false;
          scene.generatorParams.scale = static_cast<ScaleType>(0);
          engine.modeManager().setGenerationSeed(seed * 2654435761u);
          const auto result = GeneratedPhraseSong::generate(engine, bars, 0, kGuard);
          if (result.status != LifecycleStatus::CommittedNow) continue;
          const auto lead = [&](int row) -> const SynthPattern& {
            const int local = scene.songs[0].positions[row].patterns[static_cast<int>(
                                  SongTrack::SynthB)] % kPatternsPerPage;
            return scene.synthBBanks[local / Bank<SynthPattern>::kPatterns]
                .patterns[local % Bank<SynthPattern>::kPatterns];
          };
          for (int row = 0; row < bars; ++row)
            for (const auto& step : lead(row).steps)
              CHECK(step.note < 0 || (step.note >= m.low && step.note <= m.high),
                    "recipe %u: TAKE note %d outside its register", m.recipe, step.note);
          ++takes;
          const int other = bars == 8 ? 4 : 1;
          for (int s = 0; s < 16; ++s)
            if (lead(0).steps[s].note != lead(other).steps[s].note) {
              ++changed;
              break;
            }
        }
      }
      std::printf("MOTIF recipe=%u %s: %d-bar takes=%d, second half differs in %d\n", m.recipe,
                  graph ? "GRAPH" : "LEGACY", m.bars, takes, changed);
      CHECK(takes == 40 && changed * 10 >= takes * 9, "recipe %u: second half repeats the first",
            m.recipe);
    }
    for (uint32_t press = 1; press <= 16; ++press) {
      PhraseRuntime::RuntimeSynthEventBuffer melody{};
      CHECK(GeneratedMelody::generate(engine, 1, 8, press, melody) ==
                GeneratedMelody::Status::Ready, "recipe %u: 8-bar Melody", m.recipe);
      for (uint16_t i = 0; i < melody.count; ++i)
        CHECK(melody.events[i].note >= m.low && melody.events[i].note <= m.high,
              "recipe %u: Melody note %d outside its register", m.recipe, melody.events[i].note);
    }
  }
}

}  // namespace

int main() {
  motifForms();
  {
    SceneManager scenes;
    auto& genre = scenes.currentScene().genre;
    genre.generativeMode = static_cast<uint8_t>(GenerativeMode::LoFi);
    genre.recipe = kLoFiCorpusPlusRecipeId;
    genre.morphTarget = kLoFiCorpusPlusRecipeId;
    const std::string saved = scenes.dumpCurrentScene();
    scenes.wipeToZero();
    CHECK(scenes.loadScene(saved) &&
              scenes.currentScene().genre.recipe == kLoFiCorpusPlusRecipeId &&
              scenes.currentScene().genre.morphTarget == kLoFiCorpusPlusRecipeId,
          "recipe 40 survives streaming scene load");
    scenes.wipeToZero();
    CHECK(scenes.loadSceneJson(saved) &&
              scenes.currentScene().genre.recipe == kLoFiCorpusPlusRecipeId &&
              scenes.currentScene().genre.morphTarget == kLoFiCorpusPlusRecipeId,
          "recipe 40 survives document scene load");
  }
  bool modeSeen[kGenerativeModeCount] = {};
  Totals all{};
  for (const Case& c : kCases) {
    modeSeen[static_cast<uint8_t>(c.mode)] = true;
    runCase(c, all);
  }
  for (int m = 0; m < kGenerativeModeCount; ++m) {
    CHECK(modeSeen[m], "mode %d has no GRAPH coverage case", m);
  }
  // Every allowed (mode, recipe, scale) case must have produced phrases.
  CHECK(all.phrases > 0 && all.failures == 0, "phrases=%d failures=%d", all.phrases,
        all.failures);
  std::printf("GRAPH coverage: cases=%zu phrases=%d na=%d failures=%d\n",
              sizeof(kCases) / sizeof(kCases[0]), all.phrases, all.notApplicable,
              all.failures);
  GroovePuterState::setGenerationLevel(R::RealizationLevel::P2Variation);
  if (g_failures != 0) {
    std::fprintf(stderr, "Genre-lab GRAPH coverage: %d FAILURES\n", g_failures);
    return 1;
  }
  std::puts("Genre-lab GRAPH coverage: PASS");
  return 0;
}
