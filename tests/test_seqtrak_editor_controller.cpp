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
  auto send = [&](char key, bool ctrl = false, bool alt = false, KeyScanCode sc = GROOVEPUTER_NO_SCANCODE, bool fn = false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = key;
    e.ctrl = ctrl;
    e.alt = alt;
    e.scancode = sc;
    e.meta = fn;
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
  send('z', true, false, GROOVEPUTER_Z, true);
  assert(editor.barPreview() && editor.barPreview()->count == 4 && peer.packets == 0);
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

  // Cross-screen Ctrl+C / Ctrl+V bridge:
  // 1) SEQTRAK MELODY Ctrl+C -> close editor -> Local SYNTH MELODY Ctrl+V + 1 Undo.
  // 2) Local SYNTH MELODY Ctrl+C (chord + same-pitch legato overlap) -> SEQTRAK MELODY Ctrl+V + verified USB write.
  {
    send(0, true, false, GROOVEPUTER_LEFT);  // back to BAR 1 on SEQTRAK
    send('c', true);                         // copy BAR 1 (2 notes: offset 60 & 185 ticks)
    editor.close();                          // wipes state_->barClipboard_, keeps SharedMelodyBarClipboard!

    UIEvent altN{};
    altN.event_type = GROOVEPUTER_KEY_DOWN;
    altN.key = 'n';
    altN.alt = true;
    assert(page.handleEvent(altN));

    PhraseRuntime::RuntimeSynthEventBuffer emptyLocal{};
    emptyLocal.lengthTicks = 2 * PhraseRuntime::kTicksPerBar;
    assert(SynthSequencerPage::replaceMelodyFor(engine, guard, 0, emptyLocal));
    const unsigned packetsBeforeLocalPaste = peer.packets;

    UIEvent localPaste{};
    localPaste.event_type = GROOVEPUTER_KEY_DOWN;
    localPaste.key = 'v';
    localPaste.ctrl = true;
    assert(page.handleEvent(localPaste));
    assert(peer.packets == packetsBeforeLocalPaste);  // zero USB writes on local paste!
    const auto& afterSeqToLocal = engine.currentPhraseBuffer(0);
    assert(afterSeqToLocal.count == 2);
    assert(afterSeqToLocal.events[0].startTick == 0 &&
           afterSeqToLocal.events[0].note == 126 &&
           afterSeqToLocal.events[0].velocity == 100 &&
           afterSeqToLocal.events[0].durationSubticks == 384);
    assert(afterSeqToLocal.events[1].startTick == 25 &&
           afterSeqToLocal.events[1].note == 66 &&
           afterSeqToLocal.events[1].velocity == 90 &&
           afterSeqToLocal.events[1].durationSubticks == 384);

    UIEvent localUndo{};
    localUndo.event_type = GROOVEPUTER_APPLICATION_EVENT;
    localUndo.app_event_type = GROOVEPUTER_APP_EVENT_UNDO;
    assert(page.handleEvent(localUndo));
    assert(engine.currentPhraseBuffer(0).count == 0);

    // Direction 2: Local chord + same-pitch legato tail in BAR 1 -> Ctrl+C -> SEQTRAK BAR 2 Ctrl+V.
    PhraseRuntime::RuntimeSynthEventBuffer localSrc{};
    localSrc.lengthTicks = 2 * PhraseRuntime::kTicksPerBar;
    localSrc.count = 3;
    localSrc.events[0].startTick = 0;
    localSrc.events[0].durationSubticks = 1024;  // overlaps re-attack at tick 24 (subtick 384) -> trimmed!
    localSrc.events[0].note = 60;
    localSrc.events[0].velocity = 110;
    localSrc.events[1].startTick = 0;
    localSrc.events[1].durationSubticks = 768;   // chord tone E4 keeps full 2-step (240 tick) gate!
    localSrc.events[1].note = 64;
    localSrc.events[1].velocity = 96;
    localSrc.events[2].startTick = 24;           // step 2 re-attack of C4
    localSrc.events[2].durationSubticks = 384;   // 120 Yamaha ticks
    localSrc.events[2].note = 60;
    localSrc.events[2].velocity = 102;
    assert(SynthSequencerPage::replaceMelodyFor(engine, guard, 0, localSrc));

    UIEvent localCopy{};
    localCopy.event_type = GROOVEPUTER_KEY_DOWN;
    localCopy.key = 'c';
    localCopy.ctrl = true;
    assert(page.handleEvent(localCopy));

    // Reset synthetic SEQTRAK peer back to 2 notes in BAR 1 (BAR 2 empty) and re-enter SEQTRAK MELODY.
    peer.pasteNotes.resize(2);
    peer.packets = 0;
    editor.enter(engine, guard, 0);
    for (unsigned i = 0; i < 200 && reader.status() != SessionState::Reading; ++i) tick();
    for (unsigned i = 0; i < 6000 && reader.status() == SessionState::Reading; ++i) tick();
    editor.tick(false);
    assert(reader.view() && reader.view()->count == 2);
    // Re-align K on step 0 (BAR 1) if needed, then jump to empty BAR 2 and press Ctrl+V.
    send(0, true, false, GROOVEPUTER_LEFT);
    send('k');
    send('\n');
    send(0, true, false, GROOVEPUTER_RIGHT);  // focus BAR 2 (empty)
    send('v', true);                          // preview Local BAR 1 inside SEQTRAK BAR 2!
    assert(editor.barPreview() && editor.barPreview()->count == 5);
    assert(peer.packets == 0);
    send('\n');
    for (unsigned i = 0; i < 12000 && editor.barPreview(); ++i) tick();
    assert(!editor.barPreview() && peer.pasteNotes.size() == 5);
    assert(reader.view() && reader.view()->count == 5);
    // Trimmed C4 gate == 120, full E4 chord gate == 240, re-attacked C4 at bar2+120 ticks!
    assert(peer.pasteNotes[2][3] == 60 && peer.pasteNotes[2][6] * 128 + peer.pasteNotes[2][7] == 120);
    assert(peer.pasteNotes[3][3] == 64 && peer.pasteNotes[3][6] * 128 + peer.pasteNotes[3][7] == 240);
    assert(peer.pasteNotes[4][3] == 60 &&
           peer.pasteNotes[4][0] * 128 + peer.pasteNotes[4][1] == 1920 + 120 + (peer.pasteNotes[0][0] * 128 + peer.pasteNotes[0][1]) % 120);
  }

  peer.barPasteTest = false;
  peer.packets = 0;
  send('r');
  for (unsigned i = 0; i < 5000 && (!reader.view() || reader.view()->count != 2); ++i) tick();
  assert(reader.view() && reader.view()->count == 2);
  send('g');  // G cycles the outside-window step 120 -> 10 -> 1 -> 120
  assert(editor.gateStepTicks() == 10);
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
  // Ctrl+Left from bar 1 now wraps to the last bar (old: clamped to bar 1). Return to bar 1.
  send(0, true, false, GROOVEPUTER_RIGHT);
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

  // Loop wrap, the Aa new-note length, Alt+E on an empty step, and END OF LOOP.
  auto aa = [&]() {
    UIEvent cycle{};
    cycle.event_type = GROOVEPUTER_APPLICATION_EVENT;
    cycle.app_event_type = GROOVEPUTER_APP_EVENT_CYCLE_GRID;
    editor.handle(cycle);
  };
  auto drawPage = [&]() {
    gfx.text.clear();
    UI::UiShellFrameModel frame{};
    UI::beginShellFrameModel(frame);
    page.draw(gfx);
    UI::endShellFrameModel();
    if (!editor.linkedRollVisible()) UI::drawShellFooter(gfx, frame.footer);
  };
  auto toStep = [&](int target) {
    for (int i = 0; i < 80 && editor.focusStep() != target; ++i)
      send(0, false, false, GROOVEPUTER_RIGHT);
    assert(editor.focusStep() == target);
  };
  // Wait for the write to finish and its read-back to drain.
  auto waitWrite = [&]() {
    for (unsigned i = 0; i < 6000 && !reader.editFinished(); ++i) tick();
    for (unsigned i = 0; i < 6000 && reader.status() == SessionState::Reading; ++i) tick();
  };
  auto insertedGate = [&]() {
    return peer.insertedNote[6] * 128 + peer.insertedNote[7];
  };
  peer.barPasteTest = false;
  peer.insertionTest = true;
  peer.inserted = false;
  peer.expectByte7 = 0x00;  // the Melody editor here is part 1 (frames carry 0x00)
  // The two notes the fixture answers for index 0 and 1 (see Device::send), then the inserts.
  peer.model = {{0, 60, 0, 126, 100, 64, 0, 120}, {1, 52, 0, 66, 90, 64, 0, 120}};
  peer.useModel = true;

  // A. Plain Left/Right wrap the 32-step loop. Ctrl+Left/Right wrap bars.
  toStep(0);
  send(0, false, false, GROOVEPUTER_LEFT);
  assert(editor.focusStep() == 31);
  send(0, false, false, GROOVEPUTER_RIGHT);
  assert(editor.focusStep() == 0);
  send(0, true, false, GROOVEPUTER_LEFT);
  assert(editor.focusStep() == 16);
  send(0, true, false, GROOVEPUTER_RIGHT);
  assert(editor.focusStep() == 0);
  toStep(5);
  send(0, true, false, GROOVEPUTER_RIGHT);
  assert(editor.focusStep() == 21);
  send(0, true, false, GROOVEPUTER_RIGHT);
  assert(editor.focusStep() == 5);
  send(0, true, false, GROOVEPUTER_LEFT);
  assert(editor.focusStep() == 21);
  send(0, true, false, GROOVEPUTER_LEFT);
  assert(editor.focusStep() == 5);
  // Partial and one-bar patterns are checked on the focus logic directly.
  {
    seqtrak::Snapshot snap{};
    snap.steps = 40;
    PhraseNotesView::RemoteFocus f{};
    f.step = 35; f.wrapBar(snap, 1); assert(f.step == 3);
    f.step = 13; f.wrapBar(snap, -1); assert(f.step == 39);
    f.step = 30; f.wrapBar(snap, 1); assert(f.step == 39);
    f.step = 2; f.wrapBar(snap, -1); assert(f.step == 34);
    f.step = 39; f.wrapStep(snap, 1); assert(f.step == 0);
    f.step = 0; f.wrapStep(snap, -1); assert(f.step == 39);
    f.step = 0; f.move(snap, -1); assert(f.step == 0);
    snap.steps = 16;
    f.step = 5; f.wrapBar(snap, 1); assert(f.step == 5);
    f.wrapBar(snap, -1); assert(f.step == 5);
    f.step = 15; f.wrapStep(snap, 1); assert(f.step == 0);
    f.step = 0; f.wrapStep(snap, -1); assert(f.step == 15);
    snap.steps = 0;
    f.step = 4; f.wrapStep(snap, 1); f.wrapBar(snap, -1); assert(f.step == 4);
  }

  // B. Aa cycles 1/32 1/16 1/8 1/4 1/2 1 BAR and wraps. It writes nothing.
  for (int i = 0; i < 8 && editor.newNoteGate() != 120; ++i) aa();
  assert(editor.newNoteGate() == 120);
  const unsigned packetsBeforeAa = peer.packets;
  const unsigned countBeforeAa = reader.view() ? reader.view()->count : 0;
  aa();
  assert(editor.newNoteGate() == 240);
  drawPage();
  assert(gfx.text.find("NEW 1/8") != std::string::npos);
  assert(gfx.text.find("NEW NOTE 1/8") != std::string::npos);
  aa(); assert(editor.newNoteGate() == 480);
  aa(); assert(editor.newNoteGate() == 960);
  aa(); assert(editor.newNoteGate() == 1920);
  aa(); assert(editor.newNoteGate() == 60);
  aa(); assert(editor.newNoteGate() == 120);
  assert(peer.packets == packetsBeforeAa && (reader.view() ? reader.view()->count : 0) == countBeforeAa);
  // Sticky: the 1/8 length (240) survives moving over notes whose gate is 120.
  aa();
  assert(editor.newNoteGate() == 240);
  toStep(0);
  assert(editor.focusIndex() >= 0 && editor.newNoteGate() == 240);
  toStep(1);
  assert(editor.focusIndex() >= 0 && editor.newNoteGate() == 240);
  toStep(20);
  assert(editor.focusIndex() < 0 && editor.newNoteGate() == 240);
  assert(peer.packets == packetsBeforeAa);

  // C. Enter on an empty step inserts with the chosen length and sends exactly that gate.
  send('\n');
  waitWrite();
  assert(peer.inserted && insertedGate() == 240);
  assert(reader.editSucceeded());
  assert(editor.newNoteGate() == 240);

  // D. Alt+E on an empty step opens NEW NOTE. Esc closes it and writes nothing.
  toStep(10);
  const unsigned packetsBeforeWindow = peer.packets;
  send('e', false, true);
  assert(editor.newNoteWindowOpen());
  drawPage();
  assert(gfx.text.find("NEW NOTE  ") != std::string::npos);
  assert(gfx.text.find("ENT INSERT  ESC CANCEL") != std::string::npos);
  send(0, false, false, GROOVEPUTER_DOWN);
  send(0, false, false, GROOVEPUTER_RIGHT);
  assert(editor.insertDraftGate() == 240 + 10);  // plain Right in NEW NOTE = 10 ticks
  send(27);
  assert(!editor.insertDraftOpen() && editor.newNoteGate() == 240);
  assert(peer.packets == packetsBeforeWindow);

  // E. Alt+E, PITCH up one, GATE up one step, Enter inserts exactly those values.
  send('e', false, true);
  assert(editor.newNoteWindowOpen());
  send(0, false, false, GROOVEPUTER_RIGHT);
  const uint8_t wantPitch = editor.insertDraftPitch();
  send(0, false, false, GROOVEPUTER_DOWN);
  send(0, false, false, GROOVEPUTER_RIGHT);
  const uint16_t wantGate = editor.insertDraftGate();
  assert(wantGate == 240 + 10);
  peer.inserted = false;
  send('\n');
  waitWrite();
  assert(peer.inserted && peer.insertedNote[3] == wantPitch && insertedGate() == wantGate);
  assert(editor.newNoteGate() == wantGate && !editor.newNoteWindowOpen());

  // F. Alt+E on the note just inserted still opens NOTE SETTINGS, not NEW NOTE.
  toStep(10);
  send('e', false, true);
  drawPage();
  assert(!editor.newNoteWindowOpen() && gfx.text.find("NEW NOTE  ") == std::string::npos);
  send(27);

  // G. END OF LOOP for an insert names the length key. A shorter length then succeeds.
  toStep(31);
  for (int i = 0; i < 8 && editor.newNoteGate() != 1920; ++i) aa();
  assert(editor.newNoteGate() == 1920);
  const unsigned packetsBeforeEnd = peer.packets;
  send('\n');
  drawPage();
  assert(gfx.text.find("END OF LOOP: Aa LENGTH") != std::string::npos);
  assert(peer.packets == packetsBeforeEnd);
  aa();
  assert(editor.newNoteGate() == 60);
  peer.inserted = false;
  send('\n');
  waitWrite();
  assert(peer.inserted && insertedGate() == 60);
  assert(editor.newNoteGate() == 60);

  // H. The Studio route: Aa reaches the open Melody editor and changes the length.
  {
    const uint16_t beforeRoute = editor.newNoteGate();
    UIEvent cycle{};
    cycle.event_type = GROOVEPUTER_APPLICATION_EVENT;
    cycle.app_event_type = GROOVEPUTER_APP_EVENT_CYCLE_GRID;
    assert(GroovePuterUi::ExternalDeviceStudio::handleEvent(cycle, engine, guard, 0));
    assert(editor.newNoteGate() == 120 && beforeRoute == 60);
  }
  peer.expectByte7 = 0x20;
  peer.useModel = false;
  // J. Pitch and velocity edits in NEW NOTE do not change the remembered length.
  toStep(25);
  assert(editor.focusIndex() < 0);
  send('e', false, true);
  assert(editor.newNoteWindowOpen());
  const uint16_t lengthBeforeEdits = editor.newNoteGate();
  const uint8_t pitchBefore = editor.insertDraftPitch();
  const uint8_t velBefore = editor.insertDraftVelocity();
  send(0, false, false, GROOVEPUTER_RIGHT);  // PITCH up one
  assert(editor.insertDraftPitch() != pitchBefore && editor.newNoteGate() == lengthBeforeEdits);
  send(0, false, false, GROOVEPUTER_DOWN);
  send(0, false, false, GROOVEPUTER_DOWN);   // VEL
  send(0, false, false, GROOVEPUTER_LEFT);   // VEL down by 5
  assert(editor.insertDraftVelocity() != velBefore);
  assert(editor.newNoteGate() == lengthBeforeEdits && editor.insertDraftGate() == lengthBeforeEdits);
  send(27);
  assert(!editor.newNoteWindowOpen() && editor.newNoteGate() == lengthBeforeEdits);

  // I. Re-entering the editor drops the NEW NOTE window with no stale flag left behind.
  // Ctrl+D and Ctrl+Enter then start nothing and send nothing.
  toStep(25);
  assert(editor.focusIndex() < 0);
  send('e', false, true);
  assert(editor.newNoteWindowOpen());
  editor.close();
  editor.enter(engine, guard, 0);
  assert(editor.open() && !editor.insertDraftOpen() && !editor.newNoteWindowOpen());
  assert(!editor.newNoteWindowStale());
  const unsigned packetsBeforeCtrl = peer.packets;
  send('d', true);
  send('\n', true);
  assert(!editor.insertDraftOpen() && !editor.newNoteWindowStale());
  assert(peer.packets == packetsBeforeCtrl);

  // Restore the original fixture (two notes): read again and wait for that read to finish.
  send('r');
  for (unsigned i = 0; i < 200 && reader.status() != SessionState::Reading; ++i) tick();
  for (unsigned i = 0; i < 6000 && reader.status() == SessionState::Reading; ++i) tick();
  assert(reader.view() && reader.view()->count == 2);
  peer.packets = 0;  // the UNKNOWN block below waits for its own first write
  // Leave the cursor on the note at step 0, as the UNKNOWN checks below expect.
  toStep(0);
  for (unsigned i = 0; i < 6000 && reader.status() == SessionState::Reading; ++i) tick();
  assert(editor.focusIndex() >= 0);
  peer.insertionTest = false;
  peer.barPasteTest = false;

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
