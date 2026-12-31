// Exercise the keyboard through the display and real A/B/DX page handlers.
#define main melody_history_fixture_main
#include "test_melody_bar_selection_and_note_settings.cpp"
#undef main
#include "seqtrak_ui_screen.h"
#include "src/state/undo_owner.h"
#include "src/input/looper_project.h"

// Deny only the replacement Melody allocation for one Redo attempt.
static bool refuseMelodyAllocation = false;
void* operator new(std::size_t bytes) {
  if (refuseMelodyAllocation && bytes >= sizeof(Buffer)) throw std::bad_alloc();
  if (void* p = std::malloc(bytes ? bytes : 1)) return p;
  throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

int main() {
  auto temp = (std::filesystem::temp_directory_path() / "gp-edit-history-XXXXXX").string();
  assert(mkdtemp(temp.data()));
  std::filesystem::current_path(temp);
  SD.setRoot(temp);
  GroovePuterPlatform::clearMaterialPublication("history", 0);
  PatternPagingService::setProjectName("history");
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine{44100.0f, &storage};
  engine.init();
  engine.setSongMode(false);
  Screen screen;
  screen.begin();
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(screen, engine, keyboard);
  display.dismissSplash();
  Buffer base{};
  base.lengthTicks = 4 * PhraseRuntime::kTicksPerBar;
  addNote(base, 0, 60, 92, 81, PhraseRuntime::kEventAccent);
  addNote(base, 48, 60, 73, 99, PhraseRuntime::kEventSlide);
  base.events[1].durationSubticks -= 7;
  base.events[1].fx = 2;
  base.events[1].fxParam = 17;
  auto send = [&](UIEvent e) { assert(display.handleEvent(e)); };
  auto ctrl = [&](char c) { send(keyEvent(c, true)); };
  auto fnCtrlZ = [&] {
    auto event = undoEvent();
    event.meta = true;  // Cardputer Fn
    assert(display.handleEvent(event));
  };
  auto right = [&](bool bar = false) { send(scanEvent(GROOVEPUTER_RIGHT, bar)); };
  auto select = [&] { ctrl('b'); right(); right(); };
  auto& owner = GroovePuterUndo::undoOwner();
  auto frame = [&](const char* label, const char* name) {
    screen.text.clear();
    display.update();
    assert(screen.text.find(label) != std::string::npos);
    if (const char* dir = std::getenv("GP_HISTORY_FRAMES"))
      screen.capture(std::string(dir) + "/" + name + ".bmp");
  };
  for (int voice : {0, 1, 2}) {
    display.goToPage(voice == 0 ? WorkflowPages::kSynthA :
                     voice == 1 ? WorkflowPages::kSynthB : WorkflowPages::kDx);
    send(keyEvent('n', false, true));
    auto& scene = engine.sceneManager().currentScene();
    if (voice == 2) *scene.dxMelodies.slots[scene.dx.selected] = base;
    else assert(SynthSequencerPage::replaceMelodyFor(engine, AudioGuard{}, voice, base));
    owner.clear();
    auto live = [&]() -> const Buffer& {
      return voice == 2 ? *scene.dxMelodies.slots[scene.dx.selected]
                        : engine.currentPhraseBuffer(voice);
    };
    auto same = [&](const Buffer& b) { return RuntimePhraseEdit::same(live(), b); };
    if (voice == 1) engine.start();
    select(); ctrl('c'); right(true); ctrl('v');
    const Buffer copied = live();
    assert(copied.count == 4 && copied.events[2].startTick == 384);
    select(); ctrl('x'); right(true); ctrl('v');
    const Buffer moved = live();
    assert(moved.count == 4 && moved.events[2].startTick == 768);
    select(); send(keyEvent('\b'));
    const Buffer erased = live();
    assert(erased.count == 2);
    assert(!std::memcmp(erased.events, base.events, 2 * sizeof(base.events[0])));
    assert(owner.undoDepth() == 3 && owner.redoDepth() == 0);
    auto repeated = undoEvent();
    repeated.repeat = true;
    send(repeated);
    assert(same(erased));

    ctrl('z'); assert(same(moved));
    if (voice == 2) frame("UNDO: MELODY  FN+CTRL+Z REDO", "dx-undo");
    ctrl('z'); assert(same(copied));
    ctrl('z'); assert(same(base));
    ctrl('z'); assert(same(base));
    if (voice == 0) frame("UNDO LIMIT  REDO: FN+CTRL+Z / CTRL+Y", "oldest");
    ctrl('y'); assert(same(copied));
    ctrl(25); assert(same(moved));
    send(scanEvent(GROOVEPUTER_Y, true)); assert(same(erased));
    ctrl('y'); assert(same(erased));
    if (voice == 0) {
      frame("REDO LIMIT", "newest");
      display.goToPage(WorkflowPages::kDrums);
      auto& manager = engine.sceneManager();
      const auto& drums = manager.getCurrentDrumPattern();
      const DrumPatternSet before = drums;
      send(keyEvent('r', false, true));
      right();
      send(keyEvent('\n'));
      const DrumPatternSet applied = drums;
      assert(std::memcmp(&before, &applied, sizeof(before)) != 0);
      assert(owner.undoDepth() == 4);
      ctrl('z');
      assert(!std::memcmp(&before, &drums, sizeof(before)));
      frame("UNDO: DRUMS  FN+CTRL+Z REDO", "drum-undo");
      ctrl('z');  // An A melody cannot be undone on the drum page.
      assert(owner.undoDepth() == 3 && owner.redoDepth() == 1);
      assert(same(erased));
      display.goToPage(WorkflowPages::kSynthA);
      ctrl('z'); assert(same(moved));
      ctrl('z'); assert(same(copied));
      ctrl('z'); assert(same(base));
      assert(owner.undoDepth() == 0 && owner.redoDepth() == 4);
      fnCtrlZ(); assert(same(copied));
      ctrl('y'); assert(same(moved));
      fnCtrlZ(); assert(same(erased));
      display.goToPage(WorkflowPages::kDrums);
      fnCtrlZ();
      assert(!std::memcmp(&applied, &drums, sizeof(applied)));
      assert(owner.undoDepth() == 4 && owner.redoDepth() == 0);
      // Accepting a working melody retires its hidden receipts without
      // touching the newer independent drum operation.
      assert(engine.acceptMaterialWorking(0) == MiniAcid::AcceptResult::Accepted);
      assert(owner.undoDepth() == 1);
      ctrl('z');
      assert(!std::memcmp(&before, &drums, sizeof(before)));
      ctrl('z');  // Single-operation compatibility toggle.
      assert(!std::memcmp(&applied, &drums, sizeof(applied)));
      continue;
    }
    if (voice == 2) {
      // A new edit after Undo must discard the old Redo branch for both keys.
      ctrl('z'); assert(same(moved));
      select(); ctrl('c'); right(true); ctrl('v');
      const Buffer forked = live();
      assert(forked.count == 6 && owner.redoDepth() == 0);
      fnCtrlZ(); assert(same(forked));
      ctrl('y'); assert(same(forked));
      ctrl('z'); assert(same(moved));
      fnCtrlZ(); assert(same(forked));
    }
    if (voice == 1) engine.stop();
    if (voice != 2) assert(engine.acceptMaterialWorking(voice) == MiniAcid::AcceptResult::Accepted);
  }
  assert(owner.hasUndo());
  assert(!engine.loadSceneByName("absent"));
  assert(owner.hasUndo());
  assert(engine.createBlankProject("history_two") == MiniAcid::NewProjectResult::Created);
  assert(!owner.hasUndo());
  display.goToPage(WorkflowPages::kSynthA);
  send(keyEvent('n', false, true));
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Phrase);
  ctrl('z');
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Pattern);
  ctrl('y');
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Phrase);

  // A first DX take must leave no allocated Melody after Undo. A retained
  // empty Melody, by contrast, must still suppress projection from STEPS.
  assert(engine.createBlankProject("dxhistory") == MiniAcid::NewProjectResult::Created);
  auto& scene = engine.sceneManager().currentScene();
  auto& held = scene.dxMelodies.slots[0];
  scene.dx.patterns[0].steps[2] = {72, 99, 14};
  auto transfer = [&] {
    assert(GroovePuterLooper::keepDxTake(engine, 0, std::make_unique<Buffer>(base), AudioGuard{}));
    assert(scene.dxMelodyActive() && RuntimePhraseEdit::same(*held, base));
  };
  assert(!held);
  transfer();
  display.goToPage(WorkflowPages::kDrums);
  ctrl('z');
  assert(owner.undoDepth() == 1 && scene.dxMelodyActive());
  display.goToPage(WorkflowPages::kDx);
  ctrl('z');
  assert(!held && !scene.dxMelodyActive() && scene.dx.patterns[0].steps[2].note == 72);
  assert(engine.saveSceneToStorage());
  const auto revision = GroovePuterState::sceneRevisionSnapshot().currentRevision;
  refuseMelodyAllocation = true;
  ctrl('y');
  refuseMelodyAllocation = false;
  assert(!held && owner.redoDepth() == 1);
  assert(GroovePuterState::sceneRevisionSnapshot().currentRevision == revision);
  ctrl('y');
  assert(scene.dxMelodyActive() && RuntimePhraseEdit::same(*held, base));
  ctrl('z');
  assert(!held);
  assert(engine.loadSceneByName("dxhistory") && !held && !owner.hasUndo());
  send(keyEvent('r', false, true));
  assert(scene.dxMelodyActive() && held->count == 1);
  assert(held->events[0].startTick == 48 && held->events[0].note == 72);

  for (const bool enabled : {false, true}) {
    held = std::make_shared<Buffer>();
    held->lengthTicks = 768;
    engine.setDxMelodyActive(enabled);
    transfer();
    const auto sharedTake = held;  // A linked variation still owns this snapshot.
    ctrl('z');
    assert(RuntimePhraseEdit::same(*sharedTake, base));
    assert(held && held->count == 0 && held->lengthTicks == 768);
    assert(scene.dxMelodyActive() == enabled);
    ctrl('y');
    assert(scene.dxMelodyActive() && RuntimePhraseEdit::same(*held, base));
  }
}
