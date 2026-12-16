#define main seqtrak_existing_device_ui_main
#include "test_seqtrak_device_ui.cpp"
#undef main

struct LengthPeer {
  Device peer;
  Assembler incoming{0};
  std::vector<Packet> packets;
  uint8_t steps = 16;
  unsigned writes = 0;
  bool send(Packet p) {
    packets.push_back(p);
    if (incoming.consume(p) != AssembleResult::Complete) return true;
    const auto f = incoming.frame();
    if (f.bytes[2] == 0x10) {
      assert(f.size == 12 && f.bytes[6] == 0x30 && f.bytes[7] == 0x57 && f.bytes[8] == 0x16);
      assert(f.bytes[9] == 0 && f.bytes[10] == 32);
      steps = f.bytes[10];
      ++writes;
    } else {
      for (const auto packet : packets) assert(peer.send(packet));
      if (peer.response.size && peer.response.bytes[6] == 0x30 && peer.response.bytes[8] == 0x16)
        peer.response.bytes[10] = steps;
    }
    packets.clear();
    return true;
  }
};

int main() {
  setenv("SDL_VIDEODRIVER", "offscreen", 1);
  setenv("SDL_AUDIODRIVER", "dummy", 1);
  char temp[] = "/tmp/gp-length-modal-XXXXXX";
  assert(mkdtemp(temp));
  std::filesystem::current_path(temp);
  SD.setRoot(temp);
  assert(PatternPagingService::setProjectName("length"));
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine{44100, &storage}; engine.init();
  AudioGuard guard{[](void*) {}, [](void*) {}, &engine};
  GroovePuterMidi::midiDeviceProfileRuntime().applyProfile(GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
  auto& editor = seqtrak::editor(); auto& reader = deviceReader();
  LengthPeer peer; unsigned now = 0;
  auto tick = [&] {
    reader.service(now, 1, true, true, true, [&](Packet p) { return peer.send(p); });
    peer.peer.deliver(reader, now++); editor.tick(false);
  };
  auto send = [&](char key, bool repeat = false) {
    UIEvent e{}; e.event_type = GROOVEPUTER_KEY_DOWN; e.key = key; e.repeat = repeat; editor.handle(e);
  };
  editor.enter(engine, guard, 0);
  for (int i=0; i<5000 && !reader.view(); ++i) tick();
  assert(reader.view() && reader.view()->steps == 16);
  send('k'); send('\n');
  Screen gfx; SynthSequencerPage page(gfx, engine, guard, 0);
  send('l');
  assert(editor.lengthProposalSteps() == 32);
  send('\n'); // Not rendered, so this must not write.
  for (int i=0; i<20; ++i) tick();
  assert(peer.writes == 0 && editor.lengthProposalSteps() == 32);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("16>32 STEPS") != std::string::npos);
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  display.setAudioGuard(guard);
  display.dismissSplash();
  UIEvent help{}; help.event_type = GROOVEPUTER_KEY_DOWN; help.alt = true; help.key = 'h';
  assert(display.handleEvent(help));
  UIEvent overlayEnter{}; overlayEnter.event_type = GROOVEPUTER_KEY_DOWN; overlayEnter.key = '\n';
  assert(display.handleEvent(overlayEnter));
  for (int i=0; i<20; ++i) tick();
  assert(peer.writes == 0 && editor.lengthProposalSteps() == 32);
  assert(display.handleEvent(help));
  send('\n', true);
  assert(peer.writes == 0);
  send('\n');
  for (int i=0; i<10000 && (!reader.editFinished() || !reader.view() || reader.view()->steps != 32); ++i) tick();
  assert(peer.writes == 1 && reader.editSucceeded());
  assert(reader.view() && reader.view()->steps == 32 && peer.steps == 32);
  send('\n', true);
  for (int i=0; i<100; ++i) tick();
  assert(peer.writes == 1);
  std::puts("SEQTRAK length modal verified write PASS");
}
