// GENRE, one session per process. capture_m3.py runs this in an empty directory.
// The first 13 fields are the original 0.9.65 M2 audit TSV format.
#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#if defined(__unix__) || defined(__APPLE__)
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/dsp/miniacid_engine.h"
#include "src/dsp/wav_header.h"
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

// Verify the *selected* runtime buffers as playback advances. Preparing a
// projection from the slots alone would not catch a stale draft or wrong row.
void verifyPlayback(MiniAcid& engine, int slot) {
  const auto& sc = engine.sceneManager().currentScene();
  constexpr int size = Bank<SynthPattern>::kPatterns;
  for (int v = 0; v < 2; ++v) {
    const auto& part = v ? sc.synthBBanks[slot / size].patterns[slot % size]
                         : sc.synthABanks[slot / size].patterns[slot % size];
    PhraseRuntime::RuntimePatternEventBuffer expected{};
    require(engine.preparePatternRuntimeEvents(v, part, expected), "cannot project playback");
    const auto& active = engine.activePatternRuntimeEvents(v);
    require(active.count == expected.count && active.onsetMask == expected.onsetMask &&
            std::memcmp(active.events, expected.events, expected.count * sizeof(expected.events[0])) == 0,
            "active synth events differ from the captured bar");
  }
}

void renderClip(MiniAcid& engine, unsigned press, int first, bool draft, bool solo) {
  require(!engine.isPlaying() && engine.draftFirstSlot() == (draft ? first : -1),
          "unexpected preview source");
  if (solo) {
    for (int i = 0; i < static_cast<int>(VoiceId::Count); ++i)
      engine.setTrackMuted(i, i != static_cast<int>(VoiceId::SynthB));
  }
  WavHeader header;
  static_assert(sizeof(header) == 44);
  header.sample_rate = kSampleRate;
  header.byterate = header.sample_rate * header.block_align;
  const size_t frames = std::lround(960.0 * kSampleRate / engine.bpm());
  header.data_size = frames * header.block_align;
  header.overall_size = header.data_size + 36;
  const auto name = "G0" + std::to_string(press) + (solo ? "-solo.wav" : "-mix.wav");
  require(!std::filesystem::exists(name), "audio file already exists");
  std::ofstream file(name, std::ios::binary);
  file.exceptions(std::ios::failbit | std::ios::badbit);
  file.write(reinterpret_cast<const char*>(&header), sizeof(header));
  engine.start();
  int previous = -1;
  int16_t block[128];
  for (size_t pos = 0; pos < frames;) {
    // START advances before the first sample. At fractional bar lengths (e.g.
    // 116 BPM), rounding to the nearest frame can reach the next downbeat
    // on the very last sample. Check that boundary separately.
    const size_t remaining = frames - pos;
    const auto n = std::min<size_t>(128, draft && remaining > 1 ? remaining - 1 : remaining);
    engine.generateAudioBuffer(block, n);
    const int bar = draft ? engine.draftBar() : 0;
    if (bar != previous && !(previous == 3 && bar == 0 && remaining == 1)) {
      require(bar == previous + 1, "draft playback skipped or repeated a bar");
      verifyPlayback(engine, first + bar);
      previous = bar;
    }
    file.write(reinterpret_cast<const char*>(block), n * sizeof(block[0]));
    pos += n;
  }
  engine.stop();
  file.close();
  require(previous == (draft ? 3 : 0), "incomplete playback");
}

// This offline probe is single-threaded. Each child inherits the exact same
// accepted G, FX/voice phases and RNG. Neither START nor mutes reach the
// original session. Never regenerate a take to produce its second stem.
void listen(MiniAcid& engine, unsigned press, int first, bool draft) {
#if defined(__unix__) || defined(__APPLE__)
  for (bool solo : {false, true}) {
    const pid_t child = fork();
    require(child >= 0, "cannot snapshot accepted take");
    if (child == 0) {
      try {
        renderClip(engine, press, first, draft, solo);
        _exit(0);
      } catch (const std::exception& error) {
        std::cerr << "G" << press << ": " << error.what() << '\n';
        _exit(1);
      }
    }
    int status = 0;
    pid_t result;
    do { result = waitpid(child, &status, 0); } while (result < 0 && errno == EINTR);
    require(result == child && WIFEXITED(status) && WEXITSTATUS(status) == 0,
            "cannot render accepted take");
  }
#else
  throw std::runtime_error("--listen requires a POSIX host");
#endif
}
}  // namespace

int main(int argc, char** argv) try {
  using namespace GroovePuterState;
  const bool audio = argc == 10 && std::strcmp(argv[9], "--listen") == 0;
  require(argc == 9 || audio, "usage: m3_series mode recipe level route count graph seed density [--listen]");
  const auto mode = static_cast<GenerativeMode>(number(argv[1], 0, 15));
  const auto recipe = number(argv[2], 0, 43);
  const auto level = static_cast<GroovePuterRhythm::RealizationLevel>(number(argv[3], 1, 3) - 1);
  const auto route = number(argv[4], 0, Keep);
  require(route == Steps || route >= Open, "unknown route");
  const auto count = number(argv[5], 1, audio ? 8 : 65535);
  const auto graph = number(argv[6], 0, 1);
  const auto seed = number(argv[7], 0, UINT32_MAX);
  const auto density = static_cast<GenerationLiveliness>(number(argv[8], 0, 2));
  require(!std::filesystem::exists("out.tsv"), "run in a new temporary directory");
  SD.setRoot(std::filesystem::current_path());
  require(PatternPagingService::setProjectName("gen_probe_genre"), "project init failed");
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine(audio ? kSampleRate : 44100, &storage);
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
  // Keep the original event format comparable to M2. A separate record
  // identifies each published TAKE draw, including all unchanged lanes.
  std::ofstream draws;
  if (route != Steps) {
    draws.exceptions(std::ios::failbit | std::ios::badbit);
    draws.open("draws.tsv");
  }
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
    if (route != Steps) {
      draws << press;
      for (uint32_t ordinal : session.rerollOrdinal) draws << '\t' << ordinal;
      draws << '\n';
    }
    if (!applied)
      std::cerr << "G " << press << " rejected: " << (gfx.toasts.empty() ? "no status" : gfx.toasts.back()) << '\n';
    for (int j = 0; j < (route == Steps ? 1 : 4); ++j)
      writeBar(out, engine, press, j, first + j, applied);
    if (audio) {
      out.flush();
      require(applied, "cannot audition a rejected G");
      listen(engine, press, first, route != Steps);
    }
  }
  out.close();
  if (draws.is_open()) draws.close();
  return 0;
} catch (const std::exception& error) {
  std::cerr << error.what() << '\n';
  return 1;
}
