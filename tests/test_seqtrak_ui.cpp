#include <cstdlib>
#include "src/ui/pages/synth_sequencer_page.h"
#include "src/ui/seqtrak_editor.h"
#include "src/ui/ui_theme.h"
#include "src/state/undo_owner.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "seqtrak_ui_screen.h"
#include <cassert>
#include <filesystem>
#include <unistd.h>
SerialMock Serial;
SDMock SD;

int main() {
  {
    seqtrak::Snapshot snapshot{};
    snapshot.steps = 16;
    snapshot.count = 1;
    auto& note = snapshot.raw[0];
    auto setNote = [&](int start, int gate) {
      note[0] = start / 128; note[1] = start % 128;
      note[6] = gate / 128; note[7] = gate % 128;
    };
    setNote(60, 480);
    assert(seqtrak::visibleSustainAtStep(snapshot, 0, 0, 1));
    assert(!seqtrak::visibleSustainAtStep(snapshot, 0, 0, 5));
    // A previous-cycle tail crossing the start is visible in the Roll.
    setNote(1860, 240);
    assert(seqtrak::visibleSustainAtStep(snapshot, 0, 0, 0));
    // The renderer only draws the original and its two neighbouring copies.
    // An onset four cycles away is never a visible target.
    setNote(7740, 480);
    assert(!seqtrak::visibleSustainAtStep(snapshot, 0, 0, 1));
    setNote(0, 240);
    assert(seqtrak::visibleSustainAtStep(snapshot, 0, 60, 0));
    setNote(0, 120);
    assert(!seqtrak::visibleSustainAtStep(snapshot, 0, 0, 1));
  }
  const auto out = std::filesystem::absolute("../build/seqtrak-sdl");
  auto dir = (std::filesystem::temp_directory_path() / "gp-seqtrak-XXXXXX").string();
  const auto* created = mkdtemp(dir.data());
  assert(created);
  const std::filesystem::path root(created);
  std::filesystem::current_path(root);
  SD.setRoot(root);
  assert(PatternPagingService::setProjectName("test"));
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine(44100, &storage);
  engine.init();
  auto& scene = engine.sceneManager().currentScene();
  scene.materialSlots[0][0].id = {42};
  Screen screen;
  screen.begin();
  AudioGuard guard{[](void*) {}, [](void*) {}, &engine};
  SynthSequencerPage page(screen, engine, guard, 0);
  auto send = [&](char key, int nav = 0, bool alt = false, bool ctrl = false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = key;
    e.alt = alt;
    e.ctrl = ctrl;
    e.scancode = KeyScanCode(nav);
    assert(page.handleEvent(e));
  };
  auto draw = [&](const char* expected) {
    screen.clear(IGfxColor::Black());
    screen.text.clear();
    page.draw(screen);
    if (screen.text.find(expected) == std::string::npos) {
      std::fprintf(stderr, "expected %s, saw %s\n", expected, screen.text.c_str());
      std::abort();
    }
  };
  // Exercise the unmodified local editor before entering the remote modal.
  engine.setSongMode(false);
  PhraseRuntime::RuntimeSynthEventBuffer local{};
  local.lengthTicks = 384;
  local.count = 3;
  for (int i=0; i<3; ++i) {
    local.events[i].startTick = i*48;
    local.events[i].durationSubticks = 24*16;
    local.events[i].note = 60+i;
  }
  assert(SynthSequencerPage::replaceMelodyFor(engine,guard,0,local));
  draw("MEL");
  screen.capture(out/"local-roll.bmp");
  send('v');
  draw("NOTES");
  screen.capture(out/"local-list.bmp");
  send('v');
  const auto undo = GroovePuterUndo::undoOwner().kind();
  const auto before = engine.currentPhraseBuffer(0);
  auto& editor = seqtrak::editor();
  auto& profile = GroovePuterMidi::midiDeviceProfileRuntime();
  profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::GeneralMidi);
  UIEvent shortcut{}; shortcut.event_type = GROOVEPUTER_KEY_DOWN;
  shortcut.key = 't'; shortcut.alt = true;
  page.handleEvent(shortcut);
  assert(!editor.open());
  profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
  engine.start();
  assert(page.handleEvent(shortcut));
  assert(!editor.open());
  engine.stop();
  assert(page.handleEvent(shortcut));
  assert(editor.open() && editor.current()->localPart == 0);
  send('3');
  send(27);
  assert(!editor.open());
  draw("MEL");
  assert(RuntimePhraseEdit::same(before, engine.currentPhraseBuffer(0)));
  SynthSequencerPage pageB(screen, engine, guard, 1);
  assert(pageB.handleEvent(shortcut));
  assert(editor.current()->localPart == 1);
  UIEvent close{}; close.event_type = GROOVEPUTER_KEY_DOWN; close.key = 27;
  assert(pageB.handleEvent(close));
  assert(page.handleEvent(shortcut));
  assert(editor.current()->localPart == 0);  // linked A overrides the last DX selection
  send('1');
  send(27);
  // Alt+T opens the linked Melody directly from the local editor.
  assert(page.handleEvent(shortcut));
  assert(editor.open());
  for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC, VisualStyle::AMBER}) {
    UI::currentStyle = style;
    draw("SEQTRAK S1");
    screen.capture(out / ("roll-" + std::to_string(int(style)) + ".bmp"));
    send('v');
    draw("T00060");
    screen.capture(out / ("list-" + std::to_string(int(style)) + ".bmp"));
    send('v');
  }
  // Restore a non-explicit chord selection after the earlier bookmark tests.
  send(0, GROOVEPUTER_RIGHT);
  send(0, GROOVEPUTER_LEFT);
  send(0, GROOVEPUTER_RIGHT, true);
  draw("C SELECT NOTE");
  send('c');
  draw("1/3");
  send('c');
  draw("2/3");
  send(0, GROOVEPUTER_RIGHT, true);
  draw("120 > 240");
  screen.capture(out / "draft.bmp");
  send(27);
  draw("DRAFT CANCELLED");
  send(0, GROOVEPUTER_RIGHT, true);
  draw("DRAFT");
  assert(page.handleEvent(shortcut) && editor.open());
  send('\n');
  draw("CHECK");
  page.tick();
  draw("VERIFY");
  assert(page.handleEvent(shortcut) && editor.open());
  page.tick();
  draw("VERIFIED");
  assert(editor.current()->raw[1][6] == 1 && editor.current()->raw[1][7] == 112);
  assert(editor.current()->raw[0][7] == 120);
  for (char part : {'2', '3'}) {
    send(part);
    assert(editor.current()->localPart == part - '1');
    send('v');
    for (int i = 0; i < 2; ++i) {
      send('f');
      send(0, GROOVEPUTER_RIGHT, true);
      draw("DRAFT");
      send('\n');
      page.tick();
      page.tick();
      draw("VERIFIED");
    }
    send('f');
    send('v');
  }
  send('z', 0, false, true);
  send('v', 0, false, true);
  UIEvent external{};
  external.event_type = GROOVEPUTER_APPLICATION_EVENT;
  external.app_event_type = GROOVEPUTER_APP_EVENT_EXTERNAL_CLEAR;
  assert(page.handleEvent(external));
  assert(RuntimePhraseEdit::same(before, engine.currentPhraseBuffer(0)));
  assert(GroovePuterUndo::undoOwner().kind() == undo);
  send('1');
  send('i');
  draw("IMPORT 5 NOTES");
  assert(page.handleEvent(shortcut) && editor.open());
  screen.capture(out / "import.bmp");
  send(27);
  draw("SEQTRAK S1");
  send('i');
  send('\n');
  draw("IMPORTED");
  assert(RuntimePhraseEdit::same(before, engine.currentPhraseBuffer(0)));
  send(27);
  assert(!editor.open());
  assert(GroovePuterUndo::undoOwner().kind()==undo);
  for (int i = 0; i < 50; ++i) {
    editor.enter(engine, guard, 0);
    assert(editor.current());
    send(27);
    assert(!editor.open() && !editor.current());
  }
  page.onExit();
  std::puts("SEQTRAK UI PASS");
}
