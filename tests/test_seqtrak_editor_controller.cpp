#define main seqtrak_existing_device_ui_main
#include "test_seqtrak_device_ui.cpp"
#undef main

int main() {
  setenv("SDL_VIDEODRIVER", "offscreen", 1);
  setenv("SDL_AUDIODRIVER", "dummy", 1);
  char dir[] = "/tmp/gp-seqtrak-controller-XXXXXX";
  assert(mkdtemp(dir));
  std::filesystem::current_path(dir);
  SD.setRoot(dir);
  assert(PatternPagingService::setProjectName("controller"));
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine{44100, &storage};
  engine.init();
  AudioGuard guard{[](void*) {}, [](void*) {}, &engine};
  auto& profile = GroovePuterMidi::midiDeviceProfileRuntime();
  profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
  auto& editor = seqtrak::editor();
  auto& reader = deviceReader();
  Device peer;
  peer.barPasteTest = true;
  peer.pasteNotes = {{{0,60,0,126,100,64,0,120}}, {{1,57,0,66,90,64,0,120}}};
  unsigned now = 0;
  auto tick = [&]() {
    reader.service(now, 1, true, true, true, [&](Packet packet) {
      const bool result = peer.send(packet);
      if (peer.response.size && peer.response.bytes[6] == 0x30 &&
          peer.response.bytes[8] == 0x16)
        peer.response.bytes[10] = 32;
      return result;
    });
    peer.deliver(reader, now++);
    editor.tick(false);
  };
  auto send = [&](char key, bool ctrl = false, bool alt = false, KeyScanCode sc = GROOVEPUTER_NO_SCANCODE) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = key;
    e.ctrl = ctrl;
    e.alt = alt;
    e.scancode = sc;
    editor.handle(e);
  };
  editor.enter(engine, guard, 0);
  for (unsigned i = 0; i < 2000 && !reader.view(); ++i) tick();
  assert(reader.view() && reader.view()->steps == 32);
  editor.tick(false);
  const uint32_t beforeQueued = reader.view()->sessionId;
  assert(reader.request(0));
  tick();
  assert(reader.status() == SessionState::Reading);
  send('r');
  for (unsigned i = 0; i < 5000; ++i) {
    tick();
    if (reader.view() && reader.view()->sessionId >= beforeQueued + 2) break;
  }
  assert(reader.view() && reader.view()->sessionId >= beforeQueued + 2);
  send('k');
  send('\n');
  Screen gfx;
  SynthSequencerPage page(gfx, engine, guard, 0);
  send(3, true);
  assert(editor.barClipboardCount() == 2);
  send(0, true, false, GROOVEPUTER_RIGHT);
  send(0x16, true);
  assert(editor.barPreview() && editor.barPreview()->count == 4);
  assert(editor.current()->count == 2 && peer.packets == 0);
  send(0x1a, true);
  assert(!editor.barPreview() && reader.view()->count == 2);
  send(0x19, true);
  assert(editor.barPreview() && editor.barPreview()->count == 4 && peer.packets == 0);
  send('\n');
  for (unsigned i = 0; i < 10000 && editor.barPreview(); ++i) tick();
  assert(!editor.barPreview() && peer.pasteNotes.size() == 4);
  assert(reader.view() && reader.view()->count == 4);
  assert(peer.pasteNotes[2][0] * 128 + peer.pasteNotes[2][1] == 1980);
  assert(peer.pasteNotes[3][0] * 128 + peer.pasteNotes[3][1] == 2105);
  peer.barPasteTest = false;
  peer.packets = 0;
  send('r');
  for (unsigned i = 0; i < 5000 && (!reader.view() || reader.view()->count != 2); ++i) tick();
  assert(reader.view() && reader.view()->count == 2);
  send('g');
  assert(editor.gateStepTicks() == 1);
  send('l');
  assert(editor.lengthProposalSteps() == 64);
  assert(!editor.rollVisible()); // Length dialog keeps the normal shell/footer.
  send('\n'); // A proposal that has not yet been drawn cannot send a write.
  assert(editor.lengthProposalSteps() == 64 && peer.packets == 0);
  send('l');
  assert(editor.lengthProposalSteps() == 128);
  send('l', false, true);
  assert(editor.lengthProposalSteps() == 64);
  gfx.text.clear();
  page.draw(gfx);
  assert(gfx.text.find("32>64 STEPS") != std::string::npos);
  assert(gfx.text.find("ENTER WRITE") != std::string::npos);
  UIEvent repeatedEnter{};
  repeatedEnter.event_type = GROOVEPUTER_KEY_DOWN;
  repeatedEnter.key = '\n';
  repeatedEnter.repeat = true;
  editor.handle(repeatedEnter);
  assert(editor.lengthProposalSteps() == 64 && peer.packets == 0);
  send('n');
  assert(editor.lengthProposalSteps() == 0);
  send(27);
  send(0, true, false, GROOVEPUTER_LEFT);
  assert(editor.lengthProposalSteps() == 0);
  send('j');
  assert(editor.rollZoomBars() == 2);
  send(0, true, false, GROOVEPUTER_RIGHT);
  gfx.text.clear();
  page.draw(gfx);
  assert(gfx.text.find("Z2 B2/2") != std::string::npos);
  assert(gfx.text.find("B2.01") != std::string::npos);
  // G toggles gate step (1 tick currently): N insert draft + Alt+Right increments by 1 tick.
  send('n');
  send(0, false, true, GROOVEPUTER_RIGHT);
  gfx.text.clear();
  page.draw(gfx);
  assert(gfx.text.find("G121") != std::string::npos);
  send(27);
  send(0, true, false, GROOVEPUTER_LEFT);
  send('j');
  assert(editor.rollZoomBars() == 4);
  send('j');
  assert(editor.rollZoomBars() == 1);

  // X lowers pitch by an octave while keeping drafted pitch in Roll viewport.
  send('x');
  gfx.text.clear();
  page.draw(gfx);
  assert(gfx.text.find("PITCH 126>114") != std::string::npos);
  send(27);

  // V toggles Roll/List; C selects chord/note; Alt+Right opens Gate draft; D opens Add confirm.
  send('v');
  assert(!editor.rollVisible());
  send('v');
  assert(editor.rollVisible());
  send(0, true, false, GROOVEPUTER_LEFT);
  send('c');
  send('d');
  gfx.text.clear();
  page.draw(gfx);
  assert(gfx.text.find("ENTER") != std::string::npos || editor.canSwitchToDrums() == false);
  send(27);
  assert(editor.open() && editor.canSwitchToDrums());
  send(0, false, true, GROOVEPUTER_RIGHT);
  assert(!editor.canSwitchToDrums());
  send(27);
  assert(editor.open() && editor.canSwitchToDrums());

  // PLAY blocks all edits and length/gate toggles while keeping the Roll visible.
  engine.start();
  send('g');
  send('l');
  gfx.text.clear();
  page.draw(gfx);
  assert(editor.gateStepTicks() == 1);
  assert(editor.lengthProposalSteps() == 0);
  assert(gfx.text.find("STOP FIRST") != std::string::npos);
  engine.stop();

  // editUnknown blocks clipboard, switching parts/drums, and further writes until explicit read.
  send(0, false, true, GROOVEPUTER_RIGHT);
  send('\n');
  for (int i = 0; peer.packets < 1 && i < 500; ++i) tick();
  reader.receive(Packet{{4, 1, 2, 3}}, now++, 1);
  tick();
  assert(reader.editUnknown());
  assert(!editor.canSwitchToDrums());
  send('2');
  send(3, true);
  send('l');
  assert(reader.editUnknown());

  editor.close();
  assert(editor.lengthProposalSteps() == 0);
  std::puts("SEQTRAK editor clipboard, length and keys PASS");
}
