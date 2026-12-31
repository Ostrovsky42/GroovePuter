#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <chrono>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#define private public
#include "src/dsp/miniacid_engine.h"
#undef private
#include "src/state/undo_owner.h"
#include "src/state/undo_receipts.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "platform_sdl/sdl_display.h"
#include "src/audio/pattern_paging.h"
#include "src/audio/audio_mutation_gate.h"
#include "src/input/performance_keyboard.h"
#include "src/input/cardputer_input_edges.h"
#include "src/input/musical_event_queue.h"
#include "src/platform/cardputer_material_publication_session.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/pages/synth_sequencer_page.h"
#include "src/ui/workflow_mode.h"
#include "src/phrase/runtime_phrase_edit.h"

#include "seqtrak_ui_screen.h"
#include "src/state/scene_revision.h"

SerialMock Serial;
SDMock SD;

// Fail only nothrow preview storage, never the test harness or the renderer.
static int failAfter = -1;
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
  if (failAfter >= 0 && (n==sizeof(MiniAcid::Answer) || n==sizeof(PhraseRuntime::RuntimeSynthEventBuffer))
      && !failAfter--) return nullptr;
  try { return ::operator new(n); } catch (...) { return nullptr; }
}

namespace {


using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;

void checkMix(MiniAcid& engine, const std::filesystem::path& dir) {
  assert(engine.currentDrumBankIndex()==0 && engine.currentDrumPatternIndex()==0);
  const auto& d=engine.sceneManager().getCurrentDrumPattern();
  std::ifstream rows(dir/"expected.tsv");
  std::string header;
  std::getline(rows,header);
  bool expected[8][16]{};
  int v,s,acc,velocity,timing,fx,param,probability,count=0;
  while (rows>>v>>s>>acc>>velocity>>timing>>fx>>param>>probability) {
    assert(v>=0 && v<8 && s>=0 && s<16 && !expected[v][s]);
    expected[v][s]=true;
    const auto& hit=d.voices[v].steps[s];
    assert(hit.hit && hit.accent==acc && hit.velocity==velocity && hit.timing==timing &&
           hit.fx==fx && hit.fxParam==param && hit.probability==probability);
    ++count;
  }
  assert(rows.eof() && count==15);
  for (int i=0;i<8;++i) for (int j=0;j<16;++j)
    assert(d.voices[i].steps[j].hit==expected[i][j]);
  assert(d.rimChoiceMask()==0x0200 && d.voices[5].steps[11].isCymbal());
  assert(d.groove.swing==0.25f && d.groove.humanize==0.125f);
  for (const auto& lane:d.lanes) assert(lane.nodeCount==0);
  std::puts("My Drums: all 15 hits + Mid/Rim + Cymbal + groove PASS");
}

} // namespace

int main(int argc, char** argv) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "g1-sd";
  fs::create_directories(root);
  fs::current_path(root);
  SD.setRoot(root);
  GroovePuterPlatform::clearMaterialPublication("g1", 0);
  PatternPagingService::setProjectName("g1");
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine{kSampleRate, &storage};
  engine.init();
  engine.setSongMode(false);
  const bool custom=argc==2;
  const char* project=custom ? "DRG1MIX01" : "default";
  if (custom) {
    const auto dir=fs::path(argv[1]);
    assert(fs::copy_file(dir/"generated/DRG1MIX01.json",root/"DRG1MIX01.json"));
    assert(engine.loadSceneByName(project));
    assert(!engine.lastSceneLoadRecoveredAutosave() && engine.bpm()==126);
    checkMix(engine,dir);
  }
  engine.setBpm(120);
  Screen gfx;
  gfx.begin();
  UI::currentStyle = VisualStyle::MINIMAL;
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  AudioMutationGate gate;
  engine.setAcceptAudioMutationGate(&gate);
  AudioGuard guard;
  guard.context = &gate;
  guard.lock = [](void* ctx) { static_cast<AudioMutationGate*>(ctx)->lockControl(); };
  guard.unlock = [](void* ctx) { static_cast<AudioMutationGate*>(ctx)->unlockControl(); };
  display.setAudioGuard(guard);
  display.dismissSplash();
  auto key = [&](char ch, bool alt=false, bool ctrl=false, int scan=0, bool repeat=false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = ch;
    e.alt = alt;
    e.ctrl = ctrl;
    e.repeat = repeat;
    e.scancode = static_cast<decltype(e.scancode)>(scan);
    AudioMutationScope scope(gate);
    assert(display.handleEvent(e));
  };
  MusicalEventQueue queue;
  engine.setPatternEventQueue(&queue);
  queue.setPhaseReader([](void* ctx) {return static_cast<MiniAcid*>(ctx)->transportPhaseSteps();}, &engine);
  uint32_t block=0;
  int frames=0;
  std::vector<ScheduledMusicalEvent> notes;
  auto render = [&](int count) {
    while (count > 0) {
      int16_t samples[128];
      int n=std::min(count,128);
      queue.beginMidiRenderBlock(++block,n,engine.transportPhaseSteps(),engine.bpm(),kSampleRate,
                                 engine.isPlaying(),false,true);
      engine.generateAudioBuffer(samples,n);
      queue.endMidiRenderBlock();
      ScheduledMusicalEvent ev{};
      while (queue.tryPop(ev)) {
        if (ev.event.target!=MusicalEventTarget::SynthA && ev.event.target!=MusicalEventTarget::SynthB) continue;
        notes.push_back(ev);
        std::printf("frame=%d voice=%d kind=%d note=%d\n",frames+ev.frameOffset,
                    int(ev.event.target),int(ev.event.type),int(ev.event.note));
      }
      frames+=n;
      count-=n;
    }
  };
  display.goToPage(WorkflowPages::kSynthA);
  key('n',true);
  Buffer motif{};
  motif.count=4;
  motif.events[0]={32, 407, 48, 91, 100, 0, 0, 0};
  motif.events[1]={97, 211, 52, 85, 100, 1, 0, 0};
  motif.events[2]={193, 208, 55, 76, 100, 0, 0, 0};
  motif.events[3]={288, 355, 50, 83, 100, 0, 0, 0};
  assert(SynthSequencerPage::replaceMelodyFor(engine,guard,0,motif));
  auto& history=GroovePuterUndo::undoOwner();
  const auto original=engine.currentPhraseBuffer(0);
  auto unchanged=[&]{assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(0),original));};
  auto snapshot = [&](const char* state, const char* filename) {
    gfx.text.clear();
    display.update();
    assert(gfx.text.find(state)!=std::string::npos);
    if (auto* path = std::getenv("G1_SHOTS"))
      gfx.capture((fs::path(path)/filename).string());
  };
  auto trace = [&](int v, const char* tag, unsigned version, unsigned sounding, unsigned heard) {
    auto* a=engine.answerFor(v);
    assert(a);
    std::printf("%s frame=%d tick=%u pick=%u v=%u active=%u heard=%u length=%u\n",
        tag,frames,engine.currentPhrasePlayTick(v),a->direction[a->selected],a->version,
        a->sounding,a->heard.load(),engine.currentPhraseBuffer(v).lengthTicks);
    assert(a->version==version && a->sounding==sounding && a->heard==heard);
  };
  const auto start=std::chrono::steady_clock::now();
  key('f',true);
  assert(engine.isPlaying());
  std::printf("prepareUs=%lld\n",(long long)std::chrono::duration_cast<std::chrono::microseconds>(
      std::chrono::steady_clock::now()-start).count());
  constexpr int bar=kSampleRate*2;
  assert(engine.answerFor(0)->count==3);
  trace(0,"open",1,0,0);
  render(bar);
  key('\n');
  unchanged();
  render(bar-60);
  assert(engine.currentPhrasePlayTick(0)==767);
  trace(0,"Resolve",1,1,1);
  key(0,false,false,GROOVEPUTER_RIGHT);
  key(0,false,false,GROOVEPUTER_RIGHT);
  key('\n');
  unchanged();
  trace(0,"Return early Enter",3,1,1);
  assert(engine.answerFor(0)->direction[engine.answerFor(0)->selected]==2);
  const auto chosen=*engine.answerFor(0)->choices[2];
  snapshot("WAIT","waiting.bmp");
  render(61);
  unchanged();
  render(bar);
  key('\n');
  unchanged();
  trace(0,"Return boundary Enter",3,3,1);
  render(bar/5);
  trace(0,"Return attack",3,3,3);
  snapshot("HEARD","heard.bmp");
  unchanged();
  key('\n',false,false,0,true);
  unchanged();
  key('\n');
  assert(engine.currentPhraseBuffer(0).lengthTicks==768);
  assert(!engine.isPlaying());
  assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(0),chosen));
  snapshot("MEL","accepted.bmp");
  key(0,false,false,GROOVEPUTER_UP);
  const auto& edited = engine.currentPhraseBuffer(0);
  assert(edited.events[4].note!=chosen.events[4].note);
  for (int i=0;i<chosen.count;++i) {
    assert(edited.events[i].startTick==chosen.events[i].startTick);
    if (i!=4) assert(RuntimePhraseEdit::sameEventExceptStart(edited.events[i],chosen.events[i]));
  }
  key('z',false,true);
  assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(0),chosen));
  key('z',false,true);
  unchanged();
  key('y',false,true);
  assert(engine.currentPhraseBuffer(0).lengthTicks==768);
  assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(0),chosen));
  std::puts("ANSWER quick Enter PASS");
  key('z',false,true);
  unchanged();
  const auto undo = history.undoDepth(), redo = history.redoDepth();
  const auto revision=GroovePuterState::sceneRevisionSnapshot();
  for (int n=0;n<4;++n) {
    failAfter=n;
    key('f',true);
    assert(failAfter<0 && !engine.answerFor(0) && !engine.isPlaying());
    unchanged();
  }
  std::printf("Answer=%zu buffer=%zu receipt=%zu\n",sizeof(MiniAcid::Answer),sizeof(Buffer),
              sizeof(GroovePuterUndo::RuntimePhraseUndoPayload));
  for (int i=0; i<64; ++i) {
    key('f',true);
    assert(engine.answerFor(0) && !engine.answerFor(0)->ready());
#ifdef __GLIBC__
    if (i==7 || i==31 || i==63) std::printf("heap %d active=%zu\n",i+1,mallinfo2().uordblks);
#endif
    key(0,false,false,GROOVEPUTER_LEFT);
    key(27);
#ifdef __GLIBC__
    if (i==7 || i==31 || i==63) std::printf("heap %d idle=%zu\n",i+1,mallinfo2().uordblks);
#endif
    assert(!engine.isPlaying() && !engine.answerFor(0));
    unchanged();
  }
  key('f',true);
  render(2*bar-60);
  key(0,false,false,GROOVEPUTER_RIGHT);
  key(0,false,false,GROOVEPUTER_LEFT);
  key('\n');
  trace(0,"ABA -1",3,1,1);
  unchanged();
  render(bar+61);
  key('\n');
  trace(0,"ABA boundary",3,3,1);
  unchanged();
  render(100);
  key('\n');
  unchanged();
  render(bar/6);
  trace(0,"ABA attack",3,3,3);
  unchanged();
  key(27);
  unchanged();
  assert(!engine.isPlaying() && history.undoDepth()==undo && history.redoDepth()==redo);
  assert(GroovePuterState::sceneRevisionSnapshot().currentRevision==revision.currentRevision);
  key('y',false,true);
  assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(0),chosen));
  key('z',false,true);
  unchanged();
  std::puts("ABA / Esc / Redo PASS");
  key('y',false,true);
  assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(0),chosen));
  key('\n',true);
  Buffer saved{};
  assert(engine.loadCurrentSlotMelody(0,saved));
  assert(RuntimePhraseEdit::same(saved,chosen));
  assert(engine.saveSceneToStorage());
  engine.currentPhraseBuffer(0).events[0].note=1;
  assert(engine.loadSceneByName(project));
  assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(0),chosen));
  std::puts("Undo / Redo / ACCEPT / Save / reload PASS");
  if (custom) {
    checkMix(engine,argv[1]);
    return 0;
  }
  assert(SynthSequencerPage::replaceMelodyFor(engine,guard,0,original));
  for (bool panic : {false,true}) {
    key('f',true);
    key(' ',panic);
    assert(!engine.isPlaying());
    display.update();
    assert(!engine.answerFor(0));
    unchanged();
  }
  for (int which=0;which<6;++which) {
    key('f',true);
    render(bar+bar/5);
    assert(engine.answerFor(0)->ready());
    auto& scene=engine.sceneManager().currentScene();
    auto& groove=engine.sceneManager().editCurrentDrumPattern().groove;
    const auto oldGroove=groove;
    const auto oldName=PatternPagingService::currentProjectName();
    auto& note=engine.currentPhraseBuffer(0).events[1].note;
    switch (which) {
      case 0: ++scene.generatorParams.scaleRoot; break;
      case 1: groove.swing=0.16f; break;
      case 2: ++note; break;
      case 3: PatternPagingService::setProjectName("changed"); break;
      case 4: engine.set303PatternIndex(0,1); break;
      case 5: display.goToPage(WorkflowPages::kSynthB); break;
    }
    if (which!=5) key('\n');
    assert(!engine.answerFor(0) && !engine.isPlaying());
    switch (which) {
      case 0: --scene.generatorParams.scaleRoot; break;
      case 1: groove=oldGroove; break;
      case 2: assert(note==53); --note; break;
      case 3: PatternPagingService::setProjectName(oldName); break;
      case 4: engine.set303PatternIndex(0,0); break;
      case 5: display.goToPage(WorkflowPages::kSynthA); break;
    }
    unchanged();
  }
  std::puts("Stop / Panic / owner conflicts PASS");
  // A producer may finish a block between HID sampling and UI dispatch.
  // Delay the *same* edge until after the true attack, not a fresh Enter.
  key('f',true);
  render(bar+bar/12-1);
  assert(engine.currentPhrasePlayTick(0)==415);
  const auto early=engine.answerEnterPermit();
  render(64);
  trace(0,"enter at 415 / dispatch at 416",1,1,1);
  assert(!engine.allowAnswerEnter(early,false));
  unchanged();
  struct Keys {
    std::vector<uint8_t> hid_keys{0x28};
    std::vector<char> word{};
    bool alt=false,ctrl=false,shift=false,fn=false;
  } held,shift;
  shift.shift=true;
  assert(GroovePuterInput::shouldDispatchHid(shift,held,true,0x28));
  const auto fresh=engine.answerEnterPermit();
  assert(!engine.allowAnswerEnter(fresh,GroovePuterInput::containsHid(held,0x28)));
  assert(engine.allowAnswerEnter(fresh,false));
  struct Controls {
    std::vector<uint8_t> hid_keys{};
    std::vector<char> word{};
    bool space=false,alt=false;
  } prior, controls;
  prior.alt=true;
  controls.hid_keys={0x28,0x2c};
  controls.space=true;
  assert(GroovePuterInput::answerExitEdge(controls,prior,true)==' ');
  controls.hid_keys={0x28};
  controls.space=false;
  controls.word={'`'};
  assert(GroovePuterInput::answerExitEdge(controls,prior,true)==27);
  assert(!GroovePuterInput::answerExitEdge(controls,controls,true));
  key(27);
  key('f',true);
  render(bar+bar/6);
  assert(!engine.allowAnswerEnter(fresh,false)); // same voice, version and notes
  key(27);
  std::puts("WAIT edge / held Shift / session reuse PASS");
  using namespace GroovePuterOutput;
  assert(setMode(Track::SynthA, Mode::Midi));
  key('f',true);
  render(bar+bar/12-1);
  assert(engine.currentPhrasePlayTick(0)==415);
  const auto dropped=queue.droppedNoteOnCount();
  for (size_t i=0;i<ScheduledMusicalEventQueue::kCapacity;++i)
    assert(queue.ScheduledMusicalEventQueue::tryPush(MusicalEvent{MusicalEventType::NoteOn,
        MusicalEventSource::PatternPlayer,MusicalEventTarget::SynthB,0,60,100},block,0));
  render(64);
  assert(queue.droppedNoteOnCount()>dropped);
  assert(!engine.answerFor(0)->ready());
  render(bar/4);
  assert(engine.answerFor(0)->ready());
  key(27);
  engine.currentPhraseBuffer(0).events[0].durationSubticks=1;
  key('f',true);
  render(bar+bar/12-1);
  const auto critical=queue.droppedCriticalCount();
  for (size_t i=1;i<ScheduledMusicalEventQueue::kCapacity;++i)
    assert(queue.ScheduledMusicalEventQueue::tryPush(MusicalEvent{MusicalEventType::NoteOn,
        MusicalEventSource::PatternPlayer,MusicalEventTarget::SynthB,0,60,100},block,0));
  render(64);
  assert(queue.droppedCriticalCount()>critical);
  assert(!engine.answerFor(0)->ready() && !engine.answerEnterPermit());
  key('\n');
  assert(engine.currentPhraseBuffer(0).lengthTicks==384);
  key(27);
  engine.currentPhraseBuffer(0)=original;
  restoreLegacyCompatibility(Track::SynthA);
  std::puts("Rejected MIDI-only onset is not heard PASS");
  // A deliberately inaudible beat must not act as an acknowledgement.
  auto& live=engine.currentPhraseBuffer(0);
  for (unsigned i=0;i<live.count;++i) live.events[i].probability=0;
  key('f',true);
  assert(engine.answerFor(0)->count==1);
  render(bar*2);
  snapshot("PROBABILITY 0%","silent.bmp");
  key('\n');
  trace(0,"silent",1,1,0);
  key(27);
  live=original;
  engine.setTrackMuted(0,true);
  key('f',true);
  render(bar+bar/3);
  snapshot("MUTED","muted.bmp");
  key('\n');
  trace(0,"muted",1,1,0);
  key(27);
  engine.setTrackMuted(0,false);
  live.lengthTicks=768;
  live.events[0].probability=0;
  key('f',true);
  render(bar+bar/6);
  trace(0,"first skipped",1,1,0);
  render(bar/6);
  trace(0,"second sounds",1,1,1);
  key(27);
  live.events[3].startTick=384;
  key('f',true);
  assert(!engine.answerFor(0));
  live.events[3].startTick=383;
  live.events[3].durationSubticks=17;
  key('f',true);
  assert(!engine.answerFor(0));
  live=original;
  std::puts("Silence / crossing / occupied PASS");

  // B starts in the middle of A's second pass. Keep A sounding across Enter.
  display.goToPage(WorkflowPages::kSynthB);
  key('n',true);
  Buffer bass{};
  bass.count=1;
  bass.events[0]={0, 16*320, 60, 105, 100, 0, 0, 0};
  assert(SynthSequencerPage::replaceMelodyFor(engine,guard,1,bass));
  live.count=1;
  live.events[0]={0,16*360,42,100,100,0,0,0};
  const auto neighbour=live;
  key(' ');
  render(bar+bar/2);
  const auto tick=engine.currentTick_;
  const auto origin=engine.melodyPhaseOriginTick_[0];
  key('f',true);
  assert(engine.answerFor(1) && !engine.answerFor(1)->temporary);
  assert(engine.currentTick_==tick && engine.currentPhrasePlayTick(1)==191);
  const auto mark=notes.size();
  render(bar/2+64);
  trace(1,"handoff B",1,1,1);
  assert(notes.size()==mark+4);
  const auto kept=*engine.answerFor(1)->choices[0];
  const auto handoff=engine.currentTick_;
  key('\n');
  assert(!engine.answerFor(1) && engine.isPlaying() && engine.currentTick_==handoff);
  assert(engine.currentPhrasePlayTick(1)==384 && engine.melodyPhaseOriginTick_[0]==origin);
  assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(1),kept));
  assert(RuntimePhraseEdit::same(live,neighbour));
  render(bar);
  assert(engine.currentPhrasePlayTick(1)==0);
  assert(notes.size()==mark+8);
  for (auto target : {MusicalEventTarget::SynthA,MusicalEventTarget::SynthB}) {
    unsigned n=0;
    for (size_t j=mark;j<notes.size();++j)
      if (notes[j].event.target==target)
        assert(notes[j].event.type==(n++%2 ? MusicalEventType::NoteOn : MusicalEventType::NoteOff));
    assert(n==4);
  }
  key(' ');
  assert(!engine.isPlaying());
  std::puts("PLAY long B / neighbour A / seam PASS");
  key('z',false,true);
  assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(1),bass));
  key(' ');
  render(bar/2);
  const auto callOrigin=engine.melodyPhaseOriginTick_[1];
  key('f',true);
  render(bar/2+64);
  assert(engine.answerFor(1)->ready());
  const auto beforeCancel=engine.currentTick_;
  key(27);
  assert(engine.isPlaying() && engine.currentTick_==beforeCancel);
  assert(engine.melodyPhaseOriginTick_[1]==callOrigin);
  assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(1),bass));
  assert(engine.patternPlaybackState_[1].topNote()<0);
  assert(engine.patternPlaybackState_[0].topNote()==42);
  key(' ');
  std::puts("PLAY Esc releases B only PASS");
}
