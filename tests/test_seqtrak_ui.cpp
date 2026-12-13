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
  assert(editor.current()->localPart == 2);
  send('1');
  send(27);
  send('\t', 0, true);
  send('\n');
  send(0, GROOVEPUTER_UP);
  draw("SEQTRAK MELODY");
  send('\n');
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
  send(0, GROOVEPUTER_RIGHT, true);
  draw("C SELECT NOTE");
  send('c');
  draw("2/3");
  send(0, GROOVEPUTER_RIGHT, true);
  draw("120 > 240");
  screen.capture(out / "draft.bmp");
  send(27);
  draw("DRAFT CANCELLED");
  send(0, GROOVEPUTER_RIGHT, true);
  draw("DRAFT");
  send('\n');
  draw("CHECK");
  page.tick();
  draw("VERIFY");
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
