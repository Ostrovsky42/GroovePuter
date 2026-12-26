// GENRE, one session per process. capture_m3.py runs this in an empty directory.
// The first 13 fields are the original 0.9.65 M2 audit TSV format.
#include <charconv>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/dsp/miniacid_engine.h"
#include "src/generation/composition/generation_profile.h"
#include "src/generation/migration/quantized_generation_commit.h"
#include "src/input/performance_keyboard.h"
#include "src/platform/cardputer_material_publication_session.h"
#include "src/state/generation_request_state.h"
#include "src/state/phrase_generation_request_state.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/pages/genre_page.h"
#include "src/ui/pages/take_grid.h"
#include "probe_display.h"

SerialMock Serial;
SDMock SD;

namespace {
using namespace GroovePuterState;
enum Route { Steps = 0, Open = 3, Fresh = 4, Keep = 5 };
constexpr uint16_t kLeadBarOne = 1u << 8;

void require(bool ok, const char* reason) {
  if (!ok) throw std::runtime_error(reason);
}

unsigned number(const char* arg, unsigned low, unsigned high) {
  unsigned value = 0;
  const auto* end = arg + std::strlen(arg);
  const auto result = std::from_chars(arg, end, value);
  require(result.ec == std::errc{} && result.ptr == end && value >= low && value <= high,
          "invalid argument");
  return value;
}

void key(MiniAcidDisplay& display, char c, KeyScanCode code = GROOVEPUTER_NO_SCANCODE) {
  UIEvent event{};
  event.event_type = GROOVEPUTER_KEY_DOWN;
  event.scancode = code;
  event.key = c;
  require(display.handleEvent(event), "GENRE did not consume key");
}

void writeSynth(std::ostream& out, const SynthPattern& part) {
  for (int s = 0; s < SynthPattern::kSteps; ++s) {
    const auto& n = part.steps[s];
    if (n.note < 0 && n.note != -2) continue;  // explicit TIE has no attack event
    out << s << ':' << int(n.note) << ':' << int(n.slide) << ':' << int(n.velocity)
        << ':' << int(n.accent) << ':' << int(n.ghost) << ':' << int(n.timing) << ':'
        << int(n.probability) << ':' << int(n.fx) << ':' << int(n.fxParam) << ',';
  }
}

void writeKit(std::ostream& out, const DrumPatternSet& kit) {
  for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
    for (int s = 0; s < SynthPattern::kSteps; ++s) {
      const auto& n = kit.voices[v].steps[s];
      if (!n.hit) continue;
      out << v << ':' << s << ':' << int(n.accent) << ':' << int(n.velocity) << ':'
          << int(n.timing) << ':' << int(n.probability) << ':' << int(n.fx) << ':' << int(n.fxParam) << ',';
    }
  }
}

void writeProjection(std::ostream& out, const MiniAcid& engine, int voice, const SynthPattern& part) {
  PhraseRuntime::RuntimePatternEventBuffer runtime{};
  require(engine.preparePatternRuntimeEvents(voice, part, runtime), "runtime projection failed");
  for (int s = 0; s < SynthPattern::kSteps; ++s) {
    const auto* n = runtime.eventForSourceStep(s);
    if (!n) continue;
    out << s << ':' << int(n->note) << ':' << MiniAcid::internalVoiceNote(n->note)
        << ':' << n->startTick << ':' << n->durationSubticks << ':' << int(n->flags) << ',';
  }
}

void writeBar(std::ostream& out, MiniAcid& engine, unsigned attempt, int bar, int slot, bool applied) {
  const auto& sc = engine.sceneManager().currentScene();
  out << attempt << '\t' << bar + 1 << '\t' << int(applied) << '\t' << GenreCatalog::recipeName(sc.genre.recipe)
      << '\t' << engine.bpm() << '\t' << int(sc.generatorParams.scaleRoot) << '\t'
      << int(sc.generatorParams.scale) << '\t' << int(sc.genre.rhythmSelectionMode) << '\t';
  if (!applied) {
    // Never turn a rejected command into a copy of the preceding idea.
    out << "\t\t\t\t\n";
    return;
  }
  constexpr int size = Bank<SynthPattern>::kPatterns;
  const int bank = slot / size, index = slot % size;
  const auto& a = sc.synthABanks[bank].patterns[index];
  const auto& b = sc.synthBBanks[bank].patterns[index];
  writeSynth(out, a);
  writeSynth(out << '\t', b);
  writeKit(out << '\t', sc.drumBanks[bank].patterns[index]);
  writeProjection(out << '\t', engine, 0, a);
  writeProjection(out << '\t', engine, 1, b);
  out << '\n';
}
}  // namespace

int main(int argc, char** argv) try {
  using namespace GroovePuterState;
  require(argc == 9, "usage: m3_series mode recipe level route count graph seed density");
  const auto mode = static_cast<GenerativeMode>(number(argv[1], 0, 15));
  const auto recipe = number(argv[2], 0, 43);
  const auto level = static_cast<GroovePuterRhythm::RealizationLevel>(number(argv[3], 1, 3) - 1);
  const auto route = number(argv[4], 0, Keep);
  require(route == Steps || route >= Open, "unknown route");
  const auto count = number(argv[5], 1, 65535);
  const auto graph = number(argv[6], 0, 1);
  const auto seed = number(argv[7], 0, UINT32_MAX);
  const auto density = static_cast<GenerationLiveliness>(number(argv[8], 0, 2));
  require(!std::filesystem::exists("out.tsv"), "run in a new temporary directory");
  SD.setRoot(std::filesystem::current_path());
  require(PatternPagingService::setProjectName("gen_probe_genre"), "project init failed");
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine(44100, &storage);
  engine.init();
  engine.modeManager().setGenerationSeed(seed);
  engine.setSongMode(false);
  engine.setDrumPatternIndex(0);
  engine.set303PatternIndex(0, 0);
  engine.set303PatternIndex(1, 0);
  engine.genreManager().setGenerativeMode(mode);
  engine.genreManager().setRecipe(recipe);
  auto& sc = engine.sceneManager().currentScene();
  sc.genre.harmonicAuto = false;
  sc.genre.harmonicStrategy = graph;
  const auto bpm = GroovePuterRhythm::generationProfileFor(sc.genre).corridor.suggestedBpm;
  if (bpm > 0) engine.setBpm(bpm);
  setGenerationLiveliness(density);
  setGenerationLevel(level);
  setRequestedPhraseBars(4);
  resetGenerationAttemptState();

  NullGfx gfx;
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  display.dismissSplash();
  display.goToPage(WorkflowPages::kGenre);
  display.update();
  if (route != Steps) {
    key(display, 0, GROOVEPUTER_TAB);
    for (int i = 0; i < 3; ++i) key(display, 0, GROOVEPUTER_RIGHT);
  }

  std::ofstream out("out.tsv");
  out.exceptions(std::ios::failbit | std::ios::badbit);
  const auto& grid = TakeUi::grid;
  const auto& session = grid.take_session_;
  for (unsigned press = 1; press <= count; ++press) {
    if (route == Fresh && session.active) {
      key(display, 0, GROOVEPUTER_ESCAPE);
      key(display, 'x');
      require(!session.active && engine.draftFirstSlot() < 0, "draft was not discarded");
    }
    if (route == Keep && session.active && !grid.take_kept_mask_) {
      key(display, 0, GROOVEPUTER_DOWN);
      key(display, 0, GROOVEPUTER_DOWN);
      key(display, '\n');
      require(grid.take_kept_mask_ == kLeadBarOne, "failed to protect B1");
    }
    const auto previous = session;
    const auto serial = GroovePuterRhythm::quantizedGenerationCommitSerial();
    gfx.texts.clear();
    gfx.toasts.clear();
    key(display, 'g');
    display.update();
    require(display.currentPageIndex() == WorkflowPages::kGenre &&
            sc.genre.generativeMode == static_cast<unsigned>(mode) && sc.genre.recipe == recipe &&
            currentGenerationLevel() == level && generationLiveliness() == density,
            "unexpected GENRE state");
    bool applied = false;
    int first = 0;
    if (route == Steps) {
      require(generationTarget() == GenerationTarget::Steps && !engine.current303PatternIndex(0) &&
              !engine.current303PatternIndex(1) && !engine.currentDrumPatternIndex(), "wrong STEPS slot");
      applied = GroovePuterRhythm::quantizedGenerationCommitSerial() != serial;
    } else {
      require(generationTarget() == GenerationTarget::Take && grid.scopedBar() == -1 &&
              grid.take_kept_mask_ == (route == Keep && previous.active ? kLeadBarOne : 0),
              "unexpected TAKE scope");
      first = engine.draftFirstSlot();
      if (session.active) {
        require(session.draft && session.enabledCells() == 0xfffu &&
                first >= 0 && first == session.recipe.firstLocalSlot &&
                session.recipe.genre.harmonicStrategy == graph &&
                session.recipe.genre.recipe == recipe && session.recipe.genre.generativeMode == sc.genre.generativeMode,
                "wrong TAKE draft");
        applied = !previous.active ||
            std::memcmp(session.rerollOrdinal, previous.rerollOrdinal, sizeof session.rerollOrdinal) != 0;
      }
    }
    if (!applied)
      std::cerr << "G " << press << " rejected: " << (gfx.toasts.empty() ? "no status" : gfx.toasts.back()) << '\n';
    for (int j = 0; j < (route == Steps ? 1 : 4); ++j)
      writeBar(out, engine, press, j, first + j, applied);
  }
  out.close();
  return 0;
} catch (const std::exception& error) {
  std::cerr << error.what() << '\n';
  return 1;
}
