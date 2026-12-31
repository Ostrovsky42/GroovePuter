// Exercise real display routing, including Ctrl chords and the DX project owner.
#define main melody_bar_fixture_main
#include "test_melody_bar_selection_and_note_settings.cpp"
#undef main
#include "seqtrak_ui_screen.h"

int main() {
  char temp[] = "/tmp/gp-melody-range-XXXXXX";
  assert(mkdtemp(temp));
  std::filesystem::current_path(temp);
  SD.setRoot(temp);
  GroovePuterPlatform::clearMaterialPublication("range", 0);
  PatternPagingService::setProjectName("range");
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine{44100.0f, &storage};
  engine.init();
  engine.setSongMode(false);
  engine.setBpm(70);  // known playhead positions for the captured frames
  engine.sceneManager().currentScene().generatorParams.scaleRoot = 0;
  engine.sceneManager().currentScene().generatorParams.scale = DORIAN;
  Screen screen;
  screen.begin();
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(screen, engine, keyboard);
  display.dismissSplash();
  Buffer base{};
  base.lengthTicks = 4 * PhraseRuntime::kTicksPerBar;
  addNote(base, 0, 62);  // tail overlaps the range from the left
  addNote(base, 27, 60, 97, 81, PhraseRuntime::kEventAccent);
  addNote(base, 27, 64, 101, 99, PhraseRuntime::kEventSlide);
  addNote(base, 27, 67);
  addNote(base, 27, 69);
  addNote(base, 27, 70);
  addNote(base, 75, 62, 77);
  base.events[6].durationSubticks += 7;
  base.events[6].fx = 2;
  base.events[6].fxParam = 17;
  addNote(base, 96, 64);
  addNote(base, 144, 65);
  addNote(base, 192, 67);
  addNote(base, 264, 60);
  addNote(base, 370, 65);
  const auto send = [&](UIEvent e) { assert(display.handleEvent(e)); };
  const auto key = [&](char c, bool ctrl = false) { send(keyEvent(c, ctrl)); };
  const auto arrow = [&](KeyScanCode k, int times = 1, bool ctrl = false) {
    while (times--) send(scanEvent(k, ctrl));
  };
  const auto zoom = [&] { auto e = keyEvent('j'); e.shift = true; send(e); };
  const char* track = "";
  const auto frame = [&](const char* name, const char* label) {
    for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
      UI::currentStyle = style;
      UI::showToast("", 0);
      screen.text.clear();
      screen.outlines.clear();
      screen.fills.clear();
      display.update();
      if (const char* dir = std::getenv("GP_MELODY_FRAMES")) {
        const auto prefix = style == VisualStyle::MINIMAL ? "/clean-" : "/cyber-";
        screen.capture(std::string(dir) + prefix + track + name + ".bmp");
      }
      if (screen.text.find(label) == std::string::npos) std::fprintf(stderr, "%s\n", screen.text.c_str());
      assert(screen.text.find(label) != std::string::npos);
      // Assert the actual frame, not just its label. Grid x=16, 14px per
      // 1/16 at zoom one. Both themes get the same geometry.
      const auto fill = [&](int x, int width, int height) {
        return std::any_of(screen.fills.begin(), screen.fills.end(), [&](auto f) {
          return f.x == x && f.w == width && f.h == height && f.y >= 35 && f.y + height <= 107;
        });
      };
      if (!std::strcmp(name, "block")) {
        assert(fill(30, 42, 1) && fill(30, 1, 31) && fill(71, 1, 31));
        assert(screen.text.find("B1.02-1.04") != std::string::npos);
      }
      if (!std::strcmp(name, "bar")) assert(fill(16, 224, 1) && fill(239, 1, 71));
      if (!std::strcmp(name, "copy") || !std::strcmp(name, "destination"))
        assert(fill(30, 3, 1) && fill(35, 3, 1) && !fill(30, 42, 1));
    }
  };
  for (int voice : {0, 1, 2}) {
    track = voice == 2 ? "dx-" : voice == 1 ? "b-" : "a-";
    display.goToPage(voice == 0 ? WorkflowPages::kSynthA :
                     voice == 1 ? WorkflowPages::kSynthB : WorkflowPages::kDx);
    send(keyEvent('n', false, true));
    auto& scene = engine.sceneManager().currentScene();
    if (voice == 2) *scene.dxMelodies.slots[scene.dx.selected] = base;
    else assert(SynthSequencerPage::replaceMelodyFor(engine, AudioGuard{}, voice, base));
    const auto live = [&]() -> const Buffer& {
      return voice == 2 ? *scene.dxMelodies.active(scene.dx.selected) : engine.currentPhraseBuffer(voice);
    };
    const auto same = [&] { assert(RuntimePhraseEdit::same(live(), base)); };
    {
      frame("before", "CTRL+B");
      key('a', true);
      frame("bar", "BAR 1/4 ALL");
      send(keyEvent('e', false, true));
      frame("settings", "BAR 1");
      key(27);
      key(27);
    }
    arrow(GROOVEPUTER_RIGHT);
    const auto select = [&] {
      key('b', true);
      arrow(GROOVEPUTER_RIGHT, 2);
      arrow(GROOVEPUTER_UP, 4);
      same();
    };
    select();
    {
      frame("block", "3 NOTES");
      send(keyEvent('j', false, true)); frame("zoom2", "SNAP 1/16 Z2");
      zoom(); frame("zoom4", "3 NOTES");
      zoom();
    }
    key('c', true);
    frame("copy", "COPY");
    arrow(GROOVEPUTER_RIGHT, 1, true);
    {
      frame("destination", "PASTE");
      zoom(); frame("both", "PASTE"); zoom(); zoom();
    }
    same();
    key('v', true);
    assert(live().count == base.count + 3);
    for (unsigned i = 0; i < base.count; ++i)
      assert(!std::memcmp(&live().events[i], &base.events[i], sizeof(base.events[i])));
    int index = base.count;
    for (auto i : {1, 2, 6}) {
      auto expected = base.events[i];
      expected.startTick += 384;
      assert(!std::memcmp(&live().events[index++], &expected, sizeof(expected)));
    }
    frame("pasted", "BAR 2/4");
    send(undoEvent());
    same();
    arrow(GROOVEPUTER_LEFT, 1, true);

    // Frozen move is a preview. Cancel, wrong commands and same destination
    // leave every field intact, including subtick gate and FX.
    select(); key('x', true); key('v', true); same();
    arrow(GROOVEPUTER_RIGHT, 1, true); key('\b'); key('d'); key('\n'); same();
    key(27); same();
    select(); arrow(GROOVEPUTER_UP, 1, true);
    Buffer raised = base;
    for (int i : {1, 2, 6}) ++raised.events[i].note;
    assert(RuntimePhraseEdit::same(live(), raised));
    send(undoEvent()); same();

    select(); key('a'); same(); // C4 would collide with the D4 sustain
    key('z');
    Buffer lower = base;
    lower.events[1].note = 58;
    lower.events[2].note = 63;
    lower.events[6].note = 60;
    assert(RuntimePhraseEdit::same(live(), lower));
    send(undoEvent()); same();
    select(); key('s');
    Buffer octave = base;
    for (int i : {1, 2, 6}) octave.events[i].note += 12;
    assert(RuntimePhraseEdit::same(live(), octave));
    send(undoEvent()); same();

    select(); key('\b');
    assert(live().count == base.count - 3);
    int kept = 0;
    for (int i = 0; i < base.count; ++i)
      if (i != 1 && i != 2 && i != 6)
        assert(!std::memcmp(&live().events[kept++], &base.events[i], sizeof(base.events[i])));
    send(undoEvent()); same();

    // The same display route in PLAY, including an actual transport-boundary
    // frame and one with the playhead inside the box.
    select();
    auto playhead = [&] {
      return voice == 2 ? engine.dxMelodyTick(base.lengthTicks) : engine.currentPhrasePlayTick(voice);
    };
    engine.start();
    assert(engine.advanceStartPhase(1) == 1);
    int16_t samples[128]{};
    engine.generateAudioBuffer(samples, 1);
    {
      assert(playhead() == 24);
      frame("play-edge", "3 NOTES");
      for (int i = 0; i < 160; ++i) engine.generateAudioBuffer(samples, 64);
      const int tick = playhead();
      assert(tick > 24 && tick < 96);
      frame("play-inside", "3 NOTES");
    }
    key('x', true);
    arrow(GROOVEPUTER_RIGHT, 1, true);
    arrow(GROOVEPUTER_DOWN);
    frame("move", "MOVE");
    same();
    key('v', true);
    assert(live().count == base.count);
    int n = 0;
    for (int i = 0; i < base.count; ++i)
      if (i != 1 && i != 2 && i != 6)
        assert(!std::memcmp(&live().events[n++], &base.events[i], sizeof(base.events[i])));
    for (int i : {1, 2, 6}) {
      auto expected = base.events[i];
      expected.startTick += 384;
      --expected.note;
      assert(!std::memcmp(&live().events[n++], &expected, sizeof(expected)));
    }
    send(undoEvent()); same();
    engine.stop();

    // Last bar, no onsets. No empty paste, accidental whole-bar delete or
    // wrap. Cancel returns to the original cursor.
    arrow(GROOVEPUTER_RIGHT, 2, true);
    key('b', true); key('c', true); key('\b'); same(); key(27);
    arrow(GROOVEPUTER_LEFT, 3, true);
    select();
    arrow(GROOVEPUTER_RIGHT, 1, true);
    arrow(GROOVEPUTER_UP, 12);
    frame("scroll", "BLOCK");
    key(27);
    same();
    // A newer edit invalidates the preview, including when no draw has
    // occurred yet. Never overwrite a changed source from the frozen snapshot.
    select(); key('c', true); arrow(GROOVEPUTER_RIGHT, 1, true);
    auto& updated = voice == 2 ? *scene.dxMelodies.slots[scene.dx.selected]
                               : engine.currentPhraseBuffer(voice);
    updated.events[4].velocity = 12;
    const Buffer changed = updated;
    key('v', true);
    assert(RuntimePhraseEdit::same(live(), changed));
    updated = base;
    if (voice != 2) assert(engine.acceptMaterialWorking(voice) == MiniAcid::AcceptResult::Accepted);
  }
  assert(engine.saveSceneToStorage());
  assert(engine.loadSceneByName("default"));
  for (int voice : {0, 1, 2}) {
    display.goToPage(voice == 0 ? WorkflowPages::kSynthA :
                     voice == 1 ? WorkflowPages::kSynthB : WorkflowPages::kDx);
    const auto& scene = engine.sceneManager().currentScene();
    // DX may detach a shared scene slot on the first edit after load.
    const auto current = [&] { return voice == 2 ? scene.dxMelodies.active(scene.dx.selected)
                                                 : engine.readableWorkingMelody(voice); };
    const auto* loaded = current();
    assert(loaded && loaded->count == base.count);
    const Buffer before = *loaded;
    arrow(GROOVEPUTER_LEFT, 2);
    arrow(GROOVEPUTER_RIGHT);
    key('b', true); arrow(GROOVEPUTER_RIGHT, 2); arrow(GROOVEPUTER_UP, 4);
    key('c', true); arrow(GROOVEPUTER_RIGHT, 1, true); key('v', true);
    assert(current()->count == before.count + 3);
    send(undoEvent());
    assert(RuntimePhraseEdit::same(*current(), before));
  }
  std::filesystem::current_path("/");
  std::filesystem::remove_all(temp);
}
