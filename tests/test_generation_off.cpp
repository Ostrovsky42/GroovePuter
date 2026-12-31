// Product build, no legacy-generator opt-in. Exercise the page owners with
// the real SDL renderer and then bypass them via the engine command APIs.
#include <cassert>
#include <cstring>
#include <filesystem>
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/dsp/musical_development.h"
#include "src/state/generation_access.h"
#include "src/state/phrase_generation_request_state.h"
#include "src/input/looper.h"
#include "src/ui/pages/perform_page.h"
#include "src/generation/migration/strong_rhythm_live_bridge.h"
#include "src/input/call_response_listener.h"
#include "src/input/performance_keyboard.h"
#include "src/state/scene_revision.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/pages/material_take.h"
#include "src/ui/pages/synth_sequencer_page.h"
#include "src/ui/pages/take_grid.h"
#include "seqtrak_ui_screen.h"

SerialMock Serial;
SDMock SD;

int main() {
  using namespace WorkflowPages;
  namespace R = GroovePuterRhythm;
  namespace State = GroovePuterState;
  assert(!State::legacyGenerationAllowed());
  SD.setRoot(std::filesystem::current_path());
  assert(PatternPagingService::setProjectName("off"));
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine(44100, &storage);
  engine.init();
  engine.setSongMode(false);
  engine.setBpm(100);
  auto& scene = engine.sceneManager().currentScene();
  auto& manager = engine.sceneManager();
  // A real accepted Pattern has a persistent material ID for NEXT.
  scene.materialSlots[0][0].id = GroovePuterMaterial::MaterialId{1};
  manager.editCurrentSynthPattern(0).steps[7].note = 45;
  manager.editCurrentDrumPattern().voices[0].steps[5].hit = true;
  Screen screen;
  screen.begin();
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(screen, engine, keyboard);
  display.setAudioGuard(AudioGuard{[](void*) {}, [](void*) {}, &engine});
  display.dismissSplash();
  auto send = [&](char c, bool ctrl = false, bool alt = false,
                  KeyScanCode scan = GROOVEPUTER_NO_SCANCODE) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = c;
    e.ctrl = ctrl;
    e.alt = alt;
    e.scancode = scan;
    return display.handleEvent(e);
  };
  auto unchanged = [&](auto command) {
    // Compare the object representation of the same resident scene: also
    // catches touching another slot, changing the tempo or persisting a mode.
    unsigned char before[sizeof(Scene)];
    std::memcpy(before, &scene, sizeof scene);
    const auto revision = State::sceneRevisionSnapshot().currentRevision;
    const auto target = State::generationTarget();
    const auto page = display.currentPageIndex();
    const auto playing = engine.isPlaying();
    const auto source = engine.currentSequencedSource(0);
    const auto song = engine.songModeEnabled();
    const auto undo = GroovePuterUndo::undoOwner().committedRevision();
    command();
    assert(!std::memcmp(before, &scene, sizeof scene));
    assert(engine.isPlaying() == playing && engine.songModeEnabled() == song);
    assert(engine.bpm() == 100 && display.currentPageIndex() == page);
    assert(engine.currentSequencedSource(0) == source);
    assert(!engine.hasPendingMaterial(0) && !engine.hasPendingMaterial(1));
    assert(!R::hasPendingQuantizedGeneration(engine));
    assert(!TakeUi::grid.take_session_.active && State::generationTarget() == target);
    assert(State::sceneRevisionSnapshot().currentRevision == revision);
    assert(GroovePuterUndo::undoOwner().committedRevision() == undo);
  };
  auto blocked = [&](char key, bool ctrl = false, bool alt = false,
                     KeyScanCode scan = GROOVEPUTER_NO_SCANCODE) {
    std::fprintf(stderr, "page=%d key=%d ctrl=%d alt=%d\n",
                 display.currentPageIndex(), int(key), ctrl, alt);
    UI::showToast("", 0);
    unchanged([&] { assert(send(key, ctrl, alt, scan)); });
    screen.text.clear();
    UI::drawToast(screen);
    assert(screen.text.find("GENERATION OFF") != std::string::npos);
    screen.text.clear();
    display.update();
  };
  auto nav = [&](KeyScanCode code) { assert(send(0, false, false, code)); };
  auto grid = [&] {
    UIEvent e{};
    e.event_type = GROOVEPUTER_APPLICATION_EVENT;
    e.app_event_type = GROOVEPUTER_APP_EVENT_CYCLE_GRID;
    assert(display.handleEvent(e));
  };
  display.goToPage(kGenre);
  assert(send(0, false, false, GROOVEPUTER_RIGHT));  // browse a different profile
  blocked('g');
  scene.genre.regenerateOnApply = true;  // old project, includes tempo change
  scene.genre.applyTempoOnApply = true;
  blocked('\r');
  blocked('n');
  State::cycleGenerationTarget();
  blocked('g');
  State::selectTakeTarget();
  blocked('g');
  State::cycleGenerationTarget();
  // An old APPLY setting cannot regenerate or send sound. Switch it
  // explicitly to Profile Only. Key and scale are direct manual edits.
  assert(send('m') && !scene.genre.regenerateOnApply && !scene.genre.applyTempoOnApply);
  const auto tonic = scene.generatorParams.scaleRoot;
  const auto scale = scene.generatorParams.scale;
  for (int i = 0; i < 4; ++i) nav(GROOVEPUTER_DOWN);
  nav(GROOVEPUTER_RIGHT);
  assert(scene.generatorParams.scaleRoot != tonic);
  assert(send('m') && scene.generatorParams.scale != scale);
  const auto target = State::generationTarget();
  const int voice = State::melodyTargetVoice();
  const auto bars = State::requestedPhraseBars();
  nav(GROOVEPUTER_TAB);
  nav(GROOVEPUTER_RIGHT);
  nav(GROOVEPUTER_DOWN);
  nav(GROOVEPUTER_LEFT);
  assert(State::melodyTargetVoice() != voice && State::requestedPhraseBars() != bars);
  assert(State::generationTarget() == target);
  blocked('g');
  blocked('\r');
  nav(GROOVEPUTER_TAB);
  assert(display.currentPageIndex() == kFeel);
  nav(GROOVEPUTER_DOWN);
  const auto swing = scene.feel.swingPct;
  nav(GROOVEPUTER_RIGHT);
  assert(scene.feel.swingPct != swing);
  display.goToPage(kPhraseCore);
  blocked('g');
  display.goToPage(kPhrase);
  blocked('g');
  blocked('d');
  display.goToPage(kArrange);
  blocked('g');
  blocked('g');
  assert(send(0, true, false, GROOVEPUTER_DOWN));  // extend SONG selection
  blocked('g', false, true);
  nav(GROOVEPUTER_ESCAPE);
  blocked('j');
  blocked('j', false, true);
  // FORM inserts rows referring to existing slots only.
  auto& song = scene.songs[engine.activeSongSlot()];
  song = Song{};
  song.length = 1;
  song.positions[0].patterns[0] = 0;
  song.positions[0].patterns[1] = 0;
  song.positions[0].patterns[2] = 0;
  const auto source = scene;
  assert(send('f') && send('3') && send('g'));
  assert(song.length == 17);
  assert(!std::memcmp(source.synthABanks, scene.synthABanks, sizeof scene.synthABanks));
  assert(!std::memcmp(source.synthBBanks, scene.synthBBanks, sizeof scene.synthBBanks));
  assert(!std::memcmp(source.drumBanks, scene.drumBanks, sizeof scene.drumBanks));
  display.goToPage(kDrums);
  blocked('g');
  blocked(0, false, false, GROOVEPUTER_G);
  blocked('g', true);
  blocked('g', false, true);
  blocked('g', true, true);
  // The SDL Ctrl+G / hardware Aa action opens the browser. Inside it G and
  // Alt+G navigate groups and Enter copies a rhythm selected by hand.
  grid();
  unchanged([&] { assert(send('g') && send('g', false, true)); });
  auto drums = manager.getCurrentDrumPattern();
  assert(send('\r'));
  assert(std::memcmp(&drums, &manager.getCurrentDrumPattern(), sizeof drums));
  for (int page : {kSynthA, kSynthB, kDx}) {
    display.goToPage(page);
    blocked('g');
    if (page != kDx) {
      blocked('g', false, true);
      blocked('d');
      blocked('d', false, true);
    }
  }
  display.goToPage(kSynthA);
  assert(send('n'));
  const auto original = manager.getCurrentSynthPattern(0);
  assert(send('g'));
  assert(std::memcmp(&original, &manager.getCurrentSynthPattern(0), sizeof original));
  assert(send('n'));

  for (bool play : {false, true}) {
    if (play) engine.start();
    blocked('g');
    unchanged([&] {
      engine.randomize303Pattern(0);
      engine.randomize303Pattern(1);
      engine.randomizeDrumVoice(1);
      engine.randomizeDrumPatternChaos();
      engine.randomizeDrumPattern();
      engine.regeneratePatternsWithGenre();
      R::regenerateWithStrongRhythmMigration(engine);
      R::regenerateDrumsWithStrongRhythmMigration(engine);
      R::regeneratePhraseAuditionWithProbe(engine);
      assert(R::regenerateWithQuantizedCommit(engine, scene.genre, engine.grooveboxMode(),
                                               true, 144) == R::QuantizedGenerationResult::Failed);
      assert(R::regenerateSynthWithQuantizedCommit(engine, 0) == R::QuantizedGenerationResult::Failed);
      const char* name = "stale";
      using Next = MiniAcid::NextPrepareResult;
      assert(engine.developStepVariation(0, name) == Next::UnsupportedCurrentState);
      assert(name == nullptr);
      GroovePuterDevelopment::DevelopmentRequest request{};
      assert(engine.developWorkingMaterial(0, request) == Next::UnsupportedCurrentState);
      assert(engine.growWorkingMaterial(0, 4, GroovePuterDevelopment::GrowthMode::Develop,
                                        request) == Next::UnsupportedCurrentState);
      auto guard = [](auto&& operation) { operation(); };
      GroovePuterMaterial::TakeRerollSession draft{};
      using Status = GeneratedPhraseSong::TakeRerollStatus;
      assert(GeneratedPhraseSong::beginTakeDraft(engine, draft, scene.genre, guard) != Status::Applied);
      assert(!draft.active && engine.draftFirstSlot() < 0);
      assert(!GeneratedPhraseSong::generate(engine, 4, 18, guard));
      assert(!GeneratedPhraseSong::generateCycle(engine, guard));
      assert(!generateMaterialTakeAtRow(engine, {}, 0, 4).ok);
      assert(SynthSequencerPage::generateMelodyFor(engine, {}, 0));
    });
  }
  int16_t samples[256]{};
  for (int i = 0; i < 1000; ++i) engine.generateAudioBuffer(samples, 256);
  assert(!R::hasPendingQuantizedGeneration(engine) && !engine.hasPendingMaterial(0));
  engine.stop();
  assert(send('r', false, true));
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Phrase);
  const auto notes = engine.currentPhraseBuffer(0);
  blocked('g');
  blocked('g', false, true);
  unchanged(grid);
  assert(RuntimePhraseEdit::same(notes, engine.currentPhraseBuffer(0)));

  // Rejecting HELPER must not panic-stop an armed manual loop.
  PerformPage perform(screen, engine, keyboard);
  perform.onEnter(0);
  auto performKey = [&](char key, KeyScanCode scan = GROOVEPUTER_NO_SCANCODE) {
    UIEvent event{};
    event.event_type = GROOVEPUTER_KEY_DOWN;
    event.key = key;
    event.scancode = scan;
    assert(perform.handleEvent(event));
  };
  for (int i = 0; i < 5; ++i) performKey('\t');
  for (int i = 0; i < PerformPage::kPartnerRowFirst; ++i) performKey(0, GROOVEPUTER_DOWN);
  auto& loop = GroovePuterLooper::looper();
  using Loop = GroovePuterLooper::Looper;
  assert(loop.recDub() == Loop::Result::Done && loop.state() == Loop::State::Armed);
  UI::showToast("", 0);
  performKey('\r');
  screen.text.clear();
  UI::drawToast(screen);
  assert(screen.text.find("GENERATION OFF") != std::string::npos);
  auto& helper = GroovePuterCallResponse::callResponseListener();
  const auto replyBars = helper.answerBars();
  const auto replyChannel = helper.answerChannel();
  performKey(0, GROOVEPUTER_DOWN);
  performKey(0, GROOVEPUTER_RIGHT);
  performKey(0, GROOVEPUTER_DOWN);
  performKey('\r');
  assert(helper.answerBars() == replyBars && helper.answerChannel() == replyChannel);
  assert(loop.state() == Loop::State::Armed);
  assert(loop.recDub() == Loop::Result::Done);
  using Listener = GroovePuterCallResponse::CallResponseListener;
  Listener listener;
  for (auto mode : {Listener::Mode::Answer, Listener::Mode::Duet, Listener::Mode::Loop}) {
    listener.setMode(mode);
    listener.onPerformanceInputNote(true, 0, 60, 100);
    assert(!listener.enabled() && !listener.answering());
  }

  // REPEAT duplicates the user's phrase exactly. Only DEVELOP is generative.
  GroovePuterDevelopment::DevelopmentResult repeated{};
  assert(engine.growWorkingMaterial(0, 2, GroovePuterDevelopment::GrowthMode::Repeat,
                                    {}, &repeated) == MiniAcid::NextPrepareResult::Prepared);
  assert(repeated.success && repeated.candidate.count == notes.count * 2);

  // Exercise a populated bank last. Preserve all empty-project checks above.
  if (engine.hasPendingMaterial(0)) assert(engine.cancelNextMaterial(0));
  display.goToPage(kPhraseCore);
  // CAP belongs to the manual bank, not to the generator's request or the
  // last saved slot. Make the three lengths different on purpose.
  State::setRequestedPhraseBars(8);
  auto& captureSong = scene.songs[engine.activeSongSlot()];
  captureSong = Song{};
  captureSong.length = 1;
  captureSong.positions[0].patterns[0] = 0;
  auto bank = [&](const char* capture, const char* action) {
    UI::showToast("", 0);
    screen.text.clear();
    display.update();
    std::fprintf(stderr, "PHRASE %s: %s / %s\n", engine.isPlaying() ? "PLAY" : "STOP",
                 capture, UI::publishedShellInfoRight());
    assert(screen.text.find(capture) != std::string::npos);
    assert(screen.text.find("NEW") == std::string::npos);
    assert(!std::strcmp(UI::publishedShellInfoLeft(), "ENT CAPTURE"));
    assert(!std::strcmp(UI::publishedShellInfoRight(), action));
    assert(State::requestedPhraseBars() == 8);
  };
  bank("CAP 4B MAIN  P:B", "P PARENT");
  nav(GROOVEPUTER_DOWN);
  nav(GROOVEPUTER_DOWN);
  assert(send('r'));
  assert(send('\r'));
  nav(GROOVEPUTER_UP);
  assert(send('r') && send('p'));
  bank("CAP 2B BREAK  P:C", "W INSERT");
  assert(screen.text.find("A VAR\n") != std::string::npos);
  assert(screen.text.find("1 BAR\n") != std::string::npos);
  assert(screen.text.find("TO A2\n") != std::string::npos);
  blocked('g');
  engine.start();
  blocked('g');
  bank("CAP 2B BREAK  P:C", "W INSERT");
  assert(screen.text.find("TO A2\n") != std::string::npos);
  display.goToPage(kPhrase);
  blocked('g');
  engine.stop();
  blocked('g');
  blocked('d');
}
