#include <cstdlib>
#include "src/input/performance_keyboard.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/workflow_mode.h"
#include "src/ui/seqtrak_drums.h"
#include "seqtrak_drum_fixture.h"
#include "seqtrak_ui_screen.h"
#include "src/ui/pages/synth_sequencer_page.h"
#include "src/ui/pages/drum_sequencer_page.h"
#include "src/ui/seqtrak_editor.h"
#include "platform_sdl/scene_storage_sdl.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <filesystem>
#include <unistd.h>
SerialMock Serial;
SDMock SD;

using namespace seqtrak;
struct Device {
  Assembler assembler{0};
  seqtrak::Frame response{};
  unsigned packets{};
  bool writing{}, copied{}, pickup{};
  // Status 01 10 20: 1 while the SEQTRAK transport plays. statusReads counts the polls.
  uint8_t playing{};
  unsigned statusReads{};
  bool insertionTest{}, inserted{};
  // Byte 7 of a part's event frames is part<<4: 0x20 is part 2 (the default here), 0x00 part 1.
  uint8_t expectByte7{0x20};
  // Optional note model: Add frames insert at their index, event reads answer from it.
  bool useModel{};
  std::vector<std::array<uint8_t, 8>> model;
  bool dropReads{};
  bool barPasteTest{};
  std::vector<std::array<uint8_t, 8>> pasteNotes;
  std::array<uint8_t,8> insertedNote{};
  // Move/Gate writes (frame type 0x73): the replaced event, as it went on the wire.
  unsigned moveWrites{};
  uint8_t moveIndex{};
  std::array<uint8_t,8> movedNote{};
  uint8_t project{};
  bool send(Packet packet) {
    if (packet.bytes[0]==4 && packet.bytes[1]==0xf0 && packet.bytes[3]==0x10)
      writing=true;
    if (writing) ++packets;
    if (assembler.consume(packet)!=AssembleResult::Complete) return true;
    auto f=assembler.frame();
    if (dropReads && f.bytes[2]!=0x10) return true;
    if (f.bytes[2]==0x10) {
      if (f.bytes[6]==0x73) {
        ++moveWrites;
        moveIndex=f.bytes[8];
        for (unsigned i=0;i<8;++i) movedNote[i]=f.bytes[9+i];
        if (useModel && moveIndex<model.size()) model[moveIndex]=movedNote;
        writing=false;
        return true;
      }
      if (barPasteTest) {
        assert(f.bytes[7] == 0);
        assert(f.bytes[6] == 0x72);
        std::array<uint8_t, 8> note{};
        for (unsigned i = 0; i < 8; ++i) note[i] = f.bytes[9 + i];
        pasteNotes.push_back(note);
        writing = false;
        return true;
      }
      assert(f.bytes[7]==expectByte7);
      if (insertionTest) {
        assert(f.bytes[6]==0x72 && !inserted);
        for (unsigned i=0;i<8;++i) insertedNote[i]=f.bytes[9+i];
        if (useModel) {
          std::array<uint8_t, 8> note{};
          for (unsigned i=0;i<8;++i) note[i]=f.bytes[9+i];
          assert(f.bytes[8] <= model.size());
          model.insert(model.begin()+f.bytes[8], note);
        }
        inserted=true; writing=false; return true;
      }
      if (!copied) {
        assert(f.bytes[6]==0x72 && f.bytes[8]==0 && f.bytes[9]*128+f.bytes[10]==180);
      } else {
        assert(f.bytes[6]==0x74 && f.bytes[8]==1 && f.size==10);
      }
      copied=!copied;
      writing=false;
      return true;
    }
    response=f; response.bytes[2]=0x10; response.size=9;
    if (f.bytes[6]==0x75) {
      if (useModel && f.bytes[7]==expectByte7) {
        const unsigned at=f.bytes[8];
        if (at<model.size()) for (auto b : model[at]) response.bytes[response.size++]=b;
        response.bytes[response.size++]=0xf7;
        return true;
      }
      if (barPasteTest && f.bytes[7] == 0) {
        if (f.bytes[8] < pasteNotes.size())
          for (auto b : pasteNotes[f.bytes[8]]) response.bytes[response.size++] = b;
        response.bytes[response.size++] = 0xf7;
        return true;
      }
      if (insertionTest && inserted && f.bytes[7]==expectByte7 && f.bytes[8]==1)
        for (auto b : insertedNote) response.bytes[response.size++]=b;
      if (f.bytes[7]==0x20 && copied && f.bytes[8]==1)
        for (auto b : {1,52,0,126,100,64,0,120}) response.bytes[response.size++]=b;
      if (f.bytes[7]==0 && f.bytes[8]==1)
        for (auto b : {1,52,0,66,90,64,0,120}) response.bytes[response.size++]=b;
      if (pickup && f.bytes[8]==2)
        for (auto b : {0,30,0,70,90,64,2,104}) response.bytes[response.size++]=b;
      if (!f.bytes[8]) {
        for (auto b : {0,60,0}) response.bytes[response.size++]=b;
        response.bytes[response.size++]=pickup ? 64 : 126;
        response.bytes[response.size++]=100;
        response.bytes[response.size++]=64;
        response.bytes[response.size++]=pickup ? 3 : 0;
        response.bytes[response.size++]=pickup ? 96 : 120;
      }
    } else if (f.bytes[6]==1 && f.bytes[8]==0x15) {
      response.bytes[response.size++]=project;
    } else if (f.bytes[8]==0x16) {
      response.bytes[response.size++]=0; response.bytes[response.size++]=16;
    } else if (f.bytes[6]==1 && f.bytes[7]==0x10 && f.bytes[8]==0x20) {
      ++statusReads;
      response.bytes[response.size++]=playing;
    } else response.bytes[response.size++]=0;
    response.bytes[response.size++]=0xf7;
    return true;
  }
  void deliver(Reader& reader,unsigned now,unsigned generation=1) {
    if (!response.size) return;
    for(unsigned i=0;i<response.size;i+=3) {
      unsigned n=response.size-i; Packet p{}; p.bytes[0]=n>3?4:4+n;
      for(unsigned j=0;j<3&&j<n;++j) p.bytes[j+1]=response.bytes[i+j];
      if (reader.engaged()) reader.receive(p,now,generation);  // dispatcher gate
    }
    response={};
  }
};
int main() {
  const auto out = std::filesystem::absolute("build/seqtrak-device-ui");
  std::filesystem::create_directories(out);
  Screen gfx;
  gfx.begin();
  auto dir = (std::filesystem::temp_directory_path() / "gp-seqtrak-XXXXXX").string();
  const auto* created = mkdtemp(dir.data());
  assert(created);
  const std::filesystem::path root(created);
  std::filesystem::current_path(root);
  SD.setRoot(root);
  assert(PatternPagingService::setProjectName("test"));
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine{44100,&storage};
  engine.init();
  engine.sceneManager().currentScene().materialSlots[0][0].id = {42};
  AudioGuard guard{[](void*) {}, [](void*) {}, &engine};
  SynthSequencerPage page(gfx,engine,guard,0);
  auto& editor=seqtrak::editor(); auto& reader=deviceReader(); Device device;
  {
    MusicalEventRouter router;
    PerformanceKeyboard keyboard(router);
    MiniAcidDisplay display(gfx,engine,keyboard);
    display.setAudioGuard(guard);
    display.dismissSplash();
    display.goToPage(WorkflowPages::kDrums);
    auto& screen=seqtrak::drumPatterns();
    const auto localSlot=engine.sceneManager().getCurrentDrumPatternIndex();
    UIEvent shortcut{}; shortcut.event_type=GROOVEPUTER_KEY_DOWN; shortcut.alt=true; shortcut.key='t';
    auto& profile=GroovePuterMidi::midiDeviceProfileRuntime();
    profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
    assert(display.handleEvent(shortcut) && screen.open());
    uint32_t drumNow = 0;
    std::array<DrumPeer, kDrumLanes> peers{};
    auto scanDrums = [&](bool failKick = false) {
      static constexpr const char* names[] = {"KICK","SNARE","CLAP","HAT1","HAT2","PERC1","PERC2"};
      for (unsigned lane = 0; lane < kDrumLanes; ++lane) {
        peers[lane] = DrumPeer{};
        peers[lane].lane = lane;
        peers[lane].length = lane == 6 ? 128 : 64;
        peers[lane].fourOnFloor = true;
        if (lane == 0 && failKick) peers[lane].fault = DrumPeer::Fault::Type;
        const uint32_t prevRev = reader.drumView() ? reader.drumView()->revision : 0;
        bool complete = false;
        for (unsigned i = 0; i < 5000 && !complete; ++i) {
          peers[lane].now = drumNow++;
          peers[lane].pump(reader);
          const bool laneReady = reader.drumView() &&
              reader.drumView()->globalPart == lane &&
              reader.drumView()->revision != prevRev;
          screen.tick(false, drumNow);
          if (lane == 0 && failKick) {
            if (peers[lane].types >= 1u) {
              gfx.text.clear(); screen.draw(gfx);
              complete = gfx.text.find("N/A\n") != std::string::npos;
            }
          } else if (laneReady) {
            gfx.text.clear(); screen.draw(gfx);
            assert(gfx.text.find(std::string(names[lane]) + "\n") != std::string::npos);
            complete = true;
          }
        }
        assert(complete);
      }
    };
    scanDrums();
    gfx.text.clear(); display.update();
    assert(gfx.text.find("KICK")!=std::string::npos);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    assert(gfx.text.find("ENT EDIT")!=std::string::npos);
#else
    assert(gfx.text.find("READ ONLY")!=std::string::npos);
#endif
    assert(gfx.text.find("KICK STEP 1/64")!=std::string::npos);
    gfx.capture(out / "drums-kick.bmp");
    auto jumpPage=shortcut;
    jumpPage.key='4';
    assert(display.handleEvent(jumpPage));
    assert(display.currentPageIndex()==WorkflowPages::kDrums && screen.open());
    UIEvent select{}; select.event_type=GROOVEPUTER_KEY_DOWN; select.key='7';
    assert(display.handleEvent(select));
    UIEvent jump{}; jump.event_type=GROOVEPUTER_KEY_DOWN;
    jump.scancode=GROOVEPUTER_RIGHT; jump.ctrl=true;
    for (unsigned i=0;i<4;++i) assert(display.handleEvent(jump));
    gfx.text.clear(); display.update();
    assert(gfx.text.find("PERC2 STEP 65/128")!=std::string::npos);
    gfx.capture(out / "drums-128.bmp");
    // A notification marks the cached grid while retaining the selected step.
    reader.receive(Packet{{4,0xf0,0x43,0x10}},drumNow,1);
    reader.receive(Packet{{4,0x7f,0x1c,0x0c}},drumNow,1);
    reader.receive(Packet{{4,0x70,0x26,0}},drumNow,1);
    reader.receive(Packet{{6,64,0xf7,0}},drumNow++,1);
    gfx.text.clear(); display.update();
    assert(gfx.text.find("CHANGED")!=std::string::npos);
    assert(gfx.text.find("PERC2 STEP 65/128")!=std::string::npos);
    UIEvent refresh{}; refresh.event_type=GROOVEPUTER_KEY_DOWN; refresh.key='r';
    assert(display.handleEvent(refresh));
    display.update();
    scanDrums(true);
    gfx.text.clear(); display.update();
    assert(gfx.text.find("N/A")!=std::string::npos);
    assert(gfx.text.find("PERC2 STEP 65/128")!=std::string::npos);
    gfx.capture(out / "drums-timeout.bmp");
    DrumPeer perc;
    perc.now=drumNow+1000;
    select.key=27;
    assert(display.handleEvent(select) && !screen.open());
    perc.pump(reader);
    assert(!reader.engaged() && !reader.view() && !reader.drumView());
    assert(engine.sceneManager().getCurrentDrumPatternIndex()==localSlot);
    gfx.text.clear(); display.update();
    assert(gfx.text.find("Alt+T SEQTRAK")!=std::string::npos);
    UIEvent toSynthA=shortcut; toSynthA.key='1';  // Alt+1 = SYNTH A (Alt+4 is now HUB OVERVIEW)
    assert(display.handleEvent(toSynthA));
    assert(display.currentPageIndex()==WorkflowPages::kSynthA);
    shortcut.key=0; shortcut.scancode=GROOVEPUTER_T;
    assert(display.handleEvent(shortcut) && editor.open());
    // Plain 4 visits Drums, Alt+T always returns to the local page.
    auto melodyPull = [&](unsigned generation=1) {
      for (unsigned i=0;i<2000 && !reader.view();++i) {
        reader.service(perc.now,generation,true,true,true,[&](Packet p){return device.send(p);});
        device.deliver(reader,perc.now++,generation);
        editor.tick(false);
      }
      assert(reader.view() && reader.view()->localPart==0);
    };
    melodyPull();
    UIEvent right{}; right.event_type=GROOVEPUTER_KEY_DOWN; right.scancode=GROOVEPUTER_RIGHT;
    for (int i=0;i<5;++i) assert(display.handleEvent(right));
    UIEvent plainFour{}; plainFour.event_type=GROOVEPUTER_KEY_DOWN; plainFour.key='4';
    {
      assert(display.handleEvent(plainFour) && screen.open() && !editor.open());
      // Switching back cancels any in-progress multi-lane read.
      gfx.text.clear(); display.update();
      assert(gfx.text.find("SEQTRAK DRUMS")!=std::string::npos);
      assert(display.handleEvent(select) && !screen.open() && editor.open());
      melodyPull();
      gfx.text.clear(); display.update();
      assert(gfx.text.find("B1.06  ENTER ADD")!=std::string::npos);
      assert(display.currentPageIndex()==WorkflowPages::kSynthA && !device.packets);
    }
    device.response.bytes={0xf0,0x43,0x10,0x7f,0x1c,0x0c,0x74,0,1,0xf7};
    device.response.size=10;
    device.deliver(reader,perc.now++);
    gfx.text.clear(); display.update();
    assert(gfx.text.find("CHANGED")!=std::string::npos && gfx.text.find("B1.06  ENTER ADD")!=std::string::npos);
    gfx.capture(out / "melody-changed.bmp");
    // Physical disconnect invalidates the wire. A fresh read of an identical
    // pattern restores the visible position, without a write or automatic pull.
    reader.service(perc.now++,2,false,false,true,[&](Packet){assert(false);return false;});
    for (unsigned i=0;i<100;++i) editor.tick(false,10000+i*100);
    gfx.text.clear(); display.update();
    assert(gfx.text.find("STALE")!=std::string::npos && gfx.text.find("B1.06  ENTER ADD")!=std::string::npos);
    assert(!reader.engaged() && !device.packets);
    assert(gfx.text.find("STALE")!=std::string::npos);
    gfx.capture(out / "melody-stale.bmp");
    assert(display.handleEvent(refresh));
    melodyPull(2);
    gfx.text.clear(); display.update();
    assert(gfx.text.find("B1.06  ENTER ADD")!=std::string::npos && !device.packets);
    // Fn+1..0 mutes on MELODY too: the part and the cursor stay, nothing is
    // sent to the device, a NEW NOTE draft is not touched, repeat is ignored.
    {
      const auto revision = GroovePuterState::sceneRevisionState().currentRevision;
      UIEvent fn3{}; fn3.event_type=GROOVEPUTER_KEY_DOWN; fn3.key='3'; fn3.meta=true;
      const bool kickActive = engine.isTrackActive(2);
      assert(display.handleEvent(fn3));
      assert(engine.isTrackActive(2) != kickActive && editor.open() && !screen.open());
      gfx.text.clear(); display.update();
      assert(gfx.text.find("B1.06  ENTER ADD")!=std::string::npos);
      assert(gfx.text.find(kickActive ? "KICK MUTED" : "KICK ON")!=std::string::npos);
      fn3.repeat=true;
      assert(display.handleEvent(fn3));
      assert(engine.isTrackActive(2) != kickActive);
      fn3.repeat=false;
      UIEvent altE{}; altE.event_type=GROOVEPUTER_KEY_DOWN; altE.alt=true; altE.key='e';
      assert(display.handleEvent(altE));
      gfx.text.clear(); display.update();
      assert(gfx.text.find("NEW NOTE")!=std::string::npos);
      assert(display.handleEvent(fn3));
      assert(engine.isTrackActive(2) == kickActive);
      gfx.text.clear(); display.update();
      assert(gfx.text.find("NEW NOTE")!=std::string::npos);
      UIEvent esc{}; esc.event_type=GROOVEPUTER_KEY_DOWN; esc.key=27;
      assert(display.handleEvent(esc));
      gfx.text.clear(); display.update();
      assert(gfx.text.find("NEW NOTE")==std::string::npos);
      assert(editor.open() && !device.packets);
      // Outside a hearing it is the normal global mute, scene mark included.
      assert(GroovePuterState::sceneRevisionState().currentRevision != revision);
    }
    // Switching is blocked while a destructive action is being reviewed.
    for (int i=0;i<4;++i) {
      right.scancode=GROOVEPUTER_LEFT;
      assert(display.handleEvent(right));
    }
    UIEvent del{}; del.event_type=GROOVEPUTER_KEY_DOWN; del.key=8;
    assert(display.handleEvent(del));
    assert(display.handleEvent(plainFour) && !screen.open() && editor.open());
    assert(display.handleEvent(select) && editor.open());
    right.scancode=GROOVEPUTER_LEFT;
    assert(display.handleEvent(right));
    assert(display.handleEvent(select) && !editor.open());
    perc.pump(reader);
    assert(!reader.engaged());
    display.goToPage(WorkflowPages::kDrums);
    profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::GeneralMidi);
    display.handleEvent(shortcut);
    assert(!screen.open() && !reader.engaged());
    profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
    engine.start();
    assert(display.handleEvent(shortcut) && !screen.open() && !reader.engaged());
    engine.stop();
    DrumSequencerPage localDrums(gfx,engine,guard);
    UIEvent tab{}; tab.event_type=GROOVEPUTER_APPLICATION_EVENT;
    tab.app_event_type=GROOVEPUTER_APP_EVENT_MULTIPAGE_DOWN;
    // SOUND is the only tab after GRID (AUTO removed); SAMPLES exists in SDL only.
    for (int n : {1}) {
      assert(localDrums.handleEvent(tab) && localDrums.activePageIndex()==n);
      // SOUND controls the entire kit. There is no individual voice to preselect.
      assert(localDrums.handleEvent(shortcut) && seqtrak::studio().hubOpen());
      assert(localDrums.handleEvent(shortcut) && !seqtrak::studio().anyOpen());
      perc.pump(reader);
      assert(!reader.engaged() && localDrums.activePageIndex()==n);
    }
    std::puts("drum grid shortcut and navigation PASS");
  }
  unsigned now=0;
  auto step=[&](){reader.service(now,1,true,true,true,[&](Packet p){return device.send(p);}); device.deliver(reader,now++); editor.tick(false);};
  editor.enter(engine,guard,0);
  while (!reader.view() && now<500) step();
  assert(reader.view()); editor.tick(false);
  {
    MusicalEventRouter router;
    PerformanceKeyboard keyboard(router);
    MiniAcidDisplay display(gfx,engine,keyboard);
    display.setAudioGuard(guard);
    display.dismissSplash();
    UIEvent space{}; space.event_type=GROOVEPUTER_KEY_DOWN; space.key=' ';
    assert(display.handleEvent(space) && engine.isPlaying());
    editor.tick(true);
    assert(editor.open());
    const auto sessionBeforeStop = reader.view()->sessionId;
    assert(display.handleEvent(space) && !engine.isPlaying());
    editor.tick(false);
    assert(editor.open());
    for (unsigned i = 0; i < 500 && reader.status() == SessionState::Reading; ++i) step();
    assert(reader.view() && reader.view()->sessionId > sessionBeforeStop);
  }
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("AUTO?") != std::string::npos);
  auto key = [&](char k) {
    UIEvent e{}; e.event_type=GROOVEPUTER_KEY_DOWN; e.key=k; editor.handle(e);
  };
  auto nav = [&](KeyScanCode code) {
    UIEvent e{}; e.event_type=GROOVEPUTER_KEY_DOWN; e.scancode=code; editor.handle(e);
  };
  auto readPart = [&](char part) {
    key(part);
    for (int i=0; i<500 && (!reader.view() || reader.view()->localPart!=part-'1'); ++i) step();
    assert(reader.view() && reader.view()->localPart==part-'1');
  };
  // An empty roll step survives both part changes and closing the editor.
  for (int i=0;i<3;++i) nav(GROOVEPUTER_RIGHT);
  gfx.text.clear(); page.draw(gfx); assert(gfx.text.find("B1.04  ENTER ADD")!=std::string::npos);
  readPart('2'); readPart('1');
  gfx.text.clear(); page.draw(gfx); assert(gfx.text.find("B1.04  ENTER ADD")!=std::string::npos);
  editor.close(); editor.enter(engine,guard,0);
  for (int i=0;i<500 && !reader.view();++i) step();
  assert(reader.view());
  gfx.text.clear(); page.draw(gfx); assert(gfx.text.find("B1.04  ENTER ADD")!=std::string::npos);
  // A different project on the same cable and pattern must not inherit S4.
  editor.close(); device.project=1; editor.enter(engine,guard,0);
  for (int i=0;i<500 && !reader.view();++i) step();
  assert(reader.view() && reader.view()->project==1);
  gfx.text.clear(); page.draw(gfx); assert(gfx.text.find("F#9  STEP 01   GATE 120    VEL 100")!=std::string::npos);
  for (int i=0;i<3;++i) nav(GROOVEPUTER_RIGHT);
  // List selection is restored by note time and pitch, rather than dense index.
  nav(GROOVEPUTER_LEFT); nav(GROOVEPUTER_LEFT); key('v');
  gfx.text.clear(); page.draw(gfx); assert(gfx.text.find("NOTE 2/2  T00180")!=std::string::npos);
  readPart('2'); readPart('1');
  gfx.text.clear(); page.draw(gfx); assert(gfx.text.find("NOTE 2/2  T00180")!=std::string::npos);
  key('v');
  assert(gfx.text.find("1/4 BEAT")!=std::string::npos);
  // Preserve the visible cursor through a lost read and close during SYNC.
  device.dropReads=true; key('r');
  gfx.text.clear(); page.draw(gfx); assert(gfx.text.find("SYNC")!=std::string::npos);
  for (unsigned i=0;i<5000 && reader.status()!=SessionState::Timeout;++i) step();
  assert(reader.status()==SessionState::Timeout);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("TIMEOUT")!=std::string::npos && gfx.text.find("F#4  STEP 02   GATE 120    VEL 90")!=std::string::npos);
  for (int i=0;i<10;++i) step();
  assert(reader.status()==SessionState::Timeout);
  editor.close(); device.dropReads=false; editor.enter(engine,guard,0);
  for (int i=0;i<2000 && !reader.view();++i) step();
  assert(reader.view());
  gfx.text.clear(); page.draw(gfx); assert(gfx.text.find("F#4  STEP 02   GATE 120    VEL 90")!=std::string::npos);
  key('r');
  editor.close(); editor.enter(engine,guard,0);
  for (int i=0;i<2000 && !reader.view();++i) step();
  assert(reader.view());
  gfx.text.clear(); page.draw(gfx); assert(gfx.text.find("F#4  STEP 02   GATE 120    VEL 90")!=std::string::npos);
  // Notifications mark the data changed, without automatic reads.
  auto revision=reader.view()->revision;
  device.response.bytes={0xf0,0x43,0x10,0x7f,0x1c,0x0c,0x74,0,1,0xf7};
  device.response.size=10;
  device.deliver(reader,now++);
  editor.tick(false,2000);
  // Repeated notifications must not cause a read storm.
  device.response.bytes={0xf0,0x43,0x10,0x7f,0x1c,0x0c,0x74,0,1,0xf7};
  device.response.size=10;
  device.deliver(reader,now++);
  editor.tick(false,2140);
  assert(reader.view());
  editor.tick(false,2151);
  assert(reader.view() && reader.view()->revision==revision);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("CHANGED")!=std::string::npos);
  key('r');
  assert(!reader.view());
  for (int i=0;!reader.view() && i<500;++i) step();
  assert(reader.view() && reader.view()->revision!=revision && !device.packets);
  reader.invalidate();
  editor.tick(false,5000);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("STALE")!=std::string::npos);
  key(8);
  assert(editor.open());
  key(127);
  assert(editor.open());
  key('r');
  for (int i=0;!reader.view() && i<500;++i) step();
  assert(reader.view() && !device.packets);
  device.pickup=true;
  key('1');
  for (int i=0;!reader.view() && i<500;++i) step();
  assert(reader.view() && reader.view()->count==3);
  // The first C confirms the visible chord note, subsequent C selects the next.
  // Backspace on an ambiguous chord must not choose a note implicitly.
  // Plain Left wraps now, so walk to step 0 and stop there (old: 16 Lefts relied on the clamp).
  for (int i=0;i<16 && editor.focusStep()!=0;++i) nav(GROOVEPUTER_LEFT);
  key(8);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("C SELECT NOTE")!=std::string::npos);
  key('c');
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("1/2")!=std::string::npos);
  key(8);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("DELETE ")!=std::string::npos);
  key(27);
  key('c');
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("2/2")!=std::string::npos);
  // Step 3 is covered by several sustained notes without an onset there.
  nav(GROOVEPUTER_RIGHT); nav(GROOVEPUTER_RIGHT);
  key(8);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("C SELECT NOTE")!=std::string::npos);
  key('c');
  key(8);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("DELETE ")!=std::string::npos);
  key(27);
  // At step 5 only the long first note remains, so it is unambiguous.
  nav(GROOVEPUTER_RIGHT); nav(GROOVEPUTER_RIGHT);
  key(8);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("DELETE ")!=std::string::npos);
  key(27);
  for (int i=0;i<4;++i) nav(GROOVEPUTER_LEFT);
  key('v');
  nav(GROOVEPUTER_UP);
  nav(GROOVEPUTER_DOWN);  // The pickup note is now the first sorted row.
  UIEvent down{}; down.event_type=GROOVEPUTER_KEY_DOWN; down.scancode=GROOVEPUTER_DOWN;
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("T00060")!=std::string::npos);
  key('k'); key('\n');
  down.scancode=GROOVEPUTER_UP; editor.handle(down);
  key(8);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("STEP 16 TICK 30") != std::string::npos);
  key(27); key('v');
  device.pickup=false;
  UIEvent part{}; part.event_type=GROOVEPUTER_KEY_DOWN; part.key='3'; editor.handle(part);
  for (int i=0;(!reader.view() || reader.view()->localPart != 2) && i<500;++i) step();
  assert(reader.view() && reader.view()->localPart == 2);
  editor.tick(false);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("RAW") != std::string::npos);
  auto& clock = GroovePuterMidi::transportClockRuntime();
  clock.setSource(GroovePuterMidi::TransportClockSource::SeqtrakExternal);
  clock.setExternalFollowEnabled(true);
  UIEvent event{}; event.event_type=GROOVEPUTER_KEY_DOWN; event.key='i'; editor.handle(event); editor.serviceImport();
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("DISABLE MIDI FOLLOW") != std::string::npos);
  clock.setSource(GroovePuterMidi::TransportClockSource::GroovePuterInternal);
  event={}; event.event_type=GROOVEPUTER_KEY_DOWN; event.key='i'; editor.handle(event); editor.serviceImport();
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("K ALIGN GRID FIRST") != std::string::npos);
  event={}; event.event_type=GROOVEPUTER_KEY_DOWN; event.key='k'; editor.handle(event);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("GRID OFFSET 60 TICKS") != std::string::npos);
  event={}; event.event_type=GROOVEPUTER_KEY_DOWN; event.key='\n'; editor.handle(event);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("GRID") != std::string::npos);
  nav(GROOVEPUTER_RIGHT);
  editor.close(); editor.enter(engine,guard,0);
  for (int i=0;i<2000 && !reader.view();++i) step();
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("GRID")!=std::string::npos && gfx.text.find("B1.02  ENTER ADD")!=std::string::npos);
  nav(GROOVEPUTER_LEFT);
  event={}; event.event_type=GROOVEPUTER_KEY_DOWN; event.key='i'; editor.handle(event); editor.serviceImport();
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("IMPORT 1 NOTES") != std::string::npos);
  event={}; event.event_type=GROOVEPUTER_KEY_DOWN; event.key='\n'; editor.handle(event); editor.serviceImport();
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("IMPORTED") != std::string::npos);
  assert(device.packets == 0);
  auto press = [&](char key) {
    UIEvent e{}; e.event_type=GROOVEPUTER_KEY_DOWN; e.key=key; editor.handle(e);
  };
  UIEvent pitch{}; pitch.event_type=GROOVEPUTER_KEY_DOWN; pitch.scancode=GROOVEPUTER_DOWN;
  editor.handle(pitch);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("PITCH 126>125")!=std::string::npos);
  key(27);
  key('v'); pitch.scancode=GROOVEPUTER_LEFT; editor.handle(pitch);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("PITCH 126>125")!=std::string::npos);
  key(27); key('v');
  for (char k : {'d','\b'}) {
    press(k);
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find(k=='d' ? "DUPLICATE " : "DELETE ") != std::string::npos);
    press(27);
    step();
    assert(device.packets==0 && reader.view());
  }
  for (char action : {'d','\b'}) {
    press(action);
    press('\n');
    for (unsigned i=0;i<500 && !reader.editFinished();++i) step();
    assert(reader.editSucceeded() && reader.view());
    assert(reader.view()->count==(action=='d'?2:1));
    if (action=='d') {
      press('r');
      gfx.text.clear(); page.draw(gfx);
      assert(gfx.text.find("SYNC")!=std::string::npos);
      for (unsigned i=0;i<500 && !reader.view();++i) step();
      assert(reader.view());
    }
  }
  assert(device.packets==10);
  // Plain Enter on an occupied step cannot accidentally repeat a write.
  device.packets=0;
  nav(GROOVEPUTER_LEFT);
  press('\n');
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("ALT+ENTER ADD CHORD")!=std::string::npos);
  assert(device.packets==0 && reader.view());
  // Alt+Enter on the occupied step opens NEW NOTE prefilled from the note under the cursor.
  // Nothing is sent until Enter; a same pitch is refused in the window; Esc and key repeat
  // do nothing; a changed pitch sends exactly one insert.
  {
    UIEvent altEnter{}; altEnter.event_type=GROOVEPUTER_KEY_DOWN; altEnter.alt=true; altEnter.key='\n';
    editor.handle(altEnter);
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find("NEW NOTE")!=std::string::npos);
    assert(device.packets==0 && reader.view());
    const int prefilled = editor.insertDraftPitch();
    press('\n');
    gfx.text.clear(); page.draw(gfx);
    assert(std::string(UI::publishedShellInfoLeft()).find("SAME NOTE OVERLAP")!=std::string::npos);
    assert(gfx.text.find("NEW NOTE")!=std::string::npos && device.packets==0);
    press(27);
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find("NEW NOTE")==std::string::npos && device.packets==0);
    altEnter.repeat=true; editor.handle(altEnter);
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find("NEW NOTE")==std::string::npos && device.packets==0);
    altEnter.repeat=false; editor.handle(altEnter);
    nav(GROOVEPUTER_RIGHT);
    const int changed = editor.insertDraftPitch();
    assert(changed!=prefilled);
    device.insertionTest=true; device.inserted=false;
    press('\n');
    for (unsigned i=0;i<500 && !reader.editFinished();++i) step();
    assert(reader.editSucceeded() && device.inserted && device.insertedNote[3]==changed);
    device.insertionTest=false; device.inserted=false;
    press('r');
    for (unsigned i=0;i<500 && !reader.view();++i) step();
    assert(reader.view());
    device.packets=0;
  }
  // One Enter on an empty step starts a single checked, verified insertion.
  nav(GROOVEPUTER_RIGHT); nav(GROOVEPUTER_RIGHT);
  device.insertionTest=true;
  press('\n'); press('\n');
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("APPLY?")==std::string::npos);
  for (unsigned i=0;i<500 && !reader.editFinished();++i) step();
  assert(reader.editSucceeded() && device.inserted && device.packets==6);
  press('\n');
  assert(device.packets==6);
  device.insertionTest=false; device.inserted=false;
  press('r');
  for (unsigned i=0;i<500 && !reader.view();++i) step();
  assert(reader.view());
  device.packets=0;
  nav(GROOVEPUTER_LEFT);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("B1.02  ENTER ADD")!=std::string::npos);
  // Alt+Enter on this empty step still adds immediately, with no NEW NOTE window.
  {
    UIEvent altEnter{}; altEnter.event_type=GROOVEPUTER_KEY_DOWN; altEnter.alt=true; altEnter.key='\n';
    device.insertionTest=true; device.inserted=false;
    editor.handle(altEnter);
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find("NEW NOTE")==std::string::npos);
    for (unsigned i=0;i<500 && !reader.editFinished();++i) step();
    assert(reader.editSucceeded() && device.inserted);
    device.insertionTest=false; device.inserted=false;
    press('r');
    for (unsigned i=0;i<500 && !reader.view();++i) step();
    assert(reader.view());
    device.packets=0;
  }
  UIEvent back{}; back.event_type=GROOVEPUTER_KEY_DOWN; back.scancode=GROOVEPUTER_LEFT;
  editor.handle(back);
  {
    UIEvent altE{}; altE.event_type=GROOVEPUTER_KEY_DOWN; altE.alt=true; altE.key='e';
    editor.handle(altE);
  }
  nav(GROOVEPUTER_DOWN); nav(GROOVEPUTER_DOWN); nav(GROOVEPUTER_DOWN); // TIME
  nav(GROOVEPUTER_RIGHT);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("TIME 1 +0>1 +10")!=std::string::npos);  // plain Right = 10 ticks
  // Step labels are 1-based; the longest line must fit 240 px at 6 px per character.
  {
    char buf[32];
    seqtrak::Editor::formatTimeTicks(-10, buf, sizeof buf);
    assert(std::strcmp(buf, "1 -10") == 0);
    seqtrak::Editor::formatTimeTicks(0, buf, sizeof buf);
    assert(std::strcmp(buf, "1 +0") == 0);
    seqtrak::Editor::formatTimeTicks(-70, buf, sizeof buf);
    assert(std::strcmp(buf, "1 -70") == 0);
    seqtrak::Editor::formatTimeTicks(128 * 120 - 61, buf, sizeof buf);
    assert(std::strcmp(buf, "128 +59") == 0);
    char longest[64];
    std::snprintf(longest, sizeof longest, "%s TIME %s>%s", "B-1", "128 +59", "128 -60");
    assert(std::strlen(longest) * 6 <= 240);
  }
  // Ctrl+Right adds one tick, Alt+Right one cell (120), inside the same draft.
  {
    UIEvent ctrlRight{}; ctrlRight.event_type=GROOVEPUTER_KEY_DOWN; ctrlRight.ctrl=true;
    ctrlRight.scancode=GROOVEPUTER_RIGHT;
    editor.handle(ctrlRight);
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find("TIME 1 +0>1 +11")!=std::string::npos);
    UIEvent altRight{}; altRight.event_type=GROOVEPUTER_KEY_DOWN; altRight.alt=true;
    altRight.scancode=GROOVEPUTER_RIGHT;
    editor.handle(altRight);
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find("TIME 1 +0>2 +11")!=std::string::npos);
  }
  press(27);
  {
    UIEvent altE{}; altE.event_type=GROOVEPUTER_KEY_DOWN; altE.alt=true; altE.key='e';
    editor.handle(altE);
  }
  nav(GROOVEPUTER_RIGHT); nav(GROOVEPUTER_RIGHT); // PITCH 126>127
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("126>127") != std::string::npos);
  event={}; event.event_type=GROOVEPUTER_KEY_DOWN; event.key='\n'; editor.handle(event);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("VERIFY") != std::string::npos);
  for (int i=0;device.packets<1 && i<500;++i) step();
  assert(device.packets==1);
  reader.receive(Packet{{4,1,2,3}},now++,1);
  step();
  assert(reader.editUnknown() && reader.partial());
  seqtrak::drumPatterns().enter(false);
  assert(!seqtrak::drumPatterns().open() && reader.editUnknown());
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("CHECK DEVICE") != std::string::npos);
  assert(gfx.text.find("RESULT UNKNOWN") != std::string::npos);
  assert(gfx.text.find("STALE") == std::string::npos);
  editor.close();
  reader.service(now++,1,false,false,true,[&](Packet p){return device.send(p);});
  editor.enter(engine,guard,0);
  assert(reader.editUnknown());
  assert(reader.status()!=SessionState::Reading);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("CHECK DEVICE") != std::string::npos);
  assert(gfx.text.find("SEQTRAK  DX") != std::string::npos);
  std::puts("device UI unknown outcome PASS");

  // Stage 2 UI tests: N pre-insert draft, M scale lock, Alt+E Note Settings, Q audition, enterPart.
  struct MutableDevice {
    Assembler assembler{0};
    seqtrak::Frame response{};
    std::vector<std::array<uint8_t, 8>> notesByPart[3];
    uint8_t project{1}, slot{};
    unsigned addWrites{};
    unsigned editWrites{};
    unsigned deleteWrites{};
    // When set, Move/Gate writes are counted but not stored: the read-back shows
    // the old event, so the verify step fails.
    bool dropEditWrites{};
    bool dropAddWrites{};
    unsigned noteReads{};
    // The device keeps its list sorted by time after an edit (the read-back index moves).
    bool sortOnEdit{};
    // Pattern length the device reports (steps); a paste into a shorter span needs more.
    uint16_t steps{16};
    // Largest row index a delete was sent for (0 when every delete was at index 0).
    unsigned maxDeleteIndex{};
    // Index of the last Move/Gate/... edit sent (0x73).
    unsigned lastEditIndex{~0u};
    bool send(Packet packet) {
      if (assembler.consume(packet) != AssembleResult::Complete) return true;
      auto f = assembler.frame();
      if (f.bytes[2] == 0x10) {
        const uint8_t p = static_cast<uint8_t>(f.bytes[7] >> 4);
        assert(p < 3);
        if (f.bytes[6] == 0x72) {
          std::array<uint8_t, 8> note{};
          for (unsigned i = 0; i < 8; ++i) note[i] = f.bytes[9 + i];
          if (!dropAddWrites) notesByPart[p].push_back(note);
          ++addWrites;
        } else if (f.bytes[6] == 0x73) {
          const uint8_t idx = f.bytes[8];
          assert(idx < notesByPart[p].size());
          ++editWrites;
          lastEditIndex = idx;
          if (!dropEditWrites) {
            for (unsigned i = 0; i < 8; ++i) notesByPart[p][idx][i] = f.bytes[9 + i];
            if (sortOnEdit) {
              std::stable_sort(notesByPart[p].begin(), notesByPart[p].end(),
                               [](const std::array<uint8_t, 8>& a, const std::array<uint8_t, 8>& b) {
                                 return a[0] * 128 + a[1] < b[0] * 128 + b[1];
                               });
            }
          }
        } else if (f.bytes[6] == 0x74) {
          const uint8_t idx = f.bytes[8];
          assert(idx < notesByPart[p].size());
          ++deleteWrites;
          if (idx > maxDeleteIndex) maxDeleteIndex = idx;
          notesByPart[p].erase(notesByPart[p].begin() + idx);
        }
        return true;
      }
      response = f;
      response.bytes[2] = 0x10;
      response.size = 9;
      if (f.bytes[6] == 0x75) {
        ++noteReads;
        const uint8_t p = static_cast<uint8_t>(f.bytes[7] >> 4);
        const uint8_t idx = f.bytes[8];
        if (p < 3 && idx < notesByPart[p].size()) {
          for (auto b : notesByPart[p][idx]) response.bytes[response.size++] = b;
        }
      } else if (f.bytes[6] == 1 && f.bytes[8] == 0x15) {
        response.bytes[response.size++] = project;
      } else if (f.bytes[6] == 0x30 && f.bytes[8] == 0x0f) {
        response.bytes[response.size++] = slot;
      } else if (f.bytes[8] == 0x16 || f.bytes[8] == 0x18) {
        response.bytes[response.size++] = static_cast<uint8_t>(steps / 128);
        response.bytes[response.size++] = static_cast<uint8_t>(steps % 128);
      } else {
        response.bytes[response.size++] = 0;
      }
      response.bytes[response.size++] = 0xf7;
      return true;
    }
    void deliver(Reader& r, unsigned t, unsigned gen) {
      if (!response.size) return;
      for (unsigned i = 0; i < response.size; i += 3) {
        unsigned n = response.size - i;
        Packet p{};
        p.bytes[0] = n > 3 ? 4 : 4 + n;
        for (unsigned j = 0; j < 3 && j < n; ++j) p.bytes[j + 1] = response.bytes[i + j];
        if (r.engaged()) r.receive(p, t, gen);  // dispatcher gate
      }
      response = {};
    }
  } s2dev;
  // Seed part 0 (S1) with C4 (60) at step 0 (tick 60, gate 120, vel 100) and part 1 (S2) with E4 (64).
  s2dev.notesByPart[0].push_back({0, 60, 0, 60, 100, 64, 0, 120});
  s2dev.notesByPart[1].push_back({0, 60, 0, 64, 90, 64, 0, 120});
  s2dev.notesByPart[2].push_back({0, 60, 0, 60, 100, 64, 0, 120});

  unsigned generation = 2;
  auto step2 = [&]() {
    reader.service(now++, generation, true, true, true, [&](Packet p) { return s2dev.send(p); });
    s2dev.deliver(reader, now++, generation);
    editor.tick(false);
  };
  // Reset connection to generation 2, recover from editUnknown on DX, then switch to S1.
  reader.service(now++, 2, false, false, true, [&](Packet p) { return s2dev.send(p); });
  press('r');
  for (unsigned i = 0; i < 500 && (!reader.view() || reader.editUnknown()); ++i) step2();
  assert(reader.view() && !reader.editUnknown());
  press('1');
  for (unsigned i = 0; i < 500 && (!reader.view() || reader.view()->localPart != 0); ++i) step2();
  assert(reader.view() && reader.view()->localPart == 0);
  editor.tick(false);

  // Calibrate grid origin to 60 on note 0 so step arithmetic aligns cleanly.
  press('k');
  press('\n');
  assert(editor.rollVisible());

  // 1) Q audition on focused note (C4=60, vel=100, channel 7).
  std::vector<std::array<uint8_t, 4>> quickLog;
  auto drainQuick = [&](uint32_t tMs) {
    seqtrak::quickMidi().service(
        tMs, true, false,
        [&](uint8_t ch, uint8_t n, uint8_t v) {
          quickLog.push_back({0, ch, n, v});
          return true;
        },
        [&](uint8_t ch, uint8_t n, uint8_t v) {
          quickLog.push_back({1, ch, n, v});
          return true;
        },
        [&](uint8_t ch, uint8_t c, uint8_t v) {
          quickLog.push_back({2, ch, c, v});
          return true;
        });
  };
  drainQuick(9000);
  drainQuick(9500);
  quickLog.clear();
  press('q');
  drainQuick(10010);
  assert(quickLog.size() == 1 && quickLog[0][0] == 0 && quickLog[0][1] == 7 &&
         quickLog[0][2] == 60 && quickLog[0][3] == 100);
  drainQuick(10130);
  assert(quickLog.size() == 2 && quickLog[1][0] == 1 && quickLog[1][1] == 7 &&
         quickLog[1][2] == 60);

  // 2) M scale-lock pitch stepping vs default chromatic (C Major: 60 -> 62 -> 64 -> 65).
  {
    auto& gen = engine.sceneManager().currentScene().generatorParams;
    gen.scaleRoot = 0;
    gen.scale = static_cast<ScaleType>(GroovePuterRhythm::kScaleMajor);
  }
  nav(GROOVEPUTER_UP);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("PITCH 60>61") != std::string::npos);
  press(27);
  press('m');
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("KEY") != std::string::npos);
  nav(GROOVEPUTER_UP);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("PITCH 60>62") != std::string::npos);
  nav(GROOVEPUTER_UP);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("PITCH 60>64") != std::string::npos);
  press('s');
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("PITCH 60>76") != std::string::npos);
  press(27);
  press('m');
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("CHROMATIC") != std::string::npos);

  // 3) N pre-insert draft: Esc cancel, pitch/gate adjust, audition, single 0x72 send.
  nav(GROOVEPUTER_RIGHT); // empty step 1
  press('n');
  assert(!editor.canSwitchToDrums());
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("NEW") != std::string::npos);
  assert(gfx.text.find("NEW C4 G120 V100 ENT") != std::string::npos);
  press(27);
  assert(editor.canSwitchToDrums());
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("DRAFT CANCELLED") != std::string::npos);
  assert(s2dev.addWrites == 0);

  press('n');
  quickLog.clear();
  press('s'); // +12 -> C5 (72) + audition
  drainQuick(10500);
  assert(!quickLog.empty() && quickLog.back()[0] == 0 && quickLog.back()[2] == 72);
  {
    UIEvent altRight{};
    altRight.event_type = GROOVEPUTER_KEY_DOWN;
    altRight.alt = true;
    altRight.scancode = GROOVEPUTER_RIGHT;
    editor.handle(altRight);
  }
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("NEW C5 G240 V100 ENT") != std::string::npos);
  press('\n');
  for (unsigned i = 0; i < 500 && !reader.editFinished(); ++i) step2();
  assert(reader.editSucceeded() && s2dev.addWrites == 1);
  assert(s2dev.notesByPart[0].size() == 2);
  assert(s2dev.notesByPart[0][1][3] == 72 &&
         (s2dev.notesByPart[0][1][6] * 128 + s2dev.notesByPart[0][1][7]) == 240);

  // 4) Alt+E Note Settings modal: open, block field switch on dirty draft, Esc cancel, Vel edit + Enter apply.
  nav(GROOVEPUTER_LEFT); // back to note 0 (C4, vel 100)
  {
    UIEvent altE{};
    altE.event_type = GROOVEPUTER_KEY_DOWN;
    altE.alt = true;
    altE.key = 'e';
    editor.handle(altE);
  }
  assert(!editor.canSwitchToDrums());
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("NOTE SETTINGS  C4") != std::string::npos);
  assert(gfx.text.find("PITCH") != std::string::npos);
  assert(gfx.text.find("GATE") != std::string::npos);
  assert(gfx.text.find("VEL") != std::string::npos);
  assert(gfx.text.find("TIME") != std::string::npos);
  assert(std::string(UI::publishedShellInfoLeft()).find("ENT WRITE  ESC CANCEL") != std::string::npos);

  nav(GROOVEPUTER_DOWN); // GATE
  nav(GROOVEPUTER_RIGHT); // GATE +120
  nav(GROOVEPUTER_UP); // blocked while dirty
  gfx.text.clear(); gfx.outlines.clear(); page.draw(gfx);
  assert(std::string(UI::publishedShellInfoLeft()).find("ENT WRITE / ESC CANCEL") != std::string::npos);
  {
    // Compact settings sit under the grid. The unedited gate remains outlined.
    bool original = false;
    for (const auto& o : gfx.outlines) {
      if (o.rgb == UI::arrangementStyle().secondary.color24()) original = true;
      assert(o.y + o.h <= 90);
    }
    assert(original);
  }
  press(27);
  assert(editor.canSwitchToDrums() && s2dev.editWrites == 0);
  gfx.outlines.clear(); page.draw(gfx);
  for (const auto& o : gfx.outlines) assert(o.rgb != UI::arrangementStyle().secondary.color24());

  {
    UIEvent altE{};
    altE.event_type = GROOVEPUTER_KEY_DOWN; altE.alt = true; altE.key = 'e';
    editor.handle(altE);
    for (int k = 0; k < 12; ++k) {
      nav(GROOVEPUTER_RIGHT);
      gfx.text.clear(); gfx.outlines.clear(); gfx.fills.clear(); page.draw(gfx);
      bool strip = false, live = false;
      for (const auto& f : gfx.fills) {
        if (f.x == 2 && f.y == 90 && f.w == 49 && f.h == 10) strip = true;
        if (f.y >= 35 && f.y < 90 && f.h == 4 && f.rgb == UI::arrangementStyle().cursor.color24()) live = true;
      }
      assert(strip && live);
      for (const auto& o : gfx.outlines) assert(o.y + o.h <= 90);
    }
    // The same window in the List view is opaque on the panel colour.
    press(27);
    key('v');
    editor.handle(altE);
    gfx.outlines.clear(); gfx.fills.clear(); page.draw(gfx);
    bool panel = false;
    for (const auto& f : gfx.fills) {
      if (f.rgb == UI::arrangementStyle().cellOff.color24() && f.w == 144 && f.h == 51) panel = true;
    }
    assert(panel);
    press(27);
    key('v');
  }

  {
    UIEvent altE{};
    altE.event_type = GROOVEPUTER_KEY_DOWN;
    altE.alt = true;
    altE.key = 'e';
    editor.handle(altE);
  }
  nav(GROOVEPUTER_DOWN); // GATE
  nav(GROOVEPUTER_DOWN); // VEL (100)
  nav(GROOVEPUTER_RIGHT); // +5 -> 105
  {
    UIEvent ctrlLeft{};
    ctrlLeft.event_type = GROOVEPUTER_KEY_DOWN;
    ctrlLeft.ctrl = true;
    ctrlLeft.scancode = GROOVEPUTER_LEFT;
    editor.handle(ctrlLeft); // -1 -> 104
  }
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("104") != std::string::npos);
  press('\n');
  for (unsigned i = 0; i < 500 && !reader.editFinished(); ++i) step2();
  assert(reader.editSucceeded() && s2dev.editWrites == 1);
  assert(s2dev.notesByPart[0][0][4] == 104);

  // 5) enterPart direct entry into S2 (part 1).
  editor.close();
  editor.enterPart(engine, guard, 0, 1);
  for (unsigned i = 0; i < 500 && (!reader.view() || reader.view()->localPart != 1); ++i) step2();
  assert(reader.view() && reader.view()->localPart == 1);
  assert(reader.view()->raw[0][3] == 64);

  // 6) Requirement #4: Alt+Left/Right is strictly pinned to Gate in Roll & List:
  //    - Active Pitch draft rejects Alt+Right ("ENT WRITE / ESC CANCEL").
  //    - After Pitch edit + Enter OR Esc, Alt+Right changes Gate while Pitch & other bytes stay unchanged.
  //    - Same after Alt+E Note Settings (Vel) edit + Enter/Esc in BOTH Roll and List views.
  {
    auto altNav = [&](KeyScanCode sc) {
      UIEvent ev{};
      ev.event_type = GROOVEPUTER_KEY_DOWN;
      ev.alt = true;
      ev.scancode = sc;
      editor.handle(ev);
    };
    const auto initialRaw = s2dev.notesByPart[1][0];
    nav(GROOVEPUTER_UP);  // Stage Pitch draft (64 -> 65) in Roll
    altNav(GROOVEPUTER_RIGHT);  // Must NOT edit Gate or change field while Pitch draft is active
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find("ENT WRITE / ESC CANCEL") != std::string::npos);

    press('\n');  // Commit Pitch (64 -> 65)
    for (unsigned i = 0; i < 500 && !reader.editFinished(); ++i) step2();
    assert(reader.editSucceeded() && s2dev.notesByPart[1][0][3] == 65);

    const auto afterPitch = s2dev.notesByPart[1][0];
    altNav(GROOVEPUTER_RIGHT);  // Now Alt+Right MUST edit Gate (+120), NOT Pitch!
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find("GATE 120>240") != std::string::npos);
    press('\n');
    for (unsigned i = 0; i < 500 && !reader.editFinished(); ++i) step2();
    assert(reader.editSucceeded());
    const auto afterGate1 = s2dev.notesByPart[1][0];
    assert(afterGate1[3] == 65);
    assert((afterGate1[6] * 128 + afterGate1[7]) == 240);
    for (int bi : {0, 1, 2, 3, 4, 5}) assert(afterGate1[bi] == afterPitch[bi]);

    // Edit Pitch + Esc cancel -> Alt+Right changes Gate only.
    nav(GROOVEPUTER_UP);
    press(27);
    altNav(GROOVEPUTER_RIGHT);
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find("GATE 240>360") != std::string::npos);
    press('\n');
    for (unsigned i = 0; i < 500 && !reader.editFinished(); ++i) step2();
    assert(reader.editSucceeded());
    const auto afterGate2 = s2dev.notesByPart[1][0];
    assert(afterGate2[3] == 65);
    assert((afterGate2[6] * 128 + afterGate2[7]) == 360);
    for (int bi : {0, 1, 2, 3, 4, 5}) assert(afterGate2[bi] == afterGate1[bi]);

    // Alt+E Note Settings (VEL) -> Enter, then switch to List ('v'), Alt+Left changes Gate only!
    {
      UIEvent altE{}; altE.event_type = GROOVEPUTER_KEY_DOWN; altE.alt = true; altE.key = 'e';
      editor.handle(altE);
    }
    nav(GROOVEPUTER_DOWN); nav(GROOVEPUTER_DOWN);  // VEL
    nav(GROOVEPUTER_RIGHT);  // +5
    press('\n');
    for (unsigned i = 0; i < 500 && !reader.editFinished(); ++i) step2();
    assert(reader.editSucceeded());
    const auto afterVel = s2dev.notesByPart[1][0];
    assert(afterVel[4] == initialRaw[4] + 5);

    // Real path for TIME and GATE drafts: key presses -> Enter -> reader -> device
    // edit -> 0x73 frame on the wire -> read-back. Each draft is one write. Exact
    // bytes: only the time (or gate) changes; pitch, velocity and the other gate
    // byte stay as they were.
    {
      auto arrow = [&](KeyScanCode sc, bool alt, bool ctrl) {
        UIEvent e{}; e.event_type = GROOVEPUTER_KEY_DOWN; e.scancode = sc; e.alt = alt; e.ctrl = ctrl;
        editor.handle(e);
      };
      auto openField = [&](unsigned field) {
        UIEvent altE{}; altE.event_type = GROOVEPUTER_KEY_DOWN; altE.alt = true; altE.key = 'e';
        editor.handle(altE);
        for (int i = 0; i < 4; ++i) nav(GROOVEPUTER_UP);
        for (unsigned i = 0; i < field; ++i) nav(GROOVEPUTER_DOWN);
      };
      auto commit = [&]() {
        const unsigned writesBefore = s2dev.editWrites;
        press('\n');
        for (unsigned i = 0; i < 500 && !reader.editFinished(); ++i) step2();
        assert(reader.editSucceeded());
        assert(s2dev.editWrites == writesBefore + 1);
        return s2dev.notesByPart[1][0];
      };
      auto timeOf = [](const std::array<uint8_t, 8>& n) { return n[0] * 128 + n[1]; };
      auto gateOf = [](const std::array<uint8_t, 8>& n) { return n[6] * 128 + n[7]; };
      const auto start = s2dev.notesByPart[1][0];
      const int t0 = timeOf(start), g0 = gateOf(start);

      // TIME +130: Alt+Right (120) then Right (10).
      openField(3);
      arrow(GROOVEPUTER_RIGHT, true, false);
      arrow(GROOVEPUTER_RIGHT, false, false);
      // The modal row shows TIME as cell and offset (1-based), not raw ticks.
      {
        char want[32];
        seqtrak::Editor::formatTimeTicks(t0 + 130 - editor.noteOrigin(), want, sizeof want);
        gfx.text.clear(); page.draw(gfx);
        assert(gfx.text.find(std::string("TIME\n") + want + "\n") != std::string::npos ||
               gfx.text.find(std::string(want) + "\n") != std::string::npos);
      }
      auto n1 = commit();
      assert(timeOf(n1) == t0 + 130);
      assert(n1[3] == start[3] && n1[4] == start[4] && gateOf(n1) == g0);
      // Moving into the next cell: the cursor follows the note to step 2 (index 1).
      assert(editor.focusIndex() == 0 && editor.focusStep() == 1);

      // A write the device does not keep: the verify fails, the stored note and the
      // cursor stay as they were, and the next draft starts from the same note.
      {
        const auto before = s2dev.notesByPart[1][0];
        const int focusBefore = editor.focusStep();
        s2dev.dropEditWrites = true;
        openField(3);
        arrow(GROOVEPUTER_RIGHT, true, false);
        press('\n');
        for (unsigned i = 0; i < 800 && !reader.editFinished(); ++i) step2();
        assert(!reader.editSucceeded());
        s2dev.dropEditWrites = false;
        assert(s2dev.notesByPart[1][0] == before);
        assert(editor.focusStep() == focusBefore && editor.focusIndex() == 0);
        // Re-read so the displayed snapshot matches the device again.
        press('r');
        for (unsigned i = 0; i < 500 && (!reader.view() || reader.editUnknown()); ++i) step2();
      }

      // TIME +240: Alt+Right twice.
      openField(3);
      arrow(GROOVEPUTER_RIGHT, true, false);
      arrow(GROOVEPUTER_RIGHT, true, false);
      auto n2 = commit();
      assert(timeOf(n2) == t0 + 130 + 240);

      // TIME -130: Alt+Left (120) then Left (10).
      openField(3);
      arrow(GROOVEPUTER_LEFT, true, false);
      arrow(GROOVEPUTER_LEFT, false, false);
      auto n3 = commit();
      assert(timeOf(n3) == t0 + 130 + 240 - 130);

      // TIME +1: Ctrl+Right.
      openField(3);
      arrow(GROOVEPUTER_RIGHT, false, true);
      auto n4 = commit();
      assert(timeOf(n4) == t0 + 130 + 240 - 130 + 1);

      // Mixed draft in one write: Alt+Right (120), Right (10), Ctrl+Right (1) = +131.
      openField(3);
      arrow(GROOVEPUTER_RIGHT, true, false);
      arrow(GROOVEPUTER_RIGHT, false, false);
      arrow(GROOVEPUTER_RIGHT, false, true);
      auto n5 = commit();
      assert(timeOf(n5) == t0 + 130 + 240 - 130 + 1 + 131);

      // GATE +130 and +250 (field 1). The time stays where it was.
      const int tNow = timeOf(n5);
      openField(1);
      arrow(GROOVEPUTER_RIGHT, true, false);
      arrow(GROOVEPUTER_RIGHT, false, false);
      auto g1 = commit();
      assert(gateOf(g1) == g0 + 130 && timeOf(g1) == tNow);
      openField(1);
      arrow(GROOVEPUTER_RIGHT, true, false);
      arrow(GROOVEPUTER_RIGHT, true, false);
      arrow(GROOVEPUTER_RIGHT, false, false);
      auto g2 = commit();
      assert(gateOf(g2) == g0 + 130 + 250 && timeOf(g2) == tNow);
      // Restore the note to where it started (one write each), so the later
      // List-view checks see the original values: TIME -372, GATE -380.
      openField(1);
      arrow(GROOVEPUTER_LEFT, true, false);
      arrow(GROOVEPUTER_LEFT, true, false);
      arrow(GROOVEPUTER_LEFT, true, false);
      arrow(GROOVEPUTER_LEFT, false, false);
      arrow(GROOVEPUTER_LEFT, false, false);
      auto r1 = commit();
      assert(gateOf(r1) == g0);
      openField(3);
      arrow(GROOVEPUTER_LEFT, true, false);
      arrow(GROOVEPUTER_LEFT, true, false);
      arrow(GROOVEPUTER_LEFT, true, false);
      arrow(GROOVEPUTER_LEFT, false, false);
      arrow(GROOVEPUTER_LEFT, false, true);
      arrow(GROOVEPUTER_LEFT, false, true);
      auto r2 = commit();
      assert(timeOf(r2) == t0 && gateOf(r2) == g0);
      std::puts("TIME and GATE drafts through Enter, reader and device edit PASS");
    }
    key('v');  // List view
    altNav(GROOVEPUTER_LEFT);  // Must adjust Gate 360->240 in List view too!
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find("GATE 360>240") != std::string::npos);
    press('\n');
    for (unsigned i = 0; i < 500 && !reader.editFinished(); ++i) step2();
    assert(reader.editSucceeded());
    const auto afterListGate = s2dev.notesByPart[1][0];
    assert((afterListGate[6] * 128 + afterListGate[7]) == 240);
    for (int bi : {0, 1, 2, 3, 4, 5}) assert(afterListGate[bi] == afterVel[bi]);
  }
  // Reorder keeps focus (item 3 step 7). A TIME edit that moves a note past a later one
  // makes the device re-sort its list: the read-back index of the moved note changes, and
  // the focus must stay on the moved note, so the next edit lands on it.
  {
    auto timeOf2 = [](const std::array<uint8_t, 8>& n) { return n[0] * 128 + n[1]; };
    auto openTime = [&]() {
      UIEvent altE{}; altE.event_type = GROOVEPUTER_KEY_DOWN; altE.alt = true; altE.key = 'e';
      editor.handle(altE);
      for (int i = 0; i < 4; ++i) nav(GROOVEPUTER_UP);
      for (int i = 0; i < 3; ++i) nav(GROOVEPUTER_DOWN);  // TIME is field 3
    };
    auto plusTicks = [&](bool alt) {
      UIEvent e{}; e.event_type = GROOVEPUTER_KEY_DOWN; e.scancode = GROOVEPUTER_RIGHT; e.alt = alt;
      editor.handle(e);
    };
    auto commitEdit = [&]() {
      const unsigned before = s2dev.editWrites;
      press('\n');
      for (unsigned i = 0; i < 500 && !reader.editFinished(); ++i) step2();
      assert(reader.editSucceeded() && s2dev.editWrites == before + 1);
    };
    s2dev.sortOnEdit = true;
    s2dev.notesByPart[1].push_back({0, 120, 0, 62, 90, 64, 0, 120});  // D4 one bar later
    press('r');
    for (unsigned i = 0; i < 500 && (!reader.view() || reader.editUnknown() ||
                                    reader.view()->count != 2); ++i) step2();
    assert(reader.view() && reader.view()->count == 2);
    const int t0 = timeOf2(s2dev.notesByPart[1][0]);  // the focused E4
    const uint8_t pitch0 = s2dev.notesByPart[1][0][3];  // earlier cases moved it: not always E4
    assert(t0 < 120 && t0 + 130 > 120);             // the move passes the D4
    openTime();
    plusTicks(true);   // +120
    plusTicks(false);  // +10
    commitEdit();
    // read-back: the moved E4 is second now
    assert(timeOf2(s2dev.notesByPart[1][0]) == 120 && s2dev.notesByPart[1][0][3] == 62);
    assert(timeOf2(s2dev.notesByPart[1][1]) == t0 + 130 && s2dev.notesByPart[1][1][3] == pitch0);
    // focus stayed on the moved note: its TIME row shows it, and the next edit lands on it
    openTime();
    char want[32];
    seqtrak::Editor::formatTimeTicks(t0 + 130 - editor.noteOrigin(), want, sizeof want);
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find(std::string(want) + "\n") != std::string::npos);
    plusTicks(false);  // +10 more
    commitEdit();
    assert(timeOf2(s2dev.notesByPart[1][1]) == t0 + 140 && s2dev.notesByPart[1][1][3] == pitch0);
    assert(timeOf2(s2dev.notesByPart[1][0]) == 120 && s2dev.notesByPart[1][0][3] == 62);
    s2dev.sortOnEdit = false;
    std::puts("reordered read-back keeps focus on the moved note PASS");
  }

  // Alt+T with the local Alt+E window open: refused (FINISH MELODY EDIT) and the window
  // stays. After Esc, 4 visits DRUMS and [ and ] switch Studio views.
  {
    namespace ExS = GroovePuterUi::ExternalDeviceStudio;
    UIEvent altE{}; altE.event_type = GROOVEPUTER_KEY_DOWN; altE.alt = true; altE.key = 'e';
    editor.handle(altE);
    assert(!editor.canSwitchToDrums());
    UIEvent altT{}; altT.event_type = GROOVEPUTER_KEY_DOWN; altT.alt = true; altT.key = 't';
    assert(ExS::handleTransition(altT, engine, guard, 0));  // handled, but refused
    assert(!ExS::drumsOpen() && ExS::melodyOpen());
    assert(!editor.canSwitchToDrums());  // the window is still open
    UIEvent esc{}; esc.event_type = GROOVEPUTER_KEY_DOWN; esc.key = 27;
    editor.handle(esc);
    assert(editor.canSwitchToDrums());
    UIEvent four{}; four.event_type = GROOVEPUTER_KEY_DOWN; four.key = '4';
    assert(ExS::handleTransition(four, engine, guard, 0));
    assert(ExS::drumsOpen());
    // [ and ] move between the SEQTRAK views
    assert(ExS::cycleView(-1, engine, guard, 0));
    assert(ExS::melodyOpen() && !ExS::drumsOpen());
    assert(ExS::cycleView(1, engine, guard, 0));
    assert(ExS::drumsOpen());
    std::puts("Alt+T with Alt+E window open, [ and ] switch views PASS");
  }
  {
    // The studio ends on DRUMS; return to the melody view for the whole-melody checks.
    namespace ExS = GroovePuterUi::ExternalDeviceStudio;
    for (int i = 0; i < 4 && !ExS::melodyOpen(); ++i) (void)ExS::cycleView(-1, engine, guard, 0);
    assert(ExS::melodyOpen());
  }
  // Whole melody on SEQTRAK: Ctrl+Fn+C copies S2, Ctrl+V on S1 previews a replace of the covered bars (here the whole 1-bar melody),
  // Enter deletes the old notes one at a time and writes the new ones verified.
  // The footer names the melody replace and the counts; summaries carry S and D.
  {
    auto ctrlKey = [&](char k) {
      UIEvent e{}; e.event_type = GROOVEPUTER_KEY_DOWN; e.key = k; e.ctrl = true;
      editor.handle(e);
    };
    auto ctrlFnKey = [&](char k) {
      UIEvent e{}; e.event_type = GROOVEPUTER_KEY_DOWN; e.key = k; e.ctrl = true; e.meta = true;
      editor.handle(e);
    };
    auto drawText = [&]() { gfx.text.clear(); page.draw(gfx); };
    auto hasText = [&](const std::string& t) { return gfx.text.find(t) != std::string::npos; };
    auto reread = [&]() {
      press('r');
      for (unsigned i = 0; i < 500 && (!reader.view() || reader.editUnknown()); ++i) step2();
      for (unsigned i = 0; i < 100; ++i) step2();
      editor.tick(false);
    };
    auto toPart = [&](char key, unsigned part) {
      press(key);
      for (unsigned i = 0; i < 500 && (!reader.view() || reader.view()->localPart != part); ++i) step2();
      assert(reader.view() && reader.view()->localPart == part);
      editor.tick(false);
    };
    // Every text the footer can show must fit the 240 px line, longest case included.
    // Footer = left (progress + S/D) and right (key hint, always). Both fit with a gap.
    // The footer text is produced by the same formatter the page draws with; the max case
    // here (100 cut, 10 dropped, 127 old, 117 new) must fit its buffer and the 236 px line.
    {
      const struct { bool writing; unsigned base, news, done, s, d; const char* want; } cases[] = {
          {false, 127, 117, 0, 100, 10, "OLD 127 NEW 117 S100 D10"},
          {true, 127, 117, 0, 100, 10, "DEL 1/127 S100 D10"},
          {true, 127, 117, 127, 100, 10, "ADD 1/117 S100 D10"}};
      for (const auto& c : cases) {
        char left[32]{};
        seqtrak::formatMelodyPasteFooter(left, sizeof left, c.writing, c.base, c.news, c.done,
                                         c.s, c.d);
        assert(std::strcmp(left, c.want) == 0);
        for (const char* r : {"ENTER WRITE", "ESC STOP"}) {
          assert(4 + gfx.textWidth(left) + 4 <= 236 - gfx.textWidth(r));
        }
      }
    }
    // CUT stage: the writes run DEL, then CUT (one Gate edit per cut), then ADD.
    {
      struct { unsigned base, news, done, cuts; const char* want; } cutCases[] = {
          {10, 5, 12, 4, "CUT 3/4 S100 D10"},     // third of four cut edits, after 10 deletes
          {0, 0, 126, 127, "CUT 127/127 S100 D10"},  // longest CUT text: 127 cuts
          {50, 27, 99, 27, "ADD 23/27 S100 D10"},  // into the adds after 50 deletes, 27 cuts
      };
      for (const auto& c : cutCases) {
        char left[32]{};
        seqtrak::formatMelodyPasteFooter(left, sizeof left, true, c.base, c.news, c.done, 100, 10,
                                         c.cuts);
        assert(std::strcmp(left, c.want) == 0);
        for (const char* r : {"ENTER WRITE", "ESC STOP"}) {
          assert(4 + gfx.textWidth(left) + 4 <= 236 - gfx.textWidth(r));
        }
      }
    }
    const char* longestSummary[] = {"CHECK DEVICE 127/127 S127 D127 PARTIAL",
                                    "MELODY PARTIAL 127/127 S127 D127",
                                    "PASTE OK 127/127 S127 D127", "PASTE STALE 127/127 S127 D127"};
    for (const char* t : longestSummary) assert(gfx.textWidth(t) + 4 <= 236);

    toPart('2', 1);
    // S2 has its own grid origin: calibrate it on its note first (K ALIGN GRID FIRST otherwise).
    press('k');
    press('\n');
    editor.tick(false);
    const unsigned clipCount = reader.view()->count;
    // Ctrl+E is not a copy key any more; plain Ctrl+C copies one bar, not the melody.
    ctrlKey('e');
    drawText();
    assert(!hasText("COPIED MELODY"));
    ctrlKey('c');
    drawText();
    assert(hasText("BAR COPIED") && !SharedMelodyBarClipboard::holdsMelody());
    ctrlFnKey('c');
    drawText();
    assert(hasText("COPIED MELODY 1 BARS"));
    toPart('1', 0);
    const unsigned baseCount = reader.view()->count;
    const unsigned adds0 = s2dev.addWrites, edits0 = s2dev.editWrites, dels0 = s2dev.deleteWrites;

    // Preview: nothing written; the footer says OLD/NEW with S/D, the key hint on the right.
    ctrlKey('v');
    drawText();
    assert(editor.barPreview() && editor.barPreview()->count == clipCount);
    char oldNew[48];
    std::snprintf(oldNew, sizeof oldNew, "OLD %u NEW %u S0 D0", baseCount, clipCount);
    if (!kBenchWrites) {
      assert(baseCount > 0 && hasText(oldNew) && hasText("READ ONLY") && !hasText("ENTER WRITE"));
      const auto original = s2dev.notesByPart[0];
      press('\n');
      for (unsigned i = 0; i < 500; ++i) step2();
      assert(editor.barPreview() && s2dev.notesByPart[0] == original);
      assert(s2dev.addWrites == adds0 && s2dev.deleteWrites == dels0 && s2dev.editWrites == edits0);
      press(27);
      assert(!editor.barPreview());
      // A held note from bar one prevents writing into an otherwise empty bar two.
      using Row = std::array<uint8_t, 8>;
      const Row source{0, 60, 0, 44, 90, 64, 0, 120};
      const Row held{14, 68, 0, 47, 99, 64, 1, 112};  // 1800..2040, bar two starts at 1920
      s2dev.steps = 32;
      s2dev.notesByPart[0] = {source, held};
      reread();
      press('k');
      press('\n');
      UIEvent shorter{};
      shorter.event_type = GROOVEPUTER_KEY_DOWN;
      shorter.key = 'l';
      shorter.alt = true;
      editor.handle(shorter);
      drawText();
      assert(hasText("P1  32>16 STEPS") && hasText("REMOVE 0  CUT 1  ADD 0"));
      assert(hasText("NOTE OUTSIDE LENGTH") && !hasText("ENTER WRITE"));
      press('\n');
      for (unsigned i = 0; i < 100; ++i) step2();
      assert(editor.lengthProposalSteps() == 16 && s2dev.notesByPart[0][1] == held);
      press(27);
      auto barTwo = [&] {
        for (int i = 0; i < 32 && editor.focusStep() != 16; ++i) nav(GROOVEPUTER_RIGHT);
        assert(editor.focusStep() == 16);
      };
      barTwo();
      Snapshot clip{};
      clip.globalPart = 7;
      clip.steps = 16;
      clip.count = 3;
      clip.raw[0] = {0, 0, 0, 60, 100, 64, 0, 120};
      clip.raw[1] = {3, 96, 0, 64, 100, 64, 0, 120};
      clip.raw[2] = {7, 64, 0, 67, 100, 64, 0, 120};
      assert(SharedMelodyBarClipboard::storeMelodyFromSeqtrak(clip, 0, true) == BarClipboardError::Ok);
      ctrlKey('v');
      drawText();
      assert(editor.barPreview() && hasText("READ ONLY") && hasText("CUT 1"));
      press('\n');
      for (unsigned i = 0; i < 500; ++i) step2();
      assert(s2dev.notesByPart[0].size() == 2 && s2dev.notesByPart[0][1] == held);
      assert(s2dev.addWrites == adds0 && s2dev.deleteWrites == dels0 && s2dev.editWrites == edits0);
      press(27);

      // Interrupt after the second complete Add but before its first verify read.
      // Only one was verified. The new device read must report the actual two.
      s2dev.notesByPart[0] = {source};
      reread();
      barTwo();
      ctrlKey('v');
      drawText();
      assert(editor.barPreview() && hasText("ENTER WRITE"));
      press('\n');
      for (unsigned i = 0; i < 3000 && s2dev.addWrites < adds0 + 2; ++i) step2();
      assert(s2dev.addWrites == adds0 + 2 && s2dev.notesByPart[0].size() == 3);
      reader.service(now++, generation, false, false, true, [&](Packet) { assert(false); return false; });
      editor.tick(false);
      drawText();
      assert(reader.editUnknown() && !editor.barPreview() && hasText("CHECK DEVICE"));
      ++generation;
      s2dev.slot = 1;
      reread();
      assert(!reader.view() && reader.editUnknown());
      s2dev.slot = 0;
      reread();
      drawText();
      assert(reader.view() && !reader.editUnknown() && !editor.barPreview());
      assert(hasText("READ P1 +2/3") && hasText("1 MISSING") && !hasText("PASTE OK"));
      assert(s2dev.notesByPart[0][0] == source && s2dev.addWrites == adds0 + 2);
      // A user-initiated second preview may offer only the one missing note.
      press('k');
      press('\n');
      barTwo();
      ctrlKey('v');
      drawText();
      assert(editor.barPreview() && hasText("OLD 0 NEW 1") && hasText("ENTER WRITE"));
      press('\n');
      for (unsigned i = 0; i < 3000 && editor.barPreview(); ++i) step2();
      drawText();
      assert(hasText("PASTE OK 1/1") && s2dev.addWrites == adds0 + 3);
      assert(s2dev.notesByPart[0].size() == 4 && s2dev.notesByPart[0][0] == source);
      for (unsigned i = 0; i < clip.count; ++i)
        assert(s2dev.notesByPart[0][1 + i][3] == clip.raw[i][3]);
      assert(s2dev.deleteWrites == dels0 && s2dev.editWrites == edits0);
      std::puts("SEQTRAK production Melody protection and partial readback PASS");
      return 0;
    }
    assert(hasText(oldNew) && hasText("ENTER WRITE"));
    assert(hasText("MELODY PREV") && !hasText("LOCAL PREV"));
    assert(s2dev.addWrites == adds0 && s2dev.notesByPart[0].size() == baseCount);
    press(27);
    assert(editor.barPreview() == nullptr);
    assert(s2dev.addWrites == adds0 && s2dev.deleteWrites == dels0);

    // Enter writes: one delete per old note, then one verified add per new note.
    reread();
    ctrlKey('v');
    assert(editor.barPreview() != nullptr);
    press('\n');
    editor.tick(false);                       // issues the first delete
    drawText();
    assert(hasText("DEL 1/" + std::to_string(baseCount)));
    for (unsigned i = 0; i < 4000; ++i) {
      step2();
      drawText();
      if (hasText("PASTE OK") || hasText("CHECK DEVICE")) break;
    }
    char done[64];
    std::snprintf(done, sizeof done, "PASTE OK %u/%u S0 D0", baseCount + clipCount, baseCount + clipCount);
    assert(hasText(done));
    assert(s2dev.notesByPart[0].size() == clipCount);
    assert(s2dev.addWrites - adds0 == clipCount);
    assert(s2dev.deleteWrites - dels0 == baseCount);
    assert(s2dev.editWrites == edits0);
    for (unsigned i = 0; i < clipCount; ++i) {
      assert(s2dev.notesByPart[0][i][3] == s2dev.notesByPart[1][i][3]);
    }

    // Esc before the first write is issued: nothing sent, the summary says so.
    const unsigned adds1 = s2dev.addWrites, dels1 = s2dev.deleteWrites;
    reread();
    nav(GROOVEPUTER_RIGHT);                   // one step on: the paste is not the melody already there
    ctrlKey('v');
    press('\n');
    press(27);
    for (unsigned i = 0; i < 50; ++i) step2();
    drawText();
    assert(editor.barPreview() == nullptr);
    assert(hasText("PASTE STOPPED 0/") && hasText(" S0 D0"));
    assert(s2dev.addWrites == adds1 && s2dev.deleteWrites == dels1);

    // Esc while the first (delete) write is in flight: that write runs to its verified
    // end, then the paste stops after one operation and the summary says MELODY PARTIAL.
    {
      const unsigned before = s2dev.notesByPart[0].size();
      const unsigned delsBefore = s2dev.deleteWrites;
      reread();
      nav(GROOVEPUTER_RIGHT);
      ctrlKey('v');
      press('\n');
      editor.tick(false);                                   // issues the delete
      reader.service(now++, 2, true, true, true, [&](Packet p) { return s2dev.send(p); });
      press(27);
      for (unsigned i = 0; i < 500 && editor.barPreview() != nullptr; ++i) step2();
      drawText();
      assert(editor.barPreview() == nullptr);
      assert(s2dev.notesByPart[0].size() == before - 1);
      assert(s2dev.deleteWrites - delsBefore == 1);
      char partial[64];
      std::snprintf(partial, sizeof partial, "MELODY PARTIAL 1/%u S0 D0", before + clipCount);
      assert(hasText(partial));
    }

    // Cable cut with the first delete in flight: the summary names the unknown outcome
    // with its counts, and no further write is sent afterwards.
    {
      const unsigned delsBefore = s2dev.deleteWrites, addsBefore = s2dev.addWrites;
      reread();
      ctrlKey('v');
      press('\n');
      editor.tick(false);                                   // delete in flight
      reader.service(now++, 2, true, true, true, [&](Packet p) { return s2dev.send(p); });
      reader.service(now++, 2, false, false, true, [&](Packet p) { return s2dev.send(p); });
      for (unsigned i = 0; i < 50; ++i) editor.tick(false);
      drawText();
      assert(editor.barPreview() == nullptr);
      // The write was cut: the summary is STOPPED or CHECK DEVICE, with counts, never OK.
      assert((hasText("PASTE STOPPED 0/") || hasText("CHECK DEVICE")) && hasText(" S0 D0"));
      assert(!hasText("PASTE OK"));
      assert(s2dev.deleteWrites - delsBefore <= 1);
      assert(s2dev.addWrites == addsBefore);
      const unsigned delsAfter = s2dev.deleteWrites, addsAfter = s2dev.addWrites;
      for (unsigned i = 0; i < 50; ++i) editor.tick(false);
      assert(s2dev.deleteWrites == delsAfter && s2dev.addWrites == addsAfter);
    }

    // Recover the connection and re-read, as the unknown-outcome test does.
    reader.service(now++, 2, false, false, true, [&](Packet p) { return s2dev.send(p); });
    press('r');
    for (unsigned i = 0; i < 500 && (!reader.view() || reader.editUnknown()); ++i) step2();
    assert(reader.view() && !reader.editUnknown());
    editor.tick(false);

    // SHORTENED and DROPPED: a 2-bar local melody (C at 0 and 24, C again at bar 2) pasted
    // into the 1-bar S1 loop. The bar-2 note wraps onto the onset at 0 (DROPPED), and the
    // tail of the note at 0 is trimmed to the re-attack at 24 (SHORTENED).
    {
      PhraseRuntime::RuntimeSynthEventBuffer clip{};
      clip.lengthTicks = 2 * PhraseRuntime::kTicksPerBar;
      const auto add = [&](uint16_t start, uint8_t note) {
        auto& e = clip.events[clip.count++];
        e.startTick = start; e.durationSubticks = 48u * PhraseRuntime::kSubticksPerTick;
        e.note = note; e.velocity = 100; e.probability = 100; e.flags = 0;
      };
      add(0, 60); add(24, 60); add(384, 60);
      assert(SharedMelodyBarClipboard::storeMelodyFromLocal(clip));
      reread();
      ctrlKey('v');
      drawText();
      assert(editor.barPreview() && editor.barPreview()->count == 2);
      assert(hasText("S1 D1") && hasText("OLD") && hasText("ENTER WRITE"));
      const unsigned oldCount = reader.view()->count;
      press('\n');
      for (unsigned i = 0; i < 4000; ++i) {
        step2();
        drawText();
        if (hasText("PASTE OK") || hasText("CHECK DEVICE")) break;
      }
      char summary[64];
      std::snprintf(summary, sizeof summary, "PASTE OK %u/%u S1 D1", oldCount + 2, oldCount + 2);
      assert(hasText(summary));
      assert(s2dev.notesByPart[0].size() == 2);
      // Local 24 ticks apart = 120 Yamaha ticks apart (the absolute start carries the origin).
      const auto startOf = [](const std::array<uint8_t, 8>& n) { return n[0] * 128 + n[1]; };
      assert(startOf(s2dev.notesByPart[0][1]) - startOf(s2dev.notesByPart[0][0]) == 120);
      // The summary is the notice: a later notice replaces it on the footer.
      char summaryText[64];
      std::snprintf(summaryText, sizeof summaryText, "PASTE OK %u/%u S1 D1", oldCount + 2, oldCount + 2);
      // A finished paste clears the clipboard: store the same melody again for a new preview.
      assert(SharedMelodyBarClipboard::storeMelodyFromLocal(clip));
      reread();
      ctrlKey('v');
      drawText();
      assert(editor.barPreview() != nullptr && !hasText(summaryText));
      press(27);
      drawText();
      assert(hasText("PREVIEW CANCELLED") && !hasText(summaryText));
    }

    // Summary is the notice: READ ONLY is hidden while it shows, and comes back once a
    // different notice replaces it on a read-only (retained) view after the cable is cut.
    {
      PhraseRuntime::RuntimeSynthEventBuffer clip{};
      clip.lengthTicks = 2 * PhraseRuntime::kTicksPerBar;
      clip.count = 1;
      auto& e = clip.events[0];
      e.startTick = 0; e.durationSubticks = 48u * PhraseRuntime::kSubticksPerTick;
      e.note = 60; e.velocity = 100; e.probability = 100; e.flags = 0;
      assert(SharedMelodyBarClipboard::storeMelodyFromLocal(clip));
      reread();
      ctrlKey('v');
      press('\n');
      for (unsigned i = 0; i < 4000; ++i) {
        step2();
        drawText();
        if (hasText("PASTE OK") || hasText("CHECK DEVICE")) break;
      }
      assert(hasText("PASTE OK") || hasText("CHECK DEVICE"));
      assert(!hasText("READ ONLY"));
      reader.service(now++, 2, false, false, true, [&](Packet p) { return s2dev.send(p); });
      for (unsigned i = 0; i < 100; ++i) editor.tick(false);
      drawText();
      assert((hasText("PASTE OK") || hasText("CHECK DEVICE")) && !hasText("READ ONLY"));
      ctrlKey('v');                       // a different notice replaces the summary
      drawText();
      assert(!hasText("PASTE OK") && !hasText("CHECK DEVICE"));
      assert(hasText("READ ONLY  R READ"));
    }

    std::puts("whole melody paste (preview, verified writes, Esc, cut, counts) PASS");
  }

  // Partial-span whole-melody paste on SEQTRAK (the mock reports a 64-step pattern here).
  // Cursor at step 32 (bar 3) with a 1-bar clip covers bar 3 only. Rows A and B (bars 1-2)
  // and E (bar 4) stay; C (gate 1900, off the 120 grid) starts in bar 2 and runs into bar 3,
  // so its gate is cut in place to 960 with one 1-tick Gate edit (delta 940); D starts in
  // bar 3 and is deleted at index 3 (a delete above index 0); the pasted note is added at
  // step 33. Order: delete, cut, add.
  auto ctrlVKey = [&]() {
    UIEvent e{}; e.event_type = GROOVEPUTER_KEY_DOWN; e.key = 'v'; e.ctrl = true;
    editor.handle(e);
  };
  auto drawNow = [&]() { gfx.text.clear(); page.draw(gfx); };
  auto reread = [&]() {
    press('r');
    for (unsigned i = 0; i < 500 && (!reader.view() || reader.editUnknown()); ++i) step2();
    for (unsigned i = 0; i < 100; ++i) step2();
    editor.tick(false);
  };
  // Cursor to a step of the pattern. In the List view plain Left/Right are ignored by design
  // (the bounded loops below do nothing there); Ctrl+Left/Right jump by bar.
  auto ctrlNav = [&](KeyScanCode code) {
    UIEvent e{}; e.event_type = GROOVEPUTER_KEY_DOWN; e.scancode = code; e.ctrl = true;
    editor.handle(e);
  };
  auto moveCursorTo = [&](int target) {
    for (int i = 0; i < 4 && editor.focusStep() >= 16; ++i) ctrlNav(GROOVEPUTER_LEFT);
    for (int i = 0; i < target / 16; ++i) ctrlNav(GROOVEPUTER_RIGHT);
    for (int i = 0; i < 64 && editor.focusStep() < target; ++i) nav(GROOVEPUTER_RIGHT);
    for (int i = 0; i < 64 && editor.focusStep() > target; ++i) nav(GROOVEPUTER_LEFT);
    assert(editor.focusStep() == target);
  };
  auto hasNow = [&](const std::string& t) { return gfx.text.find(t) != std::string::npos; };
  auto countRow = [&](const std::array<uint8_t, 8>& want) {
    unsigned n = 0;
    for (const auto& r : s2dev.notesByPart[1]) if (r == want) ++n;
    return n;
  };
  const std::array<uint8_t, 8> rowA{0, 0, 0, 50, 100, 64, 0, 48};
  const std::array<uint8_t, 8> rowB{15, 0, 0, 51, 100, 64, 0, 48};
  const std::array<uint8_t, 8> rowC{22, 64, 0, 52, 100, 64, 14, 108};     // gate 1900 (off the 120 grid)
  const std::array<uint8_t, 8> rowCcut{22, 64, 0, 52, 100, 64, 7, 64};    // gate 960
  const std::array<uint8_t, 8> rowD{30, 0, 0, 53, 100, 64, 0, 48};
  const std::array<uint8_t, 8> rowE{45, 0, 0, 54, 100, 64, 0, 48};   // bar 4: kept
  const std::array<uint8_t, 8> rowP{30, 0, 0, 60, 100, 64, 0, 48};     // pasted at 3840
  const auto savedNotes = s2dev.notesByPart[1];
  {
    s2dev.steps = 64;
    s2dev.notesByPart[1] = {rowA, rowB, rowC, rowD, rowE};
    press('2');
    for (unsigned i = 0; i < 500 && (!reader.view() || reader.view()->localPart != 1 ||
                                     reader.editUnknown()); ++i) step2();
    press('r');
    for (unsigned i = 0; i < 500 && (!reader.view() || reader.editUnknown()); ++i) step2();
    for (unsigned i = 0; i < 100; ++i) step2();
    editor.tick(false);
    assert(reader.view() && reader.view()->localPart == 1 && reader.view()->steps == 64);
    assert(reader.view()->count == 5);
    // Calibrate the grid origin on this part first (K ALIGN GRID FIRST otherwise).
    press('k');
    press('\n');
    editor.tick(false);
    for (unsigned i = 0; i < 200; ++i) step2();
    assert(reader.view()->count == 5);
    assert(s2dev.notesByPart[1].size() == 5 && s2dev.notesByPart[1][0] == rowA &&
           s2dev.notesByPart[1][1] == rowB && s2dev.notesByPart[1][2] == rowC &&
           s2dev.notesByPart[1][3] == rowD && s2dev.notesByPart[1][4] == rowE);
    seqtrak::Snapshot clipSrc{};
    clipSrc.globalPart = 7; clipSrc.localPart = 0; clipSrc.slot = 0; clipSrc.mode = 1;
    clipSrc.steps = 16; clipSrc.count = 1; clipSrc.usbGeneration = 1;
    clipSrc.raw[0] = {0, 0, 0, 60, 100, 64, 0, 48};
    assert(SharedMelodyBarClipboard::storeMelodyFromSeqtrak(clipSrc, 0, true) ==
           seqtrak::BarClipboardError::Ok);
    moveCursorTo(32);

    const unsigned adds0 = s2dev.addWrites, edits0 = s2dev.editWrites, dels0 = s2dev.deleteWrites;
    ctrlVKey();
    drawNow();
    assert(editor.barPreview() && editor.barPreview()->count == 5);
    assert(hasNow("-1 CUT 1 +1 S1 D0") && hasNow("ENTER WRITE"));
    assert(s2dev.addWrites == adds0 && s2dev.editWrites == edits0 && s2dev.deleteWrites == dels0);
    press('\n');
    editor.tick(false);
    for (unsigned i = 0; i < 4000; ++i) {
      step2();
      drawNow();
      if (hasNow("PASTE OK") || hasNow("CHECK DEVICE") || hasNow("PASTE STALE")) break;
    }
    assert(hasNow("PASTE OK 3/3 S1 D0"));
    assert(s2dev.editWrites - edits0 == 1);
    assert(s2dev.deleteWrites - dels0 == 1);
    assert(s2dev.addWrites - adds0 == 1);
    assert(s2dev.maxDeleteIndex == 3);
    // The final rows: kept rows untouched (E too), C at its cut gate, D gone, P added.
    assert(s2dev.notesByPart[1].size() == 5);
    assert(countRow(rowA) == 1 && countRow(rowB) == 1 && countRow(rowCcut) == 1);
    assert(countRow(rowE) == 1 && countRow(rowP) == 1);
    assert(countRow(rowC) == 0 && countRow(rowD) == 0);
  }
  // Esc keeps every kept note in each phase. Phase 1: Esc after the first delete (before the
  // cut): the cut note is still at its original gate 1900. Phase 2: Esc once the cut's Gate
  // edit is sent: the note is at 960 and the paste stops after it.
  {
    s2dev.notesByPart[1] = {rowA, rowB, rowC, rowD, rowE};
    reread();
    moveCursorTo(32);
    const unsigned dels0 = s2dev.deleteWrites;
    ctrlVKey();
    press('\n');
    editor.tick(false);
    for (unsigned i = 0; i < 4000 && s2dev.deleteWrites == dels0; ++i) step2();
    assert(s2dev.deleteWrites == dels0 + 1);
    press(27);
    for (unsigned i = 0; i < 4000 && editor.barPreview() != nullptr; ++i) step2();
    drawNow();
    assert(editor.barPreview() == nullptr);
    assert(countRow(rowA) == 1 && countRow(rowB) == 1 && countRow(rowC) == 1);
    assert(countRow(rowCcut) == 0 && countRow(rowE) == 1);
    assert(countRow(rowD) == 0 && countRow(rowP) == 0);
    assert(s2dev.notesByPart[1].size() == 4);
    assert(hasNow("MELODY PARTIAL 1/3 S1 D0"));
  }
  {
    s2dev.notesByPart[1] = {rowA, rowB, rowC, rowD, rowE};
    reread();
    moveCursorTo(32);
    const unsigned edits0 = s2dev.editWrites;
    ctrlVKey();
    press('\n');
    editor.tick(false);
    for (unsigned i = 0; i < 4000 && s2dev.editWrites == edits0; ++i) step2();
    assert(s2dev.editWrites == edits0 + 1);
    press(27);
    for (unsigned i = 0; i < 4000 && editor.barPreview() != nullptr; ++i) step2();
    drawNow();
    assert(editor.barPreview() == nullptr);
    assert(countRow(rowA) == 1 && countRow(rowB) == 1 && countRow(rowCcut) == 1);
    assert(countRow(rowE) == 1 && countRow(rowC) == 0 && countRow(rowD) == 0);
    assert(countRow(rowP) == 0 && s2dev.notesByPart[1].size() == 4);
    assert(hasNow("MELODY PARTIAL 2/3 S1 D0"));
  }
  // NO CHANGE: the melody already reads as the clip, so Enter sends nothing.
  {
    s2dev.steps = 16;
    s2dev.notesByPart[1] = {{0, 0, 0, 60, 100, 64, 0, 48}};  // the clip itself: pitch 60, step 1
    reread();
    moveCursorTo(0);
    const unsigned adds0 = s2dev.addWrites, edits0 = s2dev.editWrites, dels0 = s2dev.deleteWrites;
    ctrlVKey();
    drawNow();
    assert(editor.barPreview() != nullptr);
    press('\n');
    editor.tick(false);
    drawNow();
    assert(editor.barPreview() == nullptr);
    assert(hasNow("NO CHANGE"));
    assert(s2dev.addWrites == adds0 && s2dev.editWrites == edits0 && s2dev.deleteWrites == dels0);
  }
  // A delete shifts the cut row. The 2-bar span (bar 4 and bar 1, cursor step 48) holds D at
  // list index 0, so D's delete moves C from index 1 to 0 before C's Gate edit. The edit must
  // find C by its content: sent at index 0, not at its base index 1.
  {
    const std::array<uint8_t, 8> rowDs{0, 0, 0, 53, 100, 64, 0, 48};        // bar 1, in span
    const std::array<uint8_t, 8> rowCs{22, 64, 0, 52, 100, 64, 23, 56};     // 2880, gate 3000
    const std::array<uint8_t, 8> rowCsCut{22, 64, 0, 52, 100, 64, 22, 64};  // cut to 2880
    const std::array<uint8_t, 8> rowEs{37, 64, 0, 54, 100, 64, 0, 48};      // bar 3, kept
    const std::array<uint8_t, 8> rowFs{46, 112, 0, 55, 100, 64, 0, 48};     // bar 4, in span
    const std::array<uint8_t, 8> rowPs{45, 0, 0, 60, 100, 64, 0, 48};       // pasted at 5760
    s2dev.steps = 64;
    s2dev.notesByPart[1] = {rowDs, rowCs, rowEs, rowFs};
    reread();
    seqtrak::Snapshot clipSrc{};
    clipSrc.globalPart = 7; clipSrc.localPart = 0; clipSrc.slot = 0; clipSrc.mode = 1;
    clipSrc.steps = 32; clipSrc.count = 1; clipSrc.usbGeneration = 1;
    clipSrc.raw[0] = {0, 0, 0, 60, 100, 64, 0, 48};
    assert(SharedMelodyBarClipboard::storeMelodyFromSeqtrak(clipSrc, 0, true) ==
           seqtrak::BarClipboardError::Ok);
    moveCursorTo(48);
    const unsigned adds0 = s2dev.addWrites, edits0 = s2dev.editWrites, dels0 = s2dev.deleteWrites;
    ctrlVKey();
    drawNow();
    assert(hasNow("-2 CUT 1 +1 S1 D0"));
    press('\n');
    editor.tick(false);
    for (unsigned i = 0; i < 4000; ++i) {
      step2();
      drawNow();
      if (hasNow("PASTE OK") || hasNow("CHECK DEVICE") || hasNow("PASTE STALE") ||
          hasNow("PASTE INVALID")) break;
    }
    assert(hasNow("PASTE OK 4/4 S1 D0"));
    assert(s2dev.deleteWrites - dels0 == 2);
    assert(s2dev.editWrites - edits0 == 1);
    assert(s2dev.addWrites - adds0 == 1);
    assert(s2dev.lastEditIndex == 0);  // C, after D's delete, is at index 0
    assert(s2dev.notesByPart[1].size() == 3);
    assert(countRow(rowCsCut) == 1 && countRow(rowEs) == 1 && countRow(rowPs) == 1);
    assert(countRow(rowCs) == 0 && countRow(rowDs) == 0 && countRow(rowFs) == 0);
  }
  // Copy a Yamaha four-bar performance using the hardware editor keys, then paste
  // at bar 3 of an eight-bar destination. An explicit R after completion must
  // fetch the actual rows, not merely present the planned preview.
  {
    using Row = std::array<uint8_t, 8>;
    auto row = [](uint16_t start, uint16_t gate, uint8_t note, uint8_t vel) -> Row {
      return {uint8_t(start >> 7), uint8_t(start & 127), 0, note, vel, 64,
              uint8_t(gate >> 7), uint8_t(gate & 127)};
    };
    const std::vector<Row> source = {row(0, 240, 60, 91), row(0, 240, 64, 82),
      row(0, 240, 67, 73), row(275, 95, 62, 88), row(3780, 400, 69, 96), row(6000, 120, 71, 86)};
    const std::vector<Row> base = {row(0, 5, 45, 100), row(3720, 240, 47, 100),
      row(3840, 5, 48, 100), row(11520, 5, 49, 100)};
    const std::vector<Row> expected = {base[0], row(3720, 120, 47, 100), base[3],
      row(3840, 240, 60, 91), row(3840, 240, 64, 82), row(3840, 240, 67, 73),
      row(4115, 95, 62, 88), row(7620, 400, 69, 96), row(9840, 120, 71, 86)};
    const auto savedSource = s2dev.notesByPart[0];
    auto select = [&](char key) {
      press(key);
      for (unsigned i = 0; i < 500 && (!reader.view() || reader.view()->localPart != key - '1'); ++i) step2();
      reread();
      assert(reader.view() && reader.view()->localPart == key - '1');
    };
    auto preview = [&]() {
      moveCursorTo(32);
      const unsigned writes = s2dev.addWrites + s2dev.editWrites + s2dev.deleteWrites;
      ctrlVKey();
      drawNow();
      assert(editor.barPreview() && hasNow("-1 CUT 1 +6 S1 D0") && hasNow("ENTER WRITE"));
      assert(s2dev.addWrites + s2dev.editWrites + s2dev.deleteWrites == writes);
    };
    auto verifyFreshRead = [&](const std::vector<Row>& want) {
      const auto reads = s2dev.noteReads;
      const auto rev = reader.view() ? reader.view()->revision : 0;
      reread();
      assert(s2dev.noteReads >= reads + want.size() + 1);
      assert(reader.view() && reader.view()->revision != rev && reader.view()->steps == 128);
      assert(reader.view()->count == want.size());
      assert(std::is_permutation(want.begin(), want.end(), reader.view()->raw.begin()));
    };
    auto waitPaste = [&]() {
      press('\n');
      editor.tick(false);
      for (unsigned i = 0; i < 4000 && editor.barPreview(); ++i) step2();
      drawNow();
      assert(!editor.barPreview());
    };

    s2dev.steps = 64;
    s2dev.notesByPart[0] = source;
    select('1');
    moveCursorTo(0);
    press('k');
    press('\n');
    editor.tick(false);
    UIEvent copy{}; copy.event_type = GROOVEPUTER_KEY_DOWN;
    copy.key = 'c'; copy.ctrl = true; copy.meta = true;
    editor.handle(copy);
    drawNow();
    assert(hasNow("COPIED MELODY 4 BARS 6 NOTES"));
    // Cross the same local representation boundary used by local Ctrl+V/Ctrl+Fn+C.
    // Local screen dispatch is separately covered by test_melody_chord_bar_clipboard_ui.
    PhraseRuntime::RuntimeSynthEventBuffer empty{}, intermediate{};
    empty.lengthTicks = 4 * PhraseRuntime::kTicksPerBar;
    MelodyBarClipboard::PasteStats localStats{};
    assert(MelodyBarClipboard::preparePasteWhole(empty, 0, *SharedMelodyBarClipboard::buffer(),
        intermediate, localStats) == MelodyBarClipboard::Result::Ready);
    assert(SharedMelodyBarClipboard::storeMelodyFromLocal(intermediate));
    s2dev.steps = 128;
    s2dev.notesByPart[1] = base;
    select('2');
    moveCursorTo(0);
    press('k');
    press('\n');
    editor.tick(false);
    preview();
    waitPaste();
    assert(hasNow("PASTE OK 8/8 S1 D0"));
    verifyFreshRead(expected);
    assert(s2dev.notesByPart[0] == source);

    // Device accepts the first ADD at transport level but does not store it.
    // No later ADD may be sent; the lost row must not yield PASTE OK.
    s2dev.notesByPart[1] = base;
    reread();
    assert(SharedMelodyBarClipboard::storeMelodyFromLocal(intermediate));
    preview();
    const auto adds = s2dev.addWrites;
    s2dev.dropAddWrites = true;
    waitPaste();
    s2dev.dropAddWrites = false;
    assert(!hasNow("PASTE OK") && (hasNow("CHECK DEVICE") || hasNow("MELODY PARTIAL")));
    assert(s2dev.addWrites == adds + 1);
    verifyFreshRead({expected[0], expected[1], expected[2]});
    assert(s2dev.notesByPart[0] == source);
    s2dev.notesByPart[0] = savedSource;
  }
  std::puts("four-bar melody transfer (fresh read-back, silent write loss) PASS");

  // Put the device back as the earlier checks left it.
  s2dev.steps = 16;
  s2dev.notesByPart[1] = savedNotes;
  reread();
  std::puts("partial-span whole-melody paste (gate cut, deletes, Esc keeps kept rows, NO CHANGE) PASS");

  // SEQTRAK playing: the melody screen says STOP SEQTRAK instead of STALE, the
  // status is polled about once a second while it shows, and the read resumes
  // by itself once the device reports stopped.
  {
    if (editor.open()) editor.close();
    device.playing = 1;
    editor.enter(engine,guard,0);
    for (unsigned i=0; i<500 && reader.status()==SessionState::Reading; ++i) step();
    assert(reader.status()==SessionState::Stale && reader.devicePlaying());
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find("STOP SEQTRAK")!=std::string::npos && gfx.text.find("STALE")==std::string::npos);
    gfx.capture(out / "melody-stop-seqtrak.bmp");
    const unsigned polls0 = device.statusReads;
    for (unsigned i=0; i<2500; ++i) step();
    const unsigned polls = device.statusReads - polls0;
    assert(polls >= 1 && polls <= 3);  // one short status read about every second
    device.playing = 0;
    for (unsigned i=0; i<3000 && reader.status()!=SessionState::Reading && !reader.view(); ++i) step();
    assert(reader.status()==SessionState::Reading || reader.view());
    for (unsigned i=0; i<500 && !reader.view(); ++i) step();
    assert(reader.view());
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find("STOP SEQTRAK")==std::string::npos);
    editor.close();
    std::puts("melody STOP SEQTRAK notice and automatic re-read PASS");
  }
  // Retained pattern: a pattern read earlier stays on screen while a new read
  // hits PLAY. The Roll and List headers say STOP SEQ, not STALE (no close in between).
  {
    if (!editor.open()) {
      device.playing = 0;
      editor.enter(engine,guard,0);
      for (unsigned i=0; i<500 && !reader.view(); ++i) step();
    }
    assert(reader.view());
    device.playing = 1;
    UIEvent refreshKey{}; refreshKey.event_type=GROOVEPUTER_KEY_DOWN; refreshKey.key='r';
    editor.handle(refreshKey);
    for (unsigned i=0; i<500 && reader.status()==SessionState::Reading; ++i) step();
    assert(reader.status()==SessionState::Stale && reader.devicePlaying());
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find("STOP SEQ")!=std::string::npos && gfx.text.find("STALE")==std::string::npos);
    UIEvent listKey{}; listKey.event_type=GROOVEPUTER_KEY_DOWN; listKey.key='v';
    editor.handle(listKey);
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find("STOP SEQ")!=std::string::npos && gfx.text.find("STALE")==std::string::npos);
    device.playing = 0;
    for (unsigned i=0; i<3000 && !reader.view(); ++i) step();
    assert(reader.view());
    gfx.text.clear(); page.draw(gfx);
    assert(gfx.text.find("STOP SEQ")==std::string::npos);
    editor.close();
    std::puts("retained pattern STOP SEQ header PASS");
  }
  std::puts("device UI stage 2 PASS");
}
