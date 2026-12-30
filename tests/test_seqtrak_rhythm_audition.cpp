// SEQTRAK rhythm browser: Aa/Opt/Alt+R, hearing on the device's drum tracks
// without starting its pattern (no SysEx, no Start/Stop/Clock), every way out
// of a hearing, and the same candidate as the local DRUMS browser.
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <vector>
#include <unistd.h>
// Access only: the layouts are those of the firmware objects.
#define private public
#include "src/dsp/miniacid_engine.h"
#include "src/ui/pages/drum_sequencer_page.h"
#include "src/ui/seqtrak_drums.h"
#include "src/ui/miniacid_display.h"
#undef private
#include "src/input/performance_keyboard.h"
#include "src/ui/workflow_mode.h"
#include "src/state/undo_owner.h"
#include "seqtrak_drum_fixture.h"
#include "seqtrak_ui_screen.h"
#include "platform_sdl/scene_storage_sdl.h"

SerialMock Serial;
SDMock SD;

using namespace seqtrak;

static float zeroPhase(void*) { return 0.0f; }

int main() {
  Screen gfx;
  gfx.begin();
  auto dir = (std::filesystem::temp_directory_path() / "gp-seqtrak-aud-XXXXXX").string();
  const auto* created = mkdtemp(dir.data());
  assert(created);
  const std::filesystem::path root(created);
  std::filesystem::current_path(root);
  SD.setRoot(root);
  assert(PatternPagingService::setProjectName("test"));
  struct RecoveryStorage : SceneStorageSdl {
    unsigned writes{};
    bool dxMuted{}, midMuted{}, rimMuted{};
    bool writeSceneAuto(const SceneManager& manager) override {
      ++writes;
      dxMuted = manager.currentScene().dx.muted;
      midMuted = manager.getDrumMute(4);
      rimMuted = manager.getDrumMute(6);
      return SceneStorageSdl::writeSceneAuto(manager);
    }
  } storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine{44100, &storage};
  engine.init();
  engine.setSongMode(false);
  MusicalEventQueue queue;
  queue.setPhaseReader(zeroPhase, nullptr);
  engine.setPatternEventQueue(&queue);
  AudioGuard guard{[](void*) {}, [](void*) {}, &engine};
  GroovePuterOutput::restoreLegacyCompatibility(GroovePuterOutput::Track::Drums);
  auto& reader = deviceReader();
  auto& screen = drumPatterns();
  auto& runtime = GroovePuterMidi::transportClockRuntime();
  GroovePuterMidi::midiDeviceProfileRuntime().applyProfile(
      GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);

  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  display.setAudioGuard(guard);
  display.dismissSplash();
  display.goToPage(WorkflowPages::kDrums);

  const auto key = [](char k) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = k;
    return e;
  };
  const auto scan = [](KeyScanCode code) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.scancode = code;
    return e;
  };
  const auto app = [](uint8_t type) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_APPLICATION_EVENT;
    e.app_event_type = static_cast<decltype(e.app_event_type)>(type);
    return e;
  };
  const UIEvent aa = app(GROOVEPUTER_APP_EVENT_CYCLE_GRID);
  const UIEvent opt = app(GROOVEPUTER_APP_EVENT_TOGGLE_SOURCE);
  UIEvent altR = key('r');
  altR.alt = true;
  UIEvent altT = key('t');
  altT.alt = true;
  const UIEvent esc = scan(GROOVEPUTER_ESCAPE);
  const UIEvent space = key(' ');
  UIEvent tab = key('\t');
  tab.scancode = GROOVEPUTER_TAB;

  uint32_t now = 0;
  std::array<DrumPeer, kDrumLanes> peers{};
  const auto requests = [&]() {
    unsigned total = 0;
    for (const auto& peer : peers) total += peer.requests;
    return total;
  };
  const auto text = [&]() {
    gfx.text.clear();
    display.update();
    return gfx.text;
  };
  const auto has = [&](const char* needle) { return text().find(needle) != std::string::npos; };
  // Open the SEQTRAK drum grid and let the seven lanes load.
  const auto scanLanes = [&]() {
    static constexpr const char* names[] = {"KICK", "SNARE", "CLAP", "HAT1", "HAT2", "PERC1", "PERC2"};
    for (unsigned lane = 0; lane < kDrumLanes; ++lane) {
      peers[lane] = DrumPeer{};
      peers[lane].lane = lane;
      peers[lane].length = lane == 6 ? 128 : 64;
      peers[lane].fourOnFloor = true;
      const uint32_t prevRev = reader.drumView() ? reader.drumView()->revision : 0;
      bool complete = false;
      for (unsigned i = 0; i < 5000 && !complete; ++i) {
        peers[lane].now = now++;
        peers[lane].pump(reader);
        // The lane is ready when the reader shows it, before the screen takes it.
        complete = reader.drumView() && reader.drumView()->globalPart == lane &&
                   reader.drumView()->revision != prevRev;
        screen.tick(false, now);
      }
      assert(complete);
      gfx.text.clear();
      screen.draw(gfx);
      assert(gfx.text.find(std::string(names[lane]) + "\n") != std::string::npos);
    }
  };
  const auto openDrums = [&]() {
    if (studio().anyOpen()) {
      assert(display.handleEvent(altT));
      assert(!studio().anyOpen());
    }
    assert(display.handleEvent(altT));
    if (display.currentPageIndex() == WorkflowPages::kSynthA) {
      assert(editor().open() && !screen.open());
      assert(display.handleEvent(key('4')));
    }
    assert(screen.open());
    scanLanes();
  };
  // One audio block per call, the way the audio task drives MIDI OUT.
  struct Counts { int start = 0, stop = 0, cont = 0, clock = 0, drumHits = 0, synthHits = 0, kickHits = 0; };
  uint32_t sequence = 1;
  uint32_t tickCounter = 0;
  bool wasPlaying = false;
  const auto blocks = [&](int n, Counts& counts) {
    for (int i = 0; i < n; ++i) {
      if (engine.isPlaying() && !wasPlaying) tickCounter = 0;  // a new start: the bar begins
      wasPlaying = engine.isPlaying();
      queue.beginMidiRenderBlock(
          sequence++, 512, 0.0f, 120.0f, 44100.0f, engine.isPlaying(),
          GroovePuterMidi::publishesOutboundTransport(
              GroovePuterMidi::TransportClockSource::GroovePuterInternal));
      if (engine.isPlaying()) engine.processSequencerEvents(tickCounter++ % 384);
      queue.endMidiRenderBlock();
      ScheduledMidiTransportEvent transport{};
      while (queue.transportQueue().tryPop(transport)) {
        counts.start += transport.type == MidiTransportEventType::Start;
        counts.stop += transport.type == MidiTransportEventType::Stop;
        counts.cont += transport.type == MidiTransportEventType::Continue;
        counts.clock += transport.type == MidiTransportEventType::Clock;
      }
      ScheduledMusicalEvent emitted{};
      while (queue.tryPop(emitted)) {
        if (emitted.event.type != MusicalEventType::NoteOn) continue;
        counts.drumHits += emitted.event.target == MusicalEventTarget::Drums;
        counts.kickHits += emitted.event.target == MusicalEventTarget::Drums &&
                           emitted.event.channel == 0;
        counts.synthHits += emitted.event.target != MusicalEventTarget::Drums;
      }
      peers[0].now = now++;
      peers[0].pump(reader);  // any SysEx GroovePuter wanted to send would go here
      display.update();
    }
  };
  const auto nothingHeld = [&]() {
    assert(!engine.isPlaying());
    assert(!screen.auditioning());
    assert(!runtime.outboundTransportSuppressed());
    assert(!GroovePuterOutput::auditionExternalOnly());
    assert(GroovePuterOutput::allowsInternal(GroovePuterOutput::Track::Drums,
                                             GroovePuterOutput::SourceClass::Pattern));
    Counts after;
    blocks(4, after);
    assert(after.start == 0 && after.stop == 0 && after.cont == 0 && after.clock == 0);
  };

  openDrums();
  unsigned scanRequests = requests();
  std::vector<unsigned char> sceneBefore(sizeof(Scene));
  std::memcpy(sceneBefore.data(), &engine.sceneManager().currentScene(), sizeof(Scene));
  bool mutedBefore[11];
  for (int i = 0; i < 11; ++i) mutedBefore[i] = !engine.isTrackActive(i);
  const auto undoKind = GroovePuterUndo::undoOwner().kind();
  const auto undoSize = GroovePuterUndo::undoOwner().payloadSize();

  // --- Aa and Opt open and close the browser like Alt+R -------------------
  assert(!has("SEQTRAK IMPORT"));
  assert(display.handleEvent(aa));
  assert(has("SEQTRAK IMPORT [ALL]"));
  assert(display.handleEvent(aa));
  assert(!has("SEQTRAK IMPORT"));
  assert(display.handleEvent(opt));
  assert(has("SEQTRAK IMPORT [ALL]"));
  assert(display.handleEvent(opt));
  assert(!has("SEQTRAK IMPORT"));
  assert(display.handleEvent(altR));
  assert(has("SEQTRAK IMPORT"));
  assert(display.handleEvent(esc));
  assert(!has("SEQTRAK IMPORT"));
  // Preview: Aa and Opt do nothing (Esc steps back, then closes).
  assert(display.handleEvent(aa));
  assert(display.handleEvent(key('\n')));
  assert(has("MAP 8->7"));
  assert(display.handleEvent(aa));
  assert(display.handleEvent(opt));
  assert(has("MAP 8->7"));
  assert(display.handleEvent(esc));
  assert(has("SEQTRAK IMPORT"));
  assert(display.handleEvent(aa));
  assert(!has("SEQTRAK IMPORT"));
  // The same refusals as Alt+R: playing, or a lane that is still loading.
  engine.start();
  screen.tick(true, now += 10);
  assert(display.handleEvent(aa));
  assert(!has("SEQTRAK IMPORT"));
  engine.stop();
  screen.tick(false, now += 10);
  assert(requests() == scanRequests);
  // Stopping a transport the grid knew about starts the usual rescan.
  scanLanes();
  scanRequests = requests();

  // --- The position is remembered; entering a group and the variant follow
  //     the local rules ------------------------------------------------------
  {
    assert(display.handleEvent(aa));
    assert(display.handleEvent(scan(GROOVEPUTER_DOWN)));
    assert(display.handleEvent(scan(GROOVEPUTER_DOWN)));
    assert(display.handleEvent(scan(GROOVEPUTER_RIGHT)));  // variant 2 (if the rhythm has one)
    const RhythmBrowser::Selection beforeGroup = [&] {
      RhythmBrowser::Selection s{};
      s.step(1);
      s.step(1);
      s.cycleVariant(1);
      return s;
    }();
    RhythmBrowser::Descriptor d{};
    assert(beforeGroup.descriptor(d));
    assert(has(d.name));
    assert(display.handleEvent(key('g')));  // next group: the current rhythm stays if it fits
    RhythmBrowser::Selection s2 = beforeGroup;
    s2.changeGroup(1);
    assert(s2.descriptor(d));
    assert(has(d.name));
    assert(has((std::string("SEQTRAK IMPORT [") +
                RhythmBrowser::Selection::groupLabel(s2.group) + "]").c_str()));
    assert(display.handleEvent(scan(GROOVEPUTER_DOWN)));  // moving resets the variant
    RhythmBrowser::Selection s3 = s2;
    s3.step(1);
    assert(s3.variant == 0);
    assert(s3.descriptor(d));
    assert(has(d.name));
    assert(display.handleEvent(aa));  // close, reopen: same place
    assert(display.handleEvent(aa));
    assert(has(d.name));
    assert(has((std::string("SEQTRAK IMPORT [") +
                RhythmBrowser::Selection::groupLabel(s3.group) + "]").c_str()));
    // Alt+G walks back to ALL; back at the start of the catalog.
    UIEvent altG = key('g');
    altG.alt = true;
    assert(display.handleEvent(altG));
    assert(display.handleEvent(esc));
  }

  // --- Hear: Space starts it, nothing is written, nothing is published --------
  {
    Counts counts;
    assert(display.handleEvent(altR));
    assert(screen.browsing());
    assert(display.handleEvent(space));  // not the transport toggle: the browser's key
    assert(screen.auditioning() && engine.isPlaying());
    assert(runtime.outboundTransportSuppressed() && GroovePuterOutput::auditionExternalOnly());
    assert(has("PENDING NEXT BAR") || has("SOLO"));
    blocks(120, counts);
    assert(has("SOLO"));
    assert(counts.drumHits > 0 && counts.synthHits == 0);
    assert(counts.start == 0 && counts.stop == 0 && counts.cont == 0 && counts.clock == 0);
    const DrumPatternSet first = *engine.auditionDrums_();
    // Down restages the next rhythm; the old one plays until the next bar.
    assert(display.handleEvent(scan(GROOVEPUTER_DOWN)));
    assert(has("PENDING NEXT BAR"));
    blocks(300, counts);
    assert(has("SOLO"));
    assert(std::memcmp(first.voices, engine.auditionDrums_()->voices, sizeof(first.voices)) != 0);
    // Left/Right restage a variant, G a group.
    assert(display.handleEvent(scan(GROOVEPUTER_RIGHT)));
    assert(display.handleEvent(key('g')));
    blocks(400, counts);
    assert(screen.auditioning());
    // M: the song joins; M again: solo.
    assert(display.handleEvent(key('m')));
    blocks(400, counts);
    assert(has("WITH SONG"));
    assert(display.handleEvent(key('m')));
    blocks(400, counts);
    assert(has("SOLO"));
    assert(counts.start == 0 && counts.stop == 0 && counts.cont == 0 && counts.clock == 0);
    assert(requests() == scanRequests);  // zero SysEx, reads or writes
    // Tab stops it, and the transport it started.
    assert(display.handleEvent(tab));
    nothingHeld();
    assert(screen.browsing());
    // Alt+Space is still the panic.
    assert(display.handleEvent(space));
    UIEvent altSpace = space;
    altSpace.alt = true;
    assert(display.handleEvent(altSpace));
    assert(display.handleEvent(esc));
    nothingHeld();
    assert(requests() == scanRequests);
  }

  // --- Every way out ends the hearing and clears the holds -------------------
  const auto hear = [&](bool viaAa) {
    assert(display.handleEvent(viaAa ? aa : altR));
    assert(display.handleEvent(space));
    assert(screen.auditioning());
    Counts warm;
    blocks(20, warm);
    assert(warm.start == 0 && warm.clock == 0);
  };
  {  // Esc
    hear(false);
    assert(display.handleEvent(esc));
    nothingHeld();
  }
  {  // Aa
    hear(false);
    assert(display.handleEvent(aa));
    nothingHeld();
    assert(!has("SEQTRAK IMPORT"));
  }
  {  // Opt
    hear(true);
    assert(display.handleEvent(opt));
    nothingHeld();
  }
  {  // a view change ([ ] cycles HUB / MELODY / DRUMS)
    hear(false);
    assert(display.handleEvent(key(']')));
    nothingHeld();
    assert(!screen.open());
    openDrums();
  }
  {  // Alt+T leaves the Studio
    hear(false);
    assert(display.handleEvent(altT));
    nothingHeld();
    assert(!screen.open());
    openDrums();
  }
  {  // USB lost
    hear(false);
    for (int i = 0; i < 4; ++i) {
      peers[0].now = now++;
      peers[0].pump(reader, false);
      display.update();
    }
    nothingHeld();
    assert(screen.open());
    // The link comes back: the grid is read again (R), as on the device.
    assert(display.handleEvent(esc));  // the browser itself stays open until closed
    assert(display.handleEvent(key('r')));
    scanLanes();
    scanRequests = requests();
  }
  {  // the transport stopped elsewhere (the G0 button)
    hear(true);
    engine.stop();
    display.update();
    display.update();
    nothingHeld();
    assert(display.handleEvent(aa));
  }
  {  // external clock took the transport
    hear(false);
    runtime.setSource(GroovePuterMidi::TransportClockSource::SeqtrakExternal);
    display.update();
    nothingHeld();
    // Hearing does not begin under an external clock.
    assert(display.handleEvent(space));
    assert(!screen.auditioning() && !engine.isPlaying());
    runtime.setSource(GroovePuterMidi::TransportClockSource::GroovePuterInternal);
    assert(display.handleEvent(esc));
  }
  {  // Enter during hearing: stops first and shows the plan
    hear(false);
    assert(display.handleEvent(key('\n')));
    assert(!screen.auditioning() && !engine.isPlaying());
    assert(!runtime.outboundTransportSuppressed() && !GroovePuterOutput::auditionExternalOnly());
    assert(has("MAP 8->7"));
    assert(display.handleEvent(esc));
    assert(display.handleEvent(esc));
    nothingHeld();
  }

  // --- 1..0 mutes while hearing, on the device's drum tracks -----------------
  {
    const auto fn = [&](char k) { UIEvent e = key(k); e.meta = true; return e; };
    const uint32_t revision = GroovePuterState::sceneRevisionState().currentRevision;
    engine.setTrackMuted(3, true);  // a mute set before hearing: the snare
    assert(display.handleEvent(altR));
    // No hearing: a digit only says how to hear; nothing is muted.
    assert(display.handleEvent(key('4')));
    assert(engine.isTrackActive(2) && has("TAB HEAR, THEN 1-0 MUTE"));
    assert(display.handleEvent(space));
    assert(screen.auditioning());
    assert(has("1-0 MUTE  M SOLO"));
    Counts counts;
    blocks(300, counts);
    assert(counts.kickHits > 0 && counts.drumHits > counts.kickHits);
    // Mute the kick: no kick NoteOn reaches MIDI, the other voices go on.
    assert(display.handleEvent(key('4')));
    assert(!engine.isTrackActive(2));
    assert(has("HEAR KICK MUTED"));
    Counts muted;
    blocks(400, muted);
    assert(muted.kickHits == 0 && muted.drumHits > 0 && muted.synthHits == 0);
    // The mute survives a restage (rhythm, variant, group).
    assert(display.handleEvent(scan(GROOVEPUTER_DOWN)));
    assert(display.handleEvent(scan(GROOVEPUTER_RIGHT)));
    assert(display.handleEvent(key('g')));
    Counts restaged;
    blocks(900, restaged);
    assert(restaged.kickHits == 0 && restaged.drumHits > 0);
    // Fn+digit in the browser is the same audition mute: Fn+4 brings the kick back.
    assert(display.handleEvent(fn('4')));
    assert(engine.isTrackActive(2) && has("KICK ON"));
    Counts back;
    blocks(900, back);
    assert(back.kickHits > 0);
    // Key repeat is ignored.
    UIEvent rep = fn('4');
    rep.repeat = true;
    assert(display.handleEvent(rep));
    assert(engine.isTrackActive(2));
    // Mute the kick and the snare (it was muted before hearing: toggle = on).
    assert(display.handleEvent(key('4')));
    assert(display.handleEvent(key('5')));
    assert(!engine.isTrackActive(2) && engine.isTrackActive(3));
    assert(display.handleEvent(key('1')));
    assert(!engine.isTrackActive(0) && has("SYN-A MUTED"));
    assert(display.handleEvent(fn('3')));
    assert(!engine.isTrackActive(10) && has("HEAR DX MUTED"));
    assert(display.handleEvent(key('9')));
    assert(!engine.isTrackActive(6) && !engine.isTrackActive(8));
    // Hearing ends: everything is back as it was before, the snare muted.
    assert(display.handleEvent(space));
    nothingHeld();
    assert(engine.isTrackActive(0) && engine.isTrackActive(2) && !engine.isTrackActive(3));
    assert(engine.isTrackActive(6) && engine.isTrackActive(8) && engine.isTrackActive(10));
    assert(GroovePuterState::sceneRevisionState().currentRevision == revision);
    assert(requests() == scanRequests);
    // Digits are ignored in the preview.
    assert(display.handleEvent(key('\n')));
    assert(has("MAP 8->7"));
    assert(!display.handleEvent(key('4')) || engine.isTrackActive(2));
    assert(engine.isTrackActive(2));
    assert(display.handleEvent(esc));
    assert(display.handleEvent(esc));
    // Every way out restores: Esc, Aa, Opt, Enter, the transport stopping elsewhere.
    for (int how = 0; how < 5; ++how) {
      assert(display.handleEvent(altR));
      assert(display.handleEvent(space));
      assert(display.handleEvent(key('4')));
      assert(display.handleEvent(fn('7')));
      assert(!engine.isTrackActive(2) && !engine.isTrackActive(4));
      if (how == 0) assert(display.handleEvent(esc));
      if (how == 1) assert(display.handleEvent(aa));
      if (how == 2) assert(display.handleEvent(opt));
      if (how == 3) assert(display.handleEvent(key('\n')));
      if (how == 4) {
        engine.stop();
        assert(display.handleEvent(fn('3')));  // stale HEAR key must not edit the project
        assert(engine.isTrackActive(10));
        display.update();
        display.update();
      }
      assert(engine.isTrackActive(2) && engine.isTrackActive(4) && !engine.isTrackActive(3));
      assert(!screen.auditioning());
      if (how == 3) assert(display.handleEvent(esc));
      if (how == 3 || how == 4) {
        while (screen.browsing()) assert(display.handleEvent(esc));
      }
      nothingHeld();
    }
    engine.setTrackMuted(3, false);
    assert(requests() == scanRequests);
    assert(GroovePuterState::sceneRevisionState().currentRevision == revision);
  }

  // --- Fn+1..0 on every SEQTRAK screen ---------------------------------------
  {
    const auto fn = [&](char k) { UIEvent e = key(k); e.meta = true; return e; };
    const bool before = engine.isTrackActive(2);
    // DRUMS grid: the lane stays, nothing is asked of the device.
    assert(screen.open() && !screen.browsing());
    assert(display.handleEvent(key('5')));  // plain 5 selects a lane
    assert(has("HAT2 STEP"));
    assert(display.handleEvent(fn('4')));
    assert(engine.isTrackActive(2) != before && has("HAT2 STEP"));
    assert(has(before ? "KICK MUTED" : "KICK ON"));
    assert(engine.isTrackActive(2) != before);
    assert(display.handleEvent(fn('4')));
    assert(engine.isTrackActive(2) == before);
    assert(requests() == scanRequests);
    // Plain digits are not mutes here.
    assert(display.handleEvent(key('3')));
    assert(engine.isTrackActive(2) == before && has("CLAP STEP"));
    // HUB.
    assert(display.handleEvent(key(']')));  // DRUMS -> HUB
    assert(!screen.open() && GroovePuterUi::ExternalDeviceStudio::hubOpen());
    assert(display.handleEvent(fn('7')));
    assert(!engine.isTrackActive(4) && GroovePuterUi::ExternalDeviceStudio::hubOpen());
    assert(display.handleEvent(fn('7')));
    assert(engine.isTrackActive(4) && requests() == scanRequests);
    // Local mutes are independent of kit-specific MIDI assignments.
    engine.setDrumEngine("SP12");
    assert(engine.currentDrumEngineName() == "SP12");
    assert(display.handleEvent(fn('9')));
    assert(!engine.isTrackActive(6) && !engine.isTrackActive(8) && engine.isTrackActive(9));
    assert(display.handleEvent(fn('9')));
    assert(display.handleEvent(fn('0')));
    assert(!engine.isTrackActive(7) && engine.isTrackActive(8) && engine.isTrackActive(9));
    assert(display.handleEvent(fn('0')));
    engine.setDrumEngine("808");
    assert(display.handleEvent(fn('9')));
    assert(!engine.isTrackActive(8));
    assert(display.handleEvent(fn('9')));
    // Back to the drums grid for the rest.
    openDrums();
  }

  // On a normal page Fn+digit still jumps and plain digits still mute.
  {
    GroovePuterUi::ExternalDeviceStudio::close();
    display.goToPage(WorkflowPages::kSynthA);
    const bool kick = engine.isTrackActive(2);
    const bool dx = engine.isTrackActive(10);
    assert(display.handleEvent(key('3')));
    assert(engine.isTrackActive(10) != dx && engine.isTrackActive(2) == kick);
    assert(display.handleEvent(key('3')));
    assert(display.handleEvent(key('4')));
    assert(engine.isTrackActive(2) != kick && engine.isTrackActive(10) == dx);
    assert(display.handleEvent(key('4')));
    UIEvent jump = key('1');  // Fn+1 = SYNTH A (Fn+5 is HUB OVERVIEW)
    jump.meta = true;
    const int page = display.currentPageIndex();
    assert(display.handleEvent(jump));
    assert(display.currentPageIndex() == page && page == WorkflowPages::directJumpPage('1'));
    assert(engine.isTrackActive(2) == kick);
    openDrums();
  }

  // --- Hearing never touches Scene, Undo, mutes or the device ----------------
  assert(std::memcmp(sceneBefore.data(), &engine.sceneManager().currentScene(), sizeof(Scene)) == 0);
  for (int i = 0; i < 11; ++i) assert(engine.isTrackActive(i) == !mutedBefore[i]);
  assert(GroovePuterUndo::undoOwner().kind() == undoKind);
  assert(GroovePuterUndo::undoOwner().payloadSize() == undoSize);
  assert(requests() == scanRequests);

  // --- The local DRUMS browser and this one hear the same rhythm -------------
  {
    assert(display.handleEvent(altR));
    assert(display.handleEvent(scan(GROOVEPUTER_DOWN)));
    assert(display.handleEvent(scan(GROOVEPUTER_DOWN)));
    assert(display.handleEvent(scan(GROOVEPUTER_RIGHT)));
    const RhythmBrowser::Selection chosen = screen.import_->selection();
    assert(display.handleEvent(space));
    Counts counts;
    blocks(10, counts);
    assert(engine.auditionDrums_() != nullptr);
    const DrumPatternSet device = *engine.auditionDrums_();
    assert(display.handleEvent(esc));
    assert(display.handleEvent(altT));  // leave the Studio; the local page takes over
    nothingHeld();

    DrumSequencerPage local(gfx, engine, guard);
    local.setBoundaries(Rect{0, 0, 240, 135});
    local.onEnter(0);
    UIEvent localAa = aa;
    assert(local.handleEvent(localAa));
    assert(local.browserOpen_);
    local.browser_ = chosen;  // the same selection
    UIEvent hear = space;
    assert(local.handleEvent(hear));
    assert(local.audition_.active());
    Counts localCounts;
    blocks(10, localCounts);
    assert(engine.auditionDrums_() != nullptr);
    assert(std::memcmp(device.voices, engine.auditionDrums_()->voices, sizeof(device.voices)) == 0);
    RhythmBrowser::Workspace ws{};
    RhythmBrowser::Candidate expected{};
    assert(chosen.materialize(1, ws, expected));
    assert(std::memcmp(expected.drums.voices, device.voices, sizeof(device.voices)) == 0);
    // The local hearing keeps its MIDI behaviour: it published the Start.
    assert(localCounts.start == 1);
    UIEvent escKey = esc;
    assert(local.handleEvent(escKey));
    assert(!engine.isPlaying());
    local.onExit();
  }
  // An external STOP can race the first due recovery, before page.tick().
  // The recovery image must contain the project mix, including a partial P1.
  display.goToPage(WorkflowPages::kDrums);
  assert(PatternPagingService::setProjectName(storage.getCurrentSceneName()));
  engine.setTrackMuted(10, false);
  engine.setTrackMuted(6, false);
  engine.setTrackMuted(8, true);
  GroovePuterState::markSceneMutated();
  display.update();
  assert(display.recovery_save_pending_);
  assert(display.handleEvent(aa));
  assert(display.handleEvent(space));
  assert(engine.isPlaying());
  assert(display.handleEvent(key('3')));
  assert(display.handleEvent(key('9')));
  assert(!engine.isTrackActive(10) && !engine.isTrackActive(6) && !engine.isTrackActive(8));
  const auto beforeWrites = storage.writes;
  display.recovery_save_due_ms_ = millis();
  engine.stop();
  display.update();
  display.update();
  assert(engine.isTrackActive(10) && engine.isTrackActive(6) && !engine.isTrackActive(8));
  assert(storage.writes == beforeWrites + 1);
  assert(!storage.dxMuted && !storage.midMuted && storage.rimMuted);
  assert(!display.recovery_save_pending_);
  std::puts("SEQTRAK rhythm audition PASS");
  return 0;
}
