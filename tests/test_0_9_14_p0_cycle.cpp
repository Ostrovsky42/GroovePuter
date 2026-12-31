#include "legacy_generation_fixture.h"
// 0.9.14 P0 product path: DEVELOP + BREAK cycle for the kept generated phrase.
// Real engine, real GeneratedPhraseSong transaction, real Undo owner.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <set>
#include <vector>

#define private public
#include "src/dsp/miniacid_engine.h"
#undef private

#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/dsp/generated_phrase_song.h"
#include "src/generation/composition/phrase_evolution_admission.h"
#include "src/state/generation_request_state.h"
#include "src/ui/pages/phrase_page.h"
#include "src/ui/ui_common.h"

SerialMock Serial;
SDMock SD;

namespace {

class CycleGfx : public IGfx {
 public:
  std::vector<std::string> labels;
  void begin() override {}
  void clear(IGfxColor) override {}
  void drawPixel(int, int, IGfxColor) override {}
  void drawText(int, int, const char* value) override { labels.emplace_back(value ? value : ""); }
  void drawImage(int, int, const uint16_t*, int, int) override {}
  void drawRect(int, int, int, int, IGfxColor) override {}
  void drawCircle(int, int, int, IGfxColor) override {}
  void drawKnobFace(int, int, int, IGfxColor, IGfxColor) override {}
  void fillRect(int, int, int, int, IGfxColor) override {}
  void fillCircle(int, int, int, IGfxColor) override {}
  void drawLine(int32_t, int32_t, int32_t, int32_t, IGfxColor) override {}
  void setRotation(int) override {}
  void setTextColor(IGfxColor) override {}
  void setTextColor(uint16_t) override {}
  void setFont(GfxFont) override {}
  void startWrite() override {}
  void endWrite() override {}
  void flush() override {}
  int textWidth(const char* value) const override { return value ? std::strlen(value) : 0; }
  int fontHeight() const override { return 8; }
  int width() const override { return 240; }
  int height() const override { return 135; }
  bool shows(const char* phrase) const {
    for (const auto& label : labels) if (label.find(phrase) != std::string::npos) return true;
    return false;
  }
};

namespace R = GroovePuterRhythm;
using GeneratedPhraseSong::CycleStatus;
using GeneratedPhraseSong::LifecycleStatus;
using GeneratedPhraseP1R::canonicalBarHash;

constexpr float kSampleRate = 44100.0f;
const auto kGuard = [](auto&& body) { body(); };

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::fprintf(stderr, "CHECK FAILED %s:%d: %s\n", __FILE__, __LINE__,  \
                   #cond);                                                   \
      std::abort();                                                          \
    }                                                                        \
  } while (0)

struct Fixture {
  SceneStorageSdl storage;
  MiniAcid engine{kSampleRate, &storage};
  explicit Fixture(const char* project, R::RealizationLevel level,
                   bool graphHarmony = false) {
    CHECK(PatternPagingService::setProjectName(project));
    CHECK(PatternPagingService::clearProjectPages());
    engine.init();
    engine.setSongMode(false);
    Scene& scene = engine.sceneManager().currentScene();
    scene.genre.generativeMode = static_cast<uint8_t>(
        graphHarmony ? GenerativeMode::Broken : GenerativeMode::Techno);
    scene.genre.recipe = graphHarmony ? 2 : 0;
    scene.genre.harmonicStrategy = graphHarmony ? 1 : 0;
    // The fixture chooses the strategy explicitly. A new scene starts on HARMONY
    // AUTO, which would override harmonicStrategy (AUTO resolves to GRAPH for
    // every genre on the default scene), so AUTO is switched off here.
    scene.genre.harmonicAuto = false;
    scene.genre.morphTarget = 0;
    scene.genre.morphAmount = 0;
    scene.genre.regenerateOnApply = false;
    scene.genre.applyTempoOnApply = false;
    scene.genre.rhythmSelectionMode = static_cast<uint8_t>(
        graphHarmony ? R::RhythmSelectionMode::Auto
                     : R::RhythmSelectionMode::Manual);
    scene.genre.rhythmArchetypeId = graphHarmony ? 0 : 404;
    scene.activeSongSlot = 0;
    scene.songs[0] = Song{};
    scene.songs[1] = Song{};
    scene.feel.patternBars = 1;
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
    engine.genreManager().setGenerativeMode(
        graphHarmony ? GenerativeMode::Broken : GenerativeMode::Techno);
    engine.genreManager().setRecipe(graphHarmony ? 2 : 0);
    engine.setBpm(120.0f);
    GroovePuterState::setGenerationLevel(level);
  }
  ~Fixture() {
    GroovePuterState::setGenerationLevel(R::RealizationLevel::P2Variation);
  }
  Scene& scene() { return engine.sceneManager().currentScene(); }
  bool generateKept() {
    const auto result = GeneratedPhraseSong::generate(engine, 4, 0, kGuard);
    if (result.status != LifecycleStatus::CommittedNow) {
      std::fprintf(stderr, "generate status=%d phrase=%d p1r=%d\n",
                   static_cast<int>(result.status),
                   static_cast<int>(result.phrase.error),
                   static_cast<int>(result.p1r.executionStatus));
    }
    return result.status == LifecycleStatus::CommittedNow;
  }
  uint64_t rowHash(int row) {
    const Song& song = scene().songs[0];
    const int pattern = song.positions[row].patterns[static_cast<int>(SongTrack::SynthA)];
    const int local = pattern % kPatternsPerPage;
    const int bank = local / Bank<SynthPattern>::kPatterns;
    const int index = local % Bank<SynthPattern>::kPatterns;
    return canonicalBarHash(scene().drumBanks[bank].patterns[index],
                            scene().synthABanks[bank].patterns[index],
                            scene().synthBBanks[bank].patterns[index]);
  }
  CycleStatus cycle() { return GeneratedPhraseSong::generateCycle(engine, kGuard).status; }
};

bool naturalLawIs(Fixture& f, R::PhraseEvolutionLawId law) {
  const auto* recipe = f.engine.generatedPhraseRecipe();
  CHECK(recipe != nullptr);
  R::PreparedPhraseExecution execution{};
  R::PhraseExecutionScratch scratch{};
  CHECK(R::preparePhraseExecution(recipe->genre, recipe->materialization,
                                  recipe->phraseGenerationIdentity, recipe->bars, scratch,
                                  execution) == R::PhraseExecutionStatus::Ready);
  return execution.selection.composition.phraseLaw == law;
}


// For tests that need the full 8-bar cycle: regenerate the kept phrase (Undo of a fresh phrase is
// exact) until its own law is not DevelopReturn.
bool generateKeptFullCycle(Fixture& f) {
  for (int attempt = 0; attempt < 16; ++attempt) {
    if (!f.generateKept()) return false;
    if (!naturalLawIs(f, R::PhraseEvolutionLawId::DevelopReturn)) return true;
    CHECK(GeneratedPhraseSong::undoLastGeneratedPhrase(f.engine, kGuard) ==
          GroovePuterUndo::UndoResult::Restored);
  }
  return false;
}

void testNoRecipe() {
  Fixture f("p0-cycle-norecipe", R::RealizationLevel::P3Transformation);
  CHECK(f.engine.generatedPhraseRecipe() == nullptr);
  CHECK(f.cycle() == CycleStatus::NoRecipe);
  std::puts("P0 cycle: no recipe -> typed NoRecipe: PASS");
}

void testGraphHarmonyCycleContinuesAndUndoes() {
  Fixture f("p0-graph-cycle", R::RealizationLevel::P3Transformation, true);
  CHECK(f.generateKept());
  const auto* keptState = f.engine.generatedPhraseRecipe();
  CHECK(keptState != nullptr);
  const auto firstCycle = f.cycle();
  if (firstCycle != CycleStatus::CommittedNow) {
    std::fprintf(stderr, "Graph cycle status=%d\n", static_cast<int>(firstCycle));
  }
  CHECK(firstCycle == CycleStatus::CommittedNow);
  const auto* origin = f.engine.generatedSynthAOrigin();
  CHECK(origin != nullptr && origin->valid());
  const auto* recipe = f.engine.generatedPhraseRecipe();
  CHECK(recipe != nullptr && recipe->cycleSongStart >= 0);
  const int cycleStart = recipe->cycleSongStart;
  const int cycleBars = f.scene().songs[0].length - cycleStart;
  GroovePuterHarmony::SongHarmonicState cycleState{};
  CHECK(GeneratedPhraseSong::loadGraphSongHarmonicStateAt(
      f.engine, f.scene(), 0, cycleStart, cycleBars, cycleState));
  CHECK(GeneratedPhraseSong::undoLastGeneratedPhrase(f.engine, kGuard) ==
        GroovePuterUndo::UndoResult::Restored);
  CHECK(f.scene().songs[0].length == 4);
  CHECK(!GeneratedPhraseSong::loadGraphSongHarmonicStateAt(
      f.engine, f.scene(), 0, cycleStart, cycleBars, cycleState));
  CHECK(f.cycle() == CycleStatus::CommittedNow);
}

// GRAPH cycle with both sections in genres whose idiom rewrites Synth A: the BREAK section's
// harmonic clock is shifted past the DEVELOP events, and the idiom's graph projection checks
// phraseHarmonicPosition against that shifted ordinal. Shifting only eventRange.firstOrdinal
// failed every such cycle with GraphHarmonyProjectionFailed (typed Failed), although the same
// genres cycle fine on LEGACY.
void testGraphCycleBreakSectionInIdiomGenres() {
  const GenerativeMode modes[] = {GenerativeMode::Electro, GenerativeMode::Chip,
                                  GenerativeMode::Techno, GenerativeMode::LoFi};
  for (const GenerativeMode mode : modes) {
    Fixture f("p0-graph-idiom-cycle", R::RealizationLevel::P3Transformation, true);
    f.scene().genre.generativeMode = static_cast<uint8_t>(mode);
    f.scene().genre.recipe = 0;
    f.engine.genreManager().setGenerativeMode(mode);
    f.engine.genreManager().setRecipe(0);
    CHECK(f.generateKept());
    const auto* kept = f.engine.generatedPhraseRecipe();
    CHECK(kept != nullptr && kept->genre.harmonicStrategy == 1);
    const auto result = GeneratedPhraseSong::generateCycle(f.engine, kGuard);
    if (result.status != CycleStatus::CommittedNow) {
      std::fprintf(stderr, "graph idiom cycle mode=%d status=%d\n",
                   static_cast<int>(mode), static_cast<int>(result.status));
    }
    CHECK(result.status == CycleStatus::CommittedNow);
    CHECK(!result.developSkipped && !result.breakSkipped && result.bars == 8);
    CHECK(f.scene().songs[0].length == 12);
  }
  std::puts("P0 cycle: GRAPH two-section cycle in idiom genres: PASS");
}

// Genre-lab Corpus+ (38..43) write both synths from the chord of each step over
// the drums of their Corpus recipe. On every seed the DEVELOP + BREAK cycle must answer exactly as it
// does for that Corpus recipe, on LEGACY and on GRAPH (a rhythm that admits no evolution stays
// NotAdmitted), and at least one seed per case must publish both sections (a rare case takes more
// seeds). A Corpus bass may rest for a bar (Trip-Hop 31); a Corpus+ bass never does. Which chord each note
// follows is checked in test_genre_lab_corpus_plus_migration.cpp.
GeneratedPhraseSong::CycleResult corpusCycle(GenerativeMode mode, GenreRecipeId recipe, bool graph,
                                             uint32_t seed, bool bassMayRest) {
  Fixture f("p0-corpus-plus-cycle", R::RealizationLevel::P3Transformation, true);
  f.scene().genre.generativeMode = static_cast<uint8_t>(mode);
  f.scene().genre.recipe = recipe;
  f.scene().genre.harmonicStrategy = graph ? 1 : 0;
  f.engine.genreManager().setGenerativeMode(mode);
  f.engine.genreManager().setRecipe(recipe);
  f.engine.modeManager().setGenerationSeed(seed);
  CHECK(f.generateKept());
  const auto* kept = f.engine.generatedPhraseRecipe();
  CHECK(kept != nullptr && kept->genre.harmonicStrategy == (graph ? 1 : 0));
  const auto result = GeneratedPhraseSong::generateCycle(f.engine, kGuard);
  const int bars = result.status == CycleStatus::CommittedNow ? result.bars : 0;
  CHECK(f.scene().songs[0].length == 4 + bars);
  if (bars > 0) {
    GroovePuterHarmony::SongHarmonicState state{};
    CHECK(GeneratedPhraseSong::loadGraphSongHarmonicStateAt(f.engine, f.scene(), 0, 4, bars,
                                                            state) == graph);
  }
  for (int row = 0; row < 4 + bars; ++row) {
    const int pattern =
        f.scene().songs[0].positions[row].patterns[static_cast<int>(SongTrack::SynthA)];
    const int local = pattern % kPatternsPerPage;
    const auto& bass = f.scene().synthABanks[local / Bank<SynthPattern>::kPatterns]
                           .patterns[local % Bank<SynthPattern>::kPatterns];
    int notes = 0;
    for (const auto& step : bass.steps) notes += step.note >= 0;
    CHECK(notes > 0 || bassMayRest);
  }
  return result;
}

void testCorpusPlusCycleOnBothHarmonies() {
  struct Case { GenerativeMode mode; GenreRecipeId plus, corpus; };
  for (const Case& c : {Case{GenerativeMode::UkGarage, kUkGarageCorpusPlusRecipeId,
                             kUkGarageCorpusRecipeId},
                        Case{GenerativeMode::Chip, kChipCorpusPlusRecipeId,
                             kChipCorpusRecipeId},
                        Case{GenerativeMode::LoFi, kLoFiCorpusPlusRecipeId,
                             kLoFiCorpusRecipeId},
                        Case{GenerativeMode::TripHop, kTripHopCorpusPlusRecipeId,
                             kTripHopCorpusRecipeId},
                        Case{GenerativeMode::HipHop, kHipHopCorpusPlusRecipeId,
                             kHipHopCorpusRecipeId},
                        Case{GenerativeMode::Outrun, kOutrunCorpusPlusRecipeId,
                             kOutrunCorpusRecipeId}}) {
    for (const bool graph : {false, true}) {
      int both = 0, breakOnly = 0, notAdmitted = 0;
      uint32_t seed = 1;
      for (; seed <= 8 || (both == 0 && seed <= 48); ++seed) {
        const auto plus = corpusCycle(c.mode, c.plus, graph, seed, false);
        const auto corpus = corpusCycle(c.mode, c.corpus, graph, seed, true);
        if (plus.status != corpus.status || plus.bars != corpus.bars) {
          std::fprintf(stderr, "corpus+ cycle recipe=%u graph=%d seed=%u: %d/%u bars, corpus %d/%u\n",
                       c.plus, graph ? 1 : 0, static_cast<unsigned>(seed),
                       static_cast<int>(plus.status), plus.bars,
                       static_cast<int>(corpus.status), corpus.bars);
        }
        CHECK(plus.status == corpus.status && plus.bars == corpus.bars);
        CHECK(plus.status == CycleStatus::CommittedNow ||
              plus.status == CycleStatus::NotAdmitted);
        both += plus.bars == 8;
        breakOnly += plus.bars == 4;
        notAdmitted += plus.status == CycleStatus::NotAdmitted;
      }
      std::printf("P0 cycle: Corpus+ recipe=%u %s: both=%d one=%d not-admitted=%d of %u seeds\n",
                  c.plus, graph ? "GRAPH" : "LEGACY", both, breakOnly, notAdmitted,
                  static_cast<unsigned>(seed - 1));
      CHECK(both > 0);
    }
  }
  std::puts("P0 cycle: Corpus+ 38..43 DEVELOP + BREAK on LEGACY and GRAPH: PASS");
}

void testPublishUndoRepeat() {
  Fixture f("p0-cycle-publish", R::RealizationLevel::P3Transformation);
  CHECK(generateKeptFullCycle(f));
  const auto* recipe = f.engine.generatedPhraseRecipe();
  CHECK(recipe != nullptr);
  CHECK(recipe->songStart == 0 && recipe->bars == 4 && recipe->cycleSongStart == -1);
  const GroovePuterMaterial::GeneratedPhraseRecipe keptRecipe = *recipe;
  std::printf("P0 recipe size: %zu B\n", sizeof(GroovePuterMaterial::GeneratedPhraseRecipe));

  uint64_t keptHash[4];
  for (int b = 0; b < 4; ++b) keptHash[b] = f.rowHash(b);
  const Song songBefore = f.scene().songs[0];

  {
    const CycleStatus st = f.cycle();
    if (st != CycleStatus::CommittedNow) std::fprintf(stderr, "cycle status=%d\n", static_cast<int>(st));
    CHECK(st == CycleStatus::CommittedNow);
  }

  // kept phrase untouched
  for (int b = 0; b < 4; ++b) CHECK(f.rowHash(b) == keptHash[b]);
  CHECK(std::memcmp(&songBefore.positions[0], &f.scene().songs[0].positions[0],
                    4 * sizeof(SongPosition)) == 0);

  // eight new rows, distinct patterns, eight distinct valid canonical ids
  const auto* origin = f.engine.generatedSynthAOrigin();
  CHECK(origin != nullptr && origin->valid() && origin->common.barCount == 8);
  std::set<uint32_t> ids;
  std::set<int> patterns;
  for (int b = 0; b < 8; ++b) {
    const int pattern =
        f.scene().songs[0].positions[4 + b].patterns[static_cast<int>(SongTrack::SynthA)];
    CHECK(pattern >= 0);
    patterns.insert(pattern);
    CHECK(origin->bars[b].material.id.valid());
    ids.insert(static_cast<uint32_t>(origin->bars[b].material.id.value));
  }
  CHECK(patterns.size() == 8 && ids.size() == 8);
  CHECK(f.engine.generatedPhraseRecipe()->cycleSongStart == 4);

  // the developed material really is a different arc (not a copy of the kept bars)
  int differing = 0;
  for (int b = 0; b < 8; ++b) differing += f.rowHash(4 + b) != keptHash[b % 4];
  CHECK(differing >= 2);

  // differential: each section equals an independent rebuild from the same recipe
  for (int section = 0; section < 2; ++section) {
    R::PreparedPhraseExecution execution{};
    R::PhraseExecutionScratch scratch{};
    CHECK(R::preparePhraseExecution(keptRecipe.genre, keptRecipe.materialization,
                                    keptRecipe.phraseGenerationIdentity, 4, scratch,
                                    execution) == R::PhraseExecutionStatus::Ready);
    CHECK(R::applyPhraseLawToExecution(
              execution, section == 0 ? R::PhraseEvolutionLawId::DevelopReturn
                                      : R::PhraseEvolutionLawId::SparseDrift) ==
          R::PhraseLawApplyStatus::Applied);
    for (int b = 0; b < 4; ++b) {
      PhraseGenerator::PhraseBar bar{};
      CHECK(GeneratedPhraseP1R::materializeOneBar(f.engine, execution, static_cast<uint8_t>(b),
                                                  0, bar));
      CHECK(canonicalBarHash(bar.drums, bar.synthA, bar.synthB) ==
            f.rowHash(4 + section * 4 + b));
    }
  }

  // one call only
  CHECK(f.cycle() == CycleStatus::CycleAlreadyPublished);

  // one Undo removes the whole cycle, keeps the kept phrase and its recipe
  const auto undo = GeneratedPhraseSong::undoLastGeneratedPhrase(f.engine, kGuard);
  CHECK(undo == GroovePuterUndo::UndoResult::Restored);
  for (int b = 0; b < 4; ++b) CHECK(f.rowHash(b) == keptHash[b]);
  for (int b = 0; b < 8; ++b) {
    CHECK(f.scene().songs[0].positions[4 + b].patterns[static_cast<int>(SongTrack::SynthA)] ==
          songBefore.positions[4 + b].patterns[static_cast<int>(SongTrack::SynthA)]);
  }
  CHECK(f.engine.generatedSynthAOrigin() == nullptr);
  const auto* kept = f.engine.generatedPhraseRecipe();
  CHECK(kept != nullptr && kept->cycleSongStart == -1 && kept->songStart == 0);

  // repeatable after Undo, with fresh MaterialIds
  CHECK(f.cycle() == CycleStatus::CommittedNow);
  const auto* again = f.engine.generatedSynthAOrigin();
  CHECK(again != nullptr && again->valid());
  for (int b = 0; b < 8; ++b) {
    CHECK(ids.count(static_cast<uint32_t>(again->bars[b].material.id.value)) == 0);
  }

  // Undo the cycle, then Undo of the kept phrase drops the recipe
  CHECK(GeneratedPhraseSong::undoLastGeneratedPhrase(f.engine, kGuard) ==
        GroovePuterUndo::UndoResult::Restored);
  std::puts("P0 cycle: publish, kept phrase untouched, sections equal rebuild, one Undo, repeat: PASS");
}

void testRefusals() {
  {
    Fixture f("p0-cycle-p2", R::RealizationLevel::P2Variation);
    CHECK(f.generateKept());
    CHECK(f.cycle() == CycleStatus::DepthNotP3);
  }
  {
    Fixture f("p0-cycle-edit", R::RealizationLevel::P3Transformation);
    CHECK(f.generateKept());
    const int pattern =
        f.scene().songs[0].positions[1].patterns[static_cast<int>(SongTrack::SynthA)];
    const int local = pattern % kPatternsPerPage;
    SynthPattern& p = f.scene().synthABanks[local / Bank<SynthPattern>::kPatterns]
                          .patterns[local % Bank<SynthPattern>::kPatterns];
    p.steps[3].velocity = static_cast<uint8_t>(p.steps[3].velocity ^ 0x11);
    CHECK(f.cycle() == CycleStatus::EditedSinceGeneration);
    CHECK(f.engine.generatedPhraseRecipe() != nullptr);
  }
  {
    Fixture f("p0-cycle-context", R::RealizationLevel::P3Transformation);
    CHECK(f.generateKept());
    f.scene().generatorParams.scaleRoot = (f.scene().generatorParams.scaleRoot + 1) % 12;
    CHECK(f.cycle() == CycleStatus::ContextChanged);
  }
  {
    Fixture f("p0-cycle-genre", R::RealizationLevel::P3Transformation);
    CHECK(f.generateKept());
    f.scene().genre.rhythmArchetypeId = 420;
    CHECK(f.cycle() == CycleStatus::ContextChanged);
  }
  {
    Fixture f("p0-cycle-bpm", R::RealizationLevel::P3Transformation);
    CHECK(f.generateKept());
    f.engine.setBpm(f.engine.bpm() + 7.0f);
    CHECK(f.cycle() == CycleStatus::ContextChanged);
  }
  {
    Fixture f("p0-cycle-rows", R::RealizationLevel::P3Transformation);
    CHECK(f.generateKept());
    f.scene().songs[0].positions[5].patterns[static_cast<int>(SongTrack::Drums)] = 0;
    CHECK(f.cycle() == CycleStatus::RowsOccupied);
  }
  {
    Fixture f("p0-cycle-undo-kept", R::RealizationLevel::P3Transformation);
    CHECK(f.generateKept());
    CHECK(GeneratedPhraseSong::undoLastGeneratedPhrase(f.engine, kGuard) ==
          GroovePuterUndo::UndoResult::Restored);
    CHECK(f.engine.generatedPhraseRecipe() == nullptr);
    CHECK(f.cycle() == CycleStatus::NoRecipe);
  }
  // Acid: excluded at scenario level. Each must reach a kept phrase WITH a recipe
  // (otherwise NoRecipe would mask the exclusion) and then be refused as NotAdmitted, with
  // nothing published.
  struct Excluded { GenerativeMode mode; GenreRecipeId recipe; const char* project; };
  for (const Excluded& e : {Excluded{GenerativeMode::Acid, 6, "p0-cycle-acid"},
                            Excluded{GenerativeMode::Acid, 7, "p0-cycle-acid-rolling"}}) {
    Fixture f(e.project, R::RealizationLevel::P3Transformation);
    Scene& s = f.scene();
    s.genre.generativeMode = static_cast<uint8_t>(e.mode);
    s.genre.recipe = e.recipe;
    s.genre.rhythmSelectionMode = static_cast<uint8_t>(R::RhythmSelectionMode::Auto);
    s.genre.rhythmArchetypeId = 0;
    f.engine.genreManager().setGenerativeMode(e.mode);
    f.engine.genreManager().setRecipe(e.recipe);
    CHECK(f.generateKept());
    CHECK(f.engine.generatedPhraseRecipe() != nullptr);
    CHECK(f.cycle() == CycleStatus::NotAdmitted);
    CHECK(f.scene().songs[0].length == 4);
    CHECK(f.engine.generatedPhraseRecipe()->cycleSongStart == -1);
  }
  std::puts("P0 cycle: typed refusals (P2, edited, context, genre, bpm, rows, undo, Acid, AcidRolling): PASS");
}


// Live path: the cycle is requested while the kept phrase is playing.
size_t renderBars(MiniAcid& engine, double bars, int* minRow, int* maxRow) {
  const size_t perBar = static_cast<size_t>(4.0 * 60.0 / engine.bpm() * kSampleRate);
  const size_t total = static_cast<size_t>(perBar * bars);
  std::vector<int16_t> pcm(128);
  for (size_t at = 0; at < total; at += 128) {
    engine.generateAudioBuffer(pcm.data(), 128);
    const int row = engine.currentSongPosition();
    if (minRow && row < *minRow) *minRow = row;
    if (maxRow && row > *maxRow) *maxRow = row;
  }
  return total;
}

void startPlaying(Fixture& f) {
  CHECK(f.engine.rebuildPatternRuntimeEventBank());
  f.engine.setSongMode(true);
  f.engine.setSongPlaybackSlot(0);
  f.engine.setSongPosition(0);
  f.engine.start();
  int lo = 99, hi = -1;
  renderBars(f.engine, 0.4, &lo, &hi);
  CHECK(f.engine.isPlaying() && hi == 0);
}

void testLivePendingActivation() {
  Fixture f("p0-cycle-live", R::RealizationLevel::P3Transformation);
  CHECK(generateKeptFullCycle(f));
  startPlaying(f);
  CHECK(f.cycle() == CycleStatus::PendingNextBar);
  // Rows are published atomically by the commit: all eight are present at once, never partial.
  for (int b = 0; b < 8; ++b) {
    CHECK(f.scene().songs[0].positions[4 + b].patterns[static_cast<int>(SongTrack::Drums)] >= 0);
  }
  const uint32_t revision = GroovePuterUndo::undoOwner().committedRevision();
  CHECK(R::PhraseLiveArrangementDetail::hasPendingPhraseActivationForRevision(f.engine, revision));
  int lo = 99, hi = -1;
  renderBars(f.engine, 4.0, &lo, &hi);
  CHECK(hi >= 4);   // activation moved playback into the cycle
  CHECK(!R::PhraseLiveArrangementDetail::hasPendingPhraseActivationForRevision(f.engine, revision));
  f.engine.stop();
  // resources are free again: a second phrase generation is not Busy
  CHECK(GeneratedPhraseSong::generate(f.engine, 4, 12, kGuard).status !=
        LifecycleStatus::Busy);
  std::puts("P0 cycle live: PendingNextBar activates at the bar boundary, nothing left pending: PASS");
}

void testLiveStopAndUndoWhilePending() {
  {
    Fixture f("p0-cycle-live-stop", R::RealizationLevel::P3Transformation);
    CHECK(generateKeptFullCycle(f));
    startPlaying(f);
    CHECK(f.cycle() == CycleStatus::PendingNextBar);
    f.engine.stop();
    CHECK(GeneratedPhraseSong::undoLastGeneratedPhrase(f.engine, kGuard) ==
          GroovePuterUndo::UndoResult::Restored);
    const uint32_t revision = GroovePuterUndo::undoOwner().committedRevision();
    CHECK(!R::PhraseLiveArrangementDetail::hasPendingPhraseActivationForRevision(f.engine, revision));
    CHECK(f.scene().songs[0].positions[4].patterns[static_cast<int>(SongTrack::Drums)] < 0);
    CHECK(f.cycle() == CycleStatus::CommittedNow);   // no leaked lease or pending state
  }
  {
    Fixture f("p0-cycle-live-undo", R::RealizationLevel::P3Transformation);
    CHECK(generateKeptFullCycle(f));
    startPlaying(f);
    CHECK(f.cycle() == CycleStatus::PendingNextBar);
    CHECK(GeneratedPhraseSong::undoLastGeneratedPhrase(f.engine, kGuard) ==
          GroovePuterUndo::UndoResult::Restored);
    int lo = 99, hi = -1;
    renderBars(f.engine, 8.0, &lo, &hi);
    CHECK(hi < 4);   // playback never entered the undone cycle rows
    f.engine.stop();
    CHECK(f.cycle() == CycleStatus::CommittedNow);
  }
  std::puts("P0 cycle live: stop / Undo while pending leaves no state and no partial cycle: PASS");
}

// The kept phrase's own law is not Loop. When it already is DevelopReturn, DEVELOP would repeat
// it, so only BREAK is published (four bars) and the result says so.
void testDevelopEqualsKeptIsSkipped() {
  bool sawSkip = false, sawFull = false;
  for (int attempt = 0; attempt < 16 && !(sawSkip && sawFull); ++attempt) {
    // Fresh project per attempt (the Undo owner holds one receipt); the identity counter is
    // process-wide, so every attempt gets a new identity.
    char project[40];
    std::snprintf(project, sizeof(project), "p0-cycle-skip-%d", attempt);
    Fixture f(project, R::RealizationLevel::P3Transformation);
    CHECK(f.generateKept());
    const bool developNatural = naturalLawIs(f, R::PhraseEvolutionLawId::DevelopReturn);
    uint64_t kept[4];
    for (int b = 0; b < 4; ++b) kept[b] = f.rowHash(b);
    const auto result = GeneratedPhraseSong::generateCycle(f.engine, kGuard);
    CHECK(result.status == CycleStatus::CommittedNow);
    if (developNatural) {
      sawSkip = true;
      CHECK(result.developSkipped && !result.breakSkipped && result.bars == 4);
      CHECK(f.scene().songs[0].length == 8);   // kept 4 + BREAK 4
      // the published section is not a copy of the kept phrase
      int differing = 0;
      for (int b = 0; b < 4; ++b) differing += f.rowHash(4 + b) != kept[b];
      CHECK(differing >= 1);
      CHECK(f.scene().songs[0].positions[8].patterns[static_cast<int>(SongTrack::Drums)] < 0);
      const auto* origin = f.engine.generatedSynthAOrigin();
      CHECK(origin != nullptr && origin->valid() && origin->common.barCount == 4);
    } else {
      sawFull = true;
      CHECK(!result.developSkipped && result.bars == 8);
    }
    // One Undo restores the state before the cycle whichever sections were published.
    CHECK(GeneratedPhraseSong::undoLastGeneratedPhrase(f.engine, kGuard) ==
          GroovePuterUndo::UndoResult::Restored);
    CHECK(f.scene().songs[0].length == 4);
  }
  CHECK(sawSkip && sawFull);
  std::puts("P0 cycle: DEVELOP equal to the kept phrase is skipped, BREAK published alone; other identities keep 8 bars: PASS");
}

void testPhrasePageCycleGesture() {
  {
    Fixture f("p0-ui-short", R::RealizationLevel::P3Transformation);
    CHECK(GeneratedPhraseSong::generate(f.engine, 2, 0, kGuard).status ==
          LifecycleStatus::CommittedNow);
    CycleGfx gfx;
    PhrasePage page(gfx, f.engine, AudioGuard{}, false);
    UIEvent key{};
    key.event_type = GROOVEPUTER_KEY_DOWN;
    key.key = 'd';
    CHECK(page.handleEvent(key));
    CHECK(f.scene().songs[0].length == 2);
    UI::drawToast(gfx);
    CHECK(gfx.shows("SET 4B"));
  }
  {
    Fixture f("p0-ui-p2", R::RealizationLevel::P2Variation);
    CHECK(f.generateKept());
    CycleGfx gfx;
    PhrasePage page(gfx, f.engine, AudioGuard{}, false);
    UIEvent key{};
    key.event_type = GROOVEPUTER_KEY_DOWN;
    key.key = 'd';
    CHECK(page.handleEvent(key));
    CHECK(f.scene().songs[0].length == 4);
    UI::drawToast(gfx);
    CHECK(gfx.shows("P3"));
  }
  {
    Fixture f("p0-ui-p3", R::RealizationLevel::P3Transformation);
    CHECK(f.generateKept());
    CycleGfx gfx;
    PhrasePage page(gfx, f.engine, AudioGuard{}, false);
    UIEvent key{};
    key.event_type = GROOVEPUTER_KEY_DOWN;
    key.key = 'd';
    CHECK(page.handleEvent(key));
    const auto* recipe = f.engine.generatedPhraseRecipe();
    CHECK(recipe != nullptr);
    CHECK(f.scene().songs[0].length == 8 || f.scene().songs[0].length == 12);
    UI::drawToast(gfx);
    CHECK(gfx.shows("BREAK") || gfx.shows("DEVELOP"));
    gfx.labels.clear();
    page.draw(gfx);
    CHECK(gfx.shows("GROW 8B") || gfx.shows("BREAK ONLY 4B"));
    UIEvent undo{};
    undo.event_type = GROOVEPUTER_APPLICATION_EVENT;
    undo.app_event_type = GROOVEPUTER_APP_EVENT_UNDO;
    CHECK(page.handleEvent(undo));
    CHECK(f.scene().songs[0].length == 4);
    gfx.labels.clear();
    page.draw(gfx);
    CHECK(!gfx.shows("GROW 8B") && !gfx.shows("BREAK ONLY 4B"));
  }
  std::puts("P0 cycle: PHRASE D gesture, P2 guidance and one-step Undo: PASS");
}

// Song playback reads Synth events from the derived runtime bank. After generate, the cycle and
// Undo the bank must equal the Patterns (regression: it kept the slot's previous events).
int noteCount(const SynthPattern& p) {
  int n = 0;
  for (int i = 0; i < SynthPattern::kSteps; ++i) n += p.steps[i].note >= 0;
  return n;
}

void expectBankMatchesRows(Fixture& f, int rows, bool expectEmptyAfter) {
  f.engine.setSongMode(true);
  f.engine.setSongPlaybackSlot(0);
  for (int row = 0; row < rows; ++row) {
    f.engine.setSongPosition(row);
    for (int synth = 0; synth < 2; ++synth) {
      const int pattern = f.scene().songs[0].positions[row].patterns[
          synth == 0 ? static_cast<int>(SongTrack::SynthA) : static_cast<int>(SongTrack::SynthB)];
      if (pattern < 0) continue;
      const int local = pattern % kPatternsPerPage;
      const int bank = local / Bank<SynthPattern>::kPatterns;
      const int index = local % Bank<SynthPattern>::kPatterns;
      const SynthPattern& source = synth == 0 ? f.scene().synthABanks[bank].patterns[index]
                                              : f.scene().synthBBanks[bank].patterns[index];
      // The bank projects notes to events (a slide/hold can merge steps): compare against a
      // fresh projection, which is exactly what a rebuild would publish.
      const uint32_t before = static_cast<uint32_t>(f.engine.activePatternRuntimeEvents(synth).count);
      CHECK(f.engine.rebuildPatternRuntimeEventBank());
      const uint32_t rebuilt = static_cast<uint32_t>(f.engine.activePatternRuntimeEvents(synth).count);
      CHECK(before == rebuilt);
      if (!expectEmptyAfter) CHECK(noteCount(source) == 0 || rebuilt > 0);
    }
  }
}

void testRuntimeBankFollowsPublication() {
  Fixture f("p0-cycle-bank", R::RealizationLevel::P3Transformation);
  CHECK(generateKeptFullCycle(f));
  expectBankMatchesRows(f, 4, false);          // kept phrase
  CHECK(f.cycle() == CycleStatus::CommittedNow);
  expectBankMatchesRows(f, 12, false);         // kept + DEVELOP + BREAK
  CHECK(GeneratedPhraseSong::undoLastGeneratedPhrase(f.engine, kGuard) ==
        GroovePuterUndo::UndoResult::Restored);
  expectBankMatchesRows(f, 4, false);          // cycle rows are gone; kept rows unchanged
  for (int row = 4; row < 12; ++row) {
    f.engine.setSongPosition(row);
  }
  std::puts("P0 cycle: runtime event bank equals a fresh rebuild after generate, cycle and Undo: PASS");
}

// F1: the origin sidecar describes the LATEST generated phrase. After a cycle it describes the cycle
// (8 bars), which says nothing against the kept phrase A. An unedited A must not be refused as edited
// because of the cycle's length; a really edited A must still be refused; the block on repeated GROW
// (CycleAlreadyPublished) is not lifted by this.
void testOriginOfLaterCycleDoesNotJudgeKeptPhrase() {
  {
    Fixture f("p0-f1-unedited", R::RealizationLevel::P3Transformation);
    CHECK(generateKeptFullCycle(f));
    CHECK(f.cycle() == CycleStatus::CommittedNow);
    const auto* origin = f.engine.generatedSynthAOrigin();
    CHECK(origin != nullptr && origin->common.barCount == 8);      // the sidecar now describes the cycle
    CHECK(f.cycle() == CycleStatus::CycleAlreadyPublished);        // repeated GROW stays blocked
    f.engine.setGeneratedPhraseCycleStart(-1);                     // (test hook: what a future regrow rule would do)
    const CycleStatus status = f.cycle();
    CHECK(status != CycleStatus::EditedSinceGeneration);           // no false "edited"
  }
  {
    Fixture f("p0-f1-edited", R::RealizationLevel::P3Transformation);
    CHECK(generateKeptFullCycle(f));
    CHECK(f.cycle() == CycleStatus::CommittedNow);
    f.engine.setGeneratedPhraseCycleStart(-1);
    const int pattern = f.scene().songs[0].positions[1].patterns[static_cast<int>(SongTrack::SynthA)];
    const int local = pattern % kPatternsPerPage;
    f.scene().synthABanks[local / Bank<SynthPattern>::kPatterns].patterns[local % Bank<SynthPattern>::kPatterns]
        .steps[3].velocity ^= 0x21;
    CHECK(f.cycle() == CycleStatus::EditedSinceGeneration);        // a real edit is still refused
  }
  std::puts("P0 cycle F1: the cycle's origin does not judge A; a real edit of A is still refused; repeated GROW stays blocked: PASS");
}

}  // namespace

// SDL acceptance (48e651f0): D -> Save -> Ctrl+Z reported "UNDO: EMPTY" and left the cycle in
// place. The R5 contract says Save does not expire Undo. Engine-level proof of that contract.
void testSaveKeepsCycleUndo() {
  Fixture f("p0-cycle-save-undo", R::RealizationLevel::P3Transformation);
  CHECK(f.generateKept());
  const CycleStatus status = f.cycle();
  CHECK(status == CycleStatus::CommittedNow);
  const auto before = GroovePuterState::sceneRevisionSnapshot();
  CHECK(before.dirty());
  CHECK(f.engine.saveSceneAs("p0-cycle-save-undo-as-new-name"));
  GroovePuterState::markSceneSaveSucceeded();
  const auto after = GroovePuterState::sceneRevisionSnapshot();
  std::printf("save/undo: revision %u -> %u, persisted %u, hasUndo=%d\n",
              static_cast<unsigned>(before.currentRevision),
              static_cast<unsigned>(after.currentRevision),
              static_cast<unsigned>(after.persistedRevision),
              GroovePuterUndo::undoOwner().hasUndo() ? 1 : 0);
  CHECK(after.currentRevision == before.currentRevision);
  CHECK(GroovePuterUndo::undoOwner().hasUndo());
  CHECK(GeneratedPhraseSong::undoLastGeneratedPhrase(f.engine, kGuard) ==
        GroovePuterUndo::UndoResult::Restored);
  std::puts("P0 cycle: Save keeps the cycle Undo (engine level): PASS");
}

void testHouseCycle() {
  using A = R::ReferenceVocabulary::Archetype;
  GenreSettings other{};
  for (uint8_t mode = 0; mode < kGenerativeModeCount; ++mode) {
    other.generativeMode = mode;
    other.recipe = 0;
    for (auto key : {A::StraightDrive, A::OffbeatOpenHat, A::StackedQuarters,
                     A::ShuffledFourFour}) {
      CHECK(R::anchoredCycleAdmitted(other, key) ==
            (mode == static_cast<uint8_t>(GenerativeMode::House)));
      CHECK(!R::phraseEvolutionAdmitted(other, key));
    }
  }
  other.generativeMode = static_cast<uint8_t>(GenerativeMode::House);
  CHECK(!R::anchoredCycleAdmitted(other, A::BrokenTechno));
  other.recipe = kTechnoCorpusRecipeId;
  CHECK(!R::anchoredCycleAdmitted(other, A::StraightDrive));

  for (GenreRecipeId recipe : {GenreRecipeId{0}, kHouseCorpusRecipeId}) {
    for (int harmony = 0; harmony < 3; ++harmony) {
      unsigned committed = 0;
      for (uint32_t seed = 1; seed <= 64; ++seed) {
        Fixture f("p0-cycle-house", R::RealizationLevel::P3Transformation, true);
        auto& genre = f.scene().genre;
        genre.generativeMode = static_cast<uint8_t>(GenerativeMode::House);
        genre.recipe = recipe;
        genre.harmonicStrategy = harmony == 1;
        genre.harmonicAuto = harmony == 2;
        f.engine.genreManager().setGenerativeMode(GenerativeMode::House);
        f.engine.genreManager().setRecipe(recipe);
        f.engine.setBpm(122.0f);
        f.engine.modeManager().setGenerationSeed(seed);
        CHECK(f.generateKept());
        uint64_t kept[4]{};
        for (int bar = 0; bar < 4; ++bar) kept[bar] = f.rowHash(bar);
        auto& occupied = f.scene().songs[0].positions[5].patterns[static_cast<int>(SongTrack::Drums)];
        const auto empty = occupied;
        occupied = 0;
        CHECK(f.cycle() == CycleStatus::RowsOccupied);
        CHECK(occupied == 0 && f.scene().songs[0].length == 4);
        occupied = empty;
        const auto result = GeneratedPhraseSong::generateCycle(f.engine, kGuard);
        for (int bar = 0; bar < 4; ++bar) CHECK(kept[bar] == f.rowHash(bar));
        if (result.status != CycleStatus::CommittedNow) {
          std::fprintf(stderr, "House recipe=%u harmony=%d seed=%u status=%d\n",
                       recipe, harmony, seed, static_cast<int>(result.status));
          CHECK(f.scene().songs[0].length == 4);
          continue;
        }
        ++committed;
        CHECK(result.bars == 4 || result.bars == 8);
        CHECK(f.scene().songs[0].length == 4 + result.bars);
        auto kit = [&](int row) -> const DrumPatternSet& {
          const auto slot = f.scene().songs[0].positions[row]
                                .patterns[static_cast<int>(SongTrack::Drums)] % kPatternsPerPage;
          CHECK(slot >= 0);
          return f.scene().drumBanks[slot / Bank<SynthPattern>::kPatterns]
                            .patterns[slot % Bank<SynthPattern>::kPatterns];
        };
        if (!result.breakSkipped) {
          const auto& sparse = kit(4 + result.bars - 2);
          for (int step = 0; step < 16; ++step) {
            CHECK(!sparse.voices[OPEN_HAT].steps[step].hit);
            CHECK(sparse.voices[CLOSED_HAT].steps[step].hit == (step == 15));
            if (step % 4 == 0) CHECK(sparse.voices[KICK].steps[step].hit);
          }
        }
        if (!result.developSkipped) {
          CHECK(kit(5).voices[CLOSED_HAT].steps[11].hit);
          CHECK(kit(7).voices[CLOSED_HAT].steps[15].hit);
        }
        CHECK(GeneratedPhraseSong::undoLastGeneratedPhrase(f.engine, kGuard) ==
              GroovePuterUndo::UndoResult::Restored);
        CHECK(f.scene().songs[0].length == 4);
        for (int bar = 0; bar < 4; ++bar) CHECK(kept[bar] == f.rowHash(bar));
      }
      std::printf("House GROW recipe=%u harmony=%d committed=%u/64\n", recipe, harmony, committed);
      CHECK(committed >= 61);
    }
  }
}

int main() {
  testHouseCycle();
  testNoRecipe();
  testGraphHarmonyCycleContinuesAndUndoes();
  testGraphCycleBreakSectionInIdiomGenres();
  testCorpusPlusCycleOnBothHarmonies();
  testPublishUndoRepeat();
  testRefusals();
  testOriginOfLaterCycleDoesNotJudgeKeptPhrase();
  testRuntimeBankFollowsPublication();
  testDevelopEqualsKeptIsSkipped();
  testPhrasePageCycleGesture();
  testLivePendingActivation();
  testLiveStopAndUndoWhilePending();
  testSaveKeepsCycleUndo();
  std::puts("0.9.14 P0 cycle: PASS");
  return 0;
}
