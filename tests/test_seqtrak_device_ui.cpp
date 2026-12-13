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
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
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
  bool insertionTest{}, inserted{};
  bool dropReads{};
  std::array<uint8_t,8> insertedNote{};
  uint8_t project{};
  bool send(Packet packet) {
    if (packet.bytes[0]==4 && packet.bytes[1]==0xf0 && packet.bytes[3]==0x10)
      writing=true;
    if (writing) ++packets;
    if (assembler.consume(packet)!=AssembleResult::Complete) return true;
    auto f=assembler.frame();
    if (dropReads && f.bytes[2]!=0x10) return true;
    if (f.bytes[2]==0x10) {
      assert(f.bytes[7]==0x20);
      if (insertionTest) {
        assert(f.bytes[6]==0x72 && !inserted);
        for (unsigned i=0;i<8;++i) insertedNote[i]=f.bytes[9+i];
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
      if (insertionTest && inserted && f.bytes[7]==0x20 && f.bytes[8]==1)
        for (auto b : insertedNote) response.bytes[response.size++]=b;
      if (f.bytes[7]==0x20 && copied && f.bytes[8]==1)
        for (auto b : {1,52,0,126,100,64,0,120}) response.bytes[response.size++]=b;
      if (f.bytes[7]==0 && f.bytes[8]==1)
        for (auto b : {1,52,0,66,90,64,0,120}) response.bytes[response.size++]=b;
      if (pickup && f.bytes[8]==2)
        for (auto b : {0,30,0,70,90,64,0,120}) response.bytes[response.size++]=b;
      if (!f.bytes[8]) for (auto b : {0,60,0,126,100,64,0,120}) response.bytes[response.size++]=b;
    } else if (f.bytes[6]==1 && f.bytes[8]==0x15) {
      response.bytes[response.size++]=project;
    } else if (f.bytes[8]==0x16) {
      response.bytes[response.size++]=0; response.bytes[response.size++]=16;
    } else response.bytes[response.size++]=0;
    response.bytes[response.size++]=0xf7;
    return true;
  }
  void deliver(Reader& reader,unsigned now,unsigned generation=1) {
    if (!response.size) return;
    for(unsigned i=0;i<response.size;i+=3) {
      unsigned n=response.size-i; Packet p{}; p.bytes[0]=n>3?4:4+n;
      for(unsigned j=0;j<3&&j<n;++j) p.bytes[j+1]=response.bytes[i+j];
      reader.receive(p,now,generation);
    }
    response={};
  }
};
int main() {
  const auto out = std::filesystem::absolute("build/seqtrak-device-ui");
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
    DrumPeer kick;
    kick.finish(reader);
    gfx.text.clear(); display.update();
    assert(gfx.text.find("KICK")!=std::string::npos);
    assert(gfx.text.find("READ ONLY")!=std::string::npos);
    assert(gfx.text.find("N60 V100 G240 RET2 TIME58")!=std::string::npos);
    UIEvent refresh{}; refresh.event_type=GROOVEPUTER_KEY_DOWN; refresh.key='r';
    assert(display.handleEvent(refresh));
    gfx.text.clear(); display.update();
    assert(gfx.text.find("READING")!=std::string::npos && gfx.text.find("N60")==std::string::npos);
    DrumPeer four;
    four.now=kick.now; four.length=64; four.fourOnFloor=true;
    four.finish(reader);
    gfx.text.clear(); display.update();
    assert(gfx.text.find("STEP 1/64")!=std::string::npos);
    assert(gfx.text.find("N60 V118 G120 RET0 TIME60")!=std::string::npos);
    gfx.capture(out / "drums-kick.bmp");
    auto jumpPage=shortcut;
    jumpPage.key='4';
    assert(display.handleEvent(jumpPage));
    assert(display.currentPageIndex()==WorkflowPages::kDrums && screen.open());
    UIEvent select{}; select.event_type=GROOVEPUTER_KEY_DOWN; select.key='7';
    assert(display.handleEvent(select));
    display.update();
    DrumPeer perc;
    perc.lane=6; perc.length=128; perc.now=four.now;
    perc.finish(reader);
    display.update();
    UIEvent jump{}; jump.event_type=GROOVEPUTER_KEY_DOWN;
    jump.scancode=GROOVEPUTER_RIGHT; jump.ctrl=true;
    for (unsigned i=0;i<4;++i) assert(display.handleEvent(jump));
    gfx.text.clear(); display.update();
    assert(gfx.text.find("PERC 2")!=std::string::npos);
    assert(gfx.text.find("STEP 65/128")!=std::string::npos);
    assert(gfx.text.find("STEP 65  REST")!=std::string::npos);
    gfx.capture(out / "drums-128.bmp");
    // Notifications and missed reads do not launch a new scan or jump to step 1.
    for (int i=0;i<4;++i) {
      reader.receive(Packet{{4,0xf0,0x43,0x10}},perc.now,1);
      reader.receive(Packet{{4,0x7f,0x1c,0x0c}},perc.now,1);
      reader.receive(Packet{{4,0x70,0x26,0}},perc.now,1);
      reader.receive(Packet{{6,64,0xf7,0}},perc.now,1);
      gfx.text.clear(); display.update();
      assert(gfx.text.find("CHANGED")!=std::string::npos);
      assert(gfx.text.find("STEP 65/128")!=std::string::npos && reader.drumView());
    }
    assert(display.handleEvent(refresh)); display.update();
    DrumPeer lost;
    lost.now=perc.now; lost.lane=6; lost.length=128; lost.fault=DrumPeer::Fault::Silence;
    lost.finish(reader);
    assert(reader.status()==SessionState::Timeout);
    screen.tick(false,100000);
    gfx.text.clear(); display.update();
    assert(gfx.text.find("STEP 65/128")!=std::string::npos);
    assert(gfx.text.find("TIMEOUT 70 46 01")!=std::string::npos);
    assert(reader.status()==SessionState::Timeout);
    gfx.capture(out / "drums-timeout.bmp");
    perc.now=lost.now+1000;
    select.key=27;
    assert(display.handleEvent(select) && !screen.open());
    perc.pump(reader);
    assert(!reader.engaged() && !reader.view() && !reader.drumView());
    assert(engine.sceneManager().getCurrentDrumPatternIndex()==localSlot);
    gfx.text.clear(); display.update();
    assert(gfx.text.find("Alt+T SEQTRAK")!=std::string::npos);
    assert(display.handleEvent(jumpPage));
    assert(display.currentPageIndex()==WorkflowPages::kSynthA);
    shortcut.key=0; shortcut.scancode=GROOVEPUTER_T;
    assert(display.handleEvent(shortcut) && editor.open());
    // The global modal handler must send Alt+T and 4 to the synth page.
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
    for (auto toggle : {shortcut,plainFour}) {
      assert(display.handleEvent(toggle) && screen.open() && !editor.open());
      DrumPeer returnDrum; returnDrum.now=perc.now; returnDrum.lane=6; returnDrum.length=128;
      returnDrum.pump(reader);
      display.update();
      returnDrum.finish(reader);
      perc.now=returnDrum.now;
      gfx.text.clear(); display.update();
      assert(gfx.text.find("STEP 65/128")!=std::string::npos);
      assert(display.handleEvent(select) && !screen.open() && editor.open());
      melodyPull();
      gfx.text.clear(); display.update();
      assert(gfx.text.find("S6  ENT")!=std::string::npos);
      assert(display.currentPageIndex()==WorkflowPages::kSynthA && !device.packets);
    }
    assert(gfx.text.find("4 DRUM")!=std::string::npos);
    device.response.bytes={0xf0,0x43,0x10,0x7f,0x1c,0x0c,0x74,0,1,0xf7};
    device.response.size=10;
    device.deliver(reader,perc.now++);
    gfx.text.clear(); display.update();
    assert(gfx.text.find("R REFRESH")!=std::string::npos && gfx.text.find("S6  ENT")!=std::string::npos);
    gfx.capture(out / "melody-changed.bmp");
    // Physical disconnect invalidates the wire. A fresh read of an identical
    // pattern restores the visible position, without a write or automatic pull.
    reader.service(perc.now++,2,false,false,true,[&](Packet){assert(false);return false;});
    for (unsigned i=0;i<100;++i) editor.tick(false,10000+i*100);
    gfx.text.clear(); display.update();
    assert(gfx.text.find("STALE")!=std::string::npos && gfx.text.find("S6  ENT")!=std::string::npos);
    assert(!reader.engaged() && !device.packets);
    assert(gfx.text.find("R RETRY")!=std::string::npos && gfx.text.find("READ ONLY")!=std::string::npos);
    gfx.capture(out / "melody-stale.bmp");
    assert(display.handleEvent(refresh));
    melodyPull(2);
    gfx.text.clear(); display.update();
    assert(gfx.text.find("S6  ENT")!=std::string::npos && !device.packets);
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
    for (int n : {1,2}) {
      assert(localDrums.handleEvent(tab) && localDrums.activePageIndex()==n);
      assert(localDrums.handleEvent(shortcut) && screen.open());
      assert(localDrums.handleEvent(shortcut) && !screen.open());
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
  gfx.text.clear(); page.draw(gfx); assert(gfx.text.find("S4  ENT")!=std::string::npos);
  readPart('2'); readPart('1');
  gfx.text.clear(); page.draw(gfx); assert(gfx.text.find("S4  ENT")!=std::string::npos);
  editor.close(); editor.enter(engine,guard,0);
  for (int i=0;i<500 && !reader.view();++i) step();
  assert(reader.view());
  gfx.text.clear(); page.draw(gfx); assert(gfx.text.find("S4  ENT")!=std::string::npos);
  // A different project on the same cable and pattern must not inherit S4.
  editor.close(); device.project=1; editor.enter(engine,guard,0);
  for (int i=0;i<500 && !reader.view();++i) step();
  assert(reader.view() && reader.view()->project==1);
  gfx.text.clear(); page.draw(gfx); assert(gfx.text.find("S1  ENT")!=std::string::npos);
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
  assert(gfx.text.find("TIMEOUT")!=std::string::npos && gfx.text.find("S2  ENT")!=std::string::npos);
  for (int i=0;i<10;++i) step();
  assert(reader.status()==SessionState::Timeout);
  editor.close(); device.dropReads=false; editor.enter(engine,guard,0);
  for (int i=0;i<2000 && !reader.view();++i) step();
  assert(reader.view());
  gfx.text.clear(); page.draw(gfx); assert(gfx.text.find("S2  ENT")!=std::string::npos);
  key('r');
  editor.close(); editor.enter(engine,guard,0);
  for (int i=0;i<2000 && !reader.view();++i) step();
  assert(reader.view());
  gfx.text.clear(); page.draw(gfx); assert(gfx.text.find("S2  ENT")!=std::string::npos);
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
  key('r');
  for (int i=0;!reader.view() && i<500;++i) step();
  assert(reader.view() && !device.packets);
  device.pickup=true;
  key('1');
  for (int i=0;!reader.view() && i<500;++i) step();
  assert(reader.view() && reader.view()->count==3);
  key('v');
  nav(GROOVEPUTER_UP);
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
  assert(gfx.text.find("GRID")!=std::string::npos && gfx.text.find("S2  ENT")!=std::string::npos);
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
  assert(gfx.text.find("S2  ENT")!=std::string::npos);
  UIEvent back{}; back.event_type=GROOVEPUTER_KEY_DOWN; back.scancode=GROOVEPUTER_LEFT;
  editor.handle(back);
  press('f'); press('f'); press('f');
  UIEvent move{}; move.event_type=GROOVEPUTER_KEY_DOWN; move.alt=true;
  move.scancode=GROOVEPUTER_RIGHT; editor.handle(move);
  gfx.text.clear(); page.draw(gfx);
  assert(gfx.text.find("TIME 60>180")!=std::string::npos);
  press(27); press('f');
  event={}; event.event_type=GROOVEPUTER_KEY_DOWN; event.key='f'; editor.handle(event);
  event={}; event.event_type=GROOVEPUTER_KEY_DOWN; event.alt=true; event.scancode=GROOVEPUTER_RIGHT; editor.handle(event); editor.handle(event);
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
}
