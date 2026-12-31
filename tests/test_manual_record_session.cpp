// Standalone quick start. Run two processes in the same initially empty SDL sandbox.
#include <cassert>
#include <cstdio>
#include <filesystem>
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/input/internal_synth_output.h"
#include "src/input/performance_input_fanout.h"
#include "src/input/call_response_listener.h"
#include "src/input/looper.h"
#include "src/output/output_ownership.h"
#include "src/state/generation_access.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/pages/perform_page.h"
#include "src/ui/workflow_mode.h"
#include "src/platform/cardputer_midi_song_export.h"
#include "seqtrak_ui_screen.h"

SerialMock Serial;
SDMock SD;
static uint32_t now;
int main(int argc, char** argv) {
  using namespace GroovePuterLooper;
  using namespace GroovePuterOutput;
  using namespace WorkflowPages;
  assert(argc == 2 && !GroovePuterState::legacyGenerationAllowed());
  const bool create = std::string(argv[1]) == "record";
  assert(create || std::string(argv[1]) == "resume");
  SD.setRoot(std::filesystem::current_path());
  SceneStorageSdl storage;
  MiniAcid engine(22050.0f, &storage);
  engine.init();
  Screen screen;
  screen.begin();
  AudioMutationGate gate;
  InternalSynthOutput internal(engine,gate);
  MusicalEventRouter router;
  assert(router.addSink(internal));
  PerformanceKeyboard keyboard(router);
  auto& listener = GroovePuterCallResponse::callResponseListener();
  listener.setOutputRouter(&router);
  auto& loop = looper();
  loop.setPlayer(&listener.responder());
  loop.setNowFunction([]() { return now; });
  loop.setCountIn(true);
  PerformanceInputFanout fanout;
  fanout.set(&listener,&loop);
  keyboard.setInputObserver(&fanout);
  MiniAcidDisplay display(screen, engine, keyboard);
  display.setAudioGuard(AudioGuard{[](void*){},[](void*){},&engine});
  display.dismissSplash();
  auto shot = [&](const char* name) {
    screen.text.clear();
    display.update();
    if (const auto* dir=std::getenv("GP_SESSION_FRAMES"))
      screen.capture(std::string(dir)+"/"+name+".bmp");
  };
  auto key = [&](char c, KeyScanCode scan = KeyScanCode{}, bool alt=false, bool ctrl=false) {
    UIEvent e{};
    e.event_type=GROOVEPUTER_KEY_DOWN;
    e.key=c; e.scancode=scan; e.alt=alt; e.ctrl=ctrl;
    if (!display.handleEvent(e)) {
      std::fprintf(stderr,"unhandled page %d key %d scan %d\n",display.currentPageIndex(),int(c),int(scan));
      std::abort();
    }
  };
  auto go = [&](char digit, int page) {
    key(digit, KeyScanCode{}, true);
    assert(display.currentPageIndex()==page);
    display.update();
  };
  auto step = [&](unsigned tick) {
    now = (tick * 2000000ULL + 48) / 96;
    loop.service(now,nullptr,120);
  };
  auto peak = [&]() {
    int16_t pcm[512]{};
    engine.generateAudioBuffer(pcm,512);
    int value=0;
    for(auto sample : pcm) value=std::max(value,std::abs(int(sample)));
    return value;
  };
  if (create) {
    assert(display.currentPageIndex()==kPattern);
    shot("01-overview");
    assert(engine.createBlankProject("Handmade")==MiniAcid::NewProjectResult::Created);
    engine.setBpm(120);
    go('7',kPerform);
    assert(keyboard.target()==MusicalEventTarget::SynthA);
    for(int i=0; i<3 && mode(Track::SynthA)!=Mode::Internal; ++i) key('o',{},true);
    assert(mode(Track::SynthA)==Mode::Internal);
    for(int i=0;i<6;++i) key('\t');
    for(int i=0;i<performLoopRow(PerformLoopRow::LoopBars);++i) key(0,GROOVEPUTER_DOWN);
    key(0,GROOVEPUTER_LEFT);
    shot("02-loop");
    assert(loop.bars()==1 && loop.channel()==0 && loop.countIn());
    key(27,GROOVEPUTER_ESCAPE);
    step(0);
    key('z');
    for(int i=0;i<4;++i) {
      step(i*24);
      assert(loop.state()==Looper::State::Armed && loop.takeClick()==(i?1:2));
    }
    shot("03-count");
    assert(loop.empty());
    // Three irregularly timed strikes of a single calibration key.
    for (auto tick : {96u,119u,155u}) {
      step(tick);
      assert(loop.state()==Looper::State::Record);
      key('a');
      assert(peak()>20);
      step(tick+8);
      assert(keyboard.keyUp('a'));
    }
    step(192);
    assert(loop.state()==Looper::State::Play && loop.noteCount()==3 && peak()>20);
    shot("04-repeat");
    key('z');
    step(201); key('s'); step(205); assert(keyboard.keyUp('s')); key('z');
    assert(loop.noteCount()==4);
    key('v'); assert(loop.noteCount()==3);
    key('c'); assert(loop.state()==Looper::State::Stopped);
    key('\t');
    for(int i=performLoopRow(PerformLoopRow::LoopBars);i<performLoopRow(PerformLoopRow::ToMelody);++i)
      key(0,GROOVEPUTER_DOWN);
    shot("05-transfer");
    key('\n');
    assert(engine.currentSequencedSource(0)==MiniAcid::SequencedSource::Pattern);
    key('\n');
    go('1',kSynthA);
    shot("06-melody");
    assert(engine.currentSequencedSource(0)==MiniAcid::SequencedSource::Phrase);
    const auto& notes=engine.currentPhraseBuffer(0);
    assert(notes.count==3 && notes.events[0].startTick==0 && notes.events[1].startTick==92 && notes.events[2].startTick==236);
    for(int i=0;i<3;++i) assert(notes.events[i].durationSubticks==32*16);
    // Move the first two strikes by a sixteenth. Preview leaves actual ticks intact.
    key('b',{},false,true);
    for(int i=0;i<3;++i) key(0,GROOVEPUTER_RIGHT);
    key('x',{},false,true);
    key(0,GROOVEPUTER_RIGHT);
    shot("06a-move");
    assert(notes.events[0].startTick==0 && notes.events[1].startTick==92);
    key('v',{},false,true);
    assert(notes.events[0].startTick==24 && notes.events[1].startTick==116 && notes.events[2].startTick==236);
    key('z',{},false,true);
    assert(notes.events[0].startTick==0 && notes.events[1].startTick==92);
    key('y',{},false,true);
    assert(notes.events[0].startTick==24 && notes.events[1].startTick==116);
    key('\n',{},true);
    assert(engine.isMelodySlot(0,0,0));
    go('4',kDrums);
    key(0,GROOVEPUTER_UP); // Focus the grid on the first lane.
    key('\n');
    for(int i=0;i<10;++i) key(0,GROOVEPUTER_RIGHT);
    key('\n');
    shot("07-drums");
    go('6',kArrange);
    if(engine.songModeEnabled()) key('m',{},true);
    key('c');
    shot("08-preview");
    key('\n'); key('d');
    assert(engine.songLength()==2);
    shot("09-repeat");
    auto& song=engine.sceneManager().currentScene().songs[0];
    assert(song.positions[0].patterns[0]==0 && song.positions[1].patterns[0]==0);
    assert(song.positions[0].patterns[2]>=0 && song.positions[1].patterns[2]==song.positions[0].patterns[2]);
    for(int i=0;i<3;++i) key(0,GROOVEPUTER_RIGHT);
    key('u',{},false,true);
    assert(song.positions[0].patterns[2]!=song.positions[1].patterns[2]);
    key('\n'); display.update();
    assert(display.currentPageIndex()==kDrums);
    shot("09a-private");
    key('e',GROOVEPUTER_E,true);
    key(0,GROOVEPUTER_DOWN);
    key(0,GROOVEPUTER_LEFT);
    key(0,GROOVEPUTER_LEFT);
    shot("09b-nudge");
    key(27,GROOVEPUTER_ESCAPE);
    go('6',kArrange);
    key('k'); assert(engine.isPlaying());
    shot("09c-join");
    key(27,GROOVEPUTER_ESCAPE); assert(!engine.isPlaying());
    go('0',kProject);
    key(0,GROOVEPUTER_DOWN);
    key('\n');
    shot("10-save");
  }
  assert(engine.currentSceneName()=="Handmade" && engine.songLength()==2);
  assert(engine.isMelodySlot(0,0,0));
  const auto& saved=engine.sceneManager().currentScene();
  const auto& rows=saved.songs[0].positions;
  assert(rows[0].patterns[0]==rows[1].patterns[0] && rows[0].patterns[2]!=rows[1].patterns[2]);
  for(int i=0;i<2;++i) {
    const int slot=rows[i].patterns[2];
    assert(slot>=0 && slot<16);
    const auto& drum=saved.drumBanks[slot/8].patterns[slot%8].voices[0].steps[10];
    assert(drum.hit && drum.timing==(i ? -2 : 0));
  }
  engine.setSongMode(true);
  engine.setSongPosition(0);
  engine.start();
  int max=0;
  for(int i=0;i<130;++i) max=std::max(max,peak());
  engine.stop();
  assert(max>20);
  GroovePuterMidi::MidiSongExportFileResult file{};
  assert(exportCurrentSongAsMidi(engine,file));
  std::printf("PASS %s, 2 rows, local peak %d, export %s\n",argv[1],max,file.path);
}
