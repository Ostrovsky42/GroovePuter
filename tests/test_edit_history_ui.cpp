// Exercise the keyboard through the display and real A/B/DX page handlers.
#define main melody_history_fixture_main
#include "test_melody_bar_selection_and_note_settings.cpp"
#undef main
#include "seqtrak_ui_screen.h"
#include "src/state/undo_owner.h"

int main() {
  char temp[] = "/tmp/gp-edit-history-XXXXXX";
  assert(mkdtemp(temp));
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
    ctrl('z'); assert(same(copied));
    ctrl('z'); assert(same(base));
    ctrl('z'); assert(same(base));
    if (voice == 0) frame("UNDO LIMIT", "oldest");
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
      ctrl('z');  // An A melody cannot be undone on the drum page.
      assert(owner.undoDepth() == 3 && owner.redoDepth() == 1);
      assert(same(erased));
      display.goToPage(WorkflowPages::kSynthA);
      ctrl('z'); assert(same(moved));
      ctrl('y'); assert(same(erased));
      display.goToPage(WorkflowPages::kDrums);
      ctrl('y');
      assert(!std::memcmp(&applied, &drums, sizeof(applied)));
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
}
