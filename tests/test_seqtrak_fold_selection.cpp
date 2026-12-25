#define main seqtrak_existing_device_ui_main
#include "test_seqtrak_device_ui.cpp"
#undef main

int main() {
  setenv("SDL_VIDEODRIVER", "offscreen", 1);
  setenv("SDL_AUDIODRIVER", "dummy", 1);
  char dir[] = "/tmp/gp-seqtrak-fold-XXXXXX";
  assert(mkdtemp(dir));
  std::filesystem::current_path(dir);
  SD.setRoot(dir);
  assert(PatternPagingService::setProjectName("fold"));
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine{44100, &storage};
  engine.init();
  auto& gen = engine.sceneManager().currentScene().generatorParams;
  gen.scaleRoot = 0;
  gen.scale = static_cast<ScaleType>(GroovePuterRhythm::kScaleMajor);
  AudioGuard guard{[](void*) {}, [](void*) {}, &engine};
  GroovePuterMidi::midiDeviceProfileRuntime().applyProfile(
      GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
  auto& editor = seqtrak::editor();
  auto& reader = deviceReader();
  Device peer;
  peer.barPasteTest = true;
  // Two notes start together and sustain across step 2. C#5 is outside C
  // major, but the folded roll must retain it because it is visible.
  peer.pasteNotes = {{{0, 60, 0, 60, 100, 64, 5, 80}},
                     {{0, 60, 0, 73, 100, 64, 5, 80}}};
  unsigned now = 0;
  auto tick = [&]() {
    reader.service(now, 1, true, true, true, [&](Packet packet) {
      return peer.send(packet);
    });
    peer.deliver(reader, now++);
    editor.tick(false);
  };
  auto key = [&](char value, bool alt = false, KeyScanCode scan = GROOVEPUTER_NO_SCANCODE) {
    UIEvent e{}; e.event_type = GROOVEPUTER_KEY_DOWN; e.key = value;
    e.alt = alt; e.scancode = scan; editor.handle(e);
  };
  editor.enter(engine, guard, 0);
  for (unsigned i = 0; i < 2000 && !reader.view(); ++i) tick();
  assert(reader.view());
  editor.tick(false);
  key('k'); key('\n'); // Explicitly align the first note.
  key('m'); // Fold to project scale while retaining visible accidentals.
  key(0, false, GROOVEPUTER_RIGHT);
  key('c'); key('c');
  Screen gfx;
  SynthSequencerPage page(gfx, engine, guard, 0);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("C#5") != std::string::npos);
  std::puts("SEQTRAK fold visible sustain selection PASS");
}
