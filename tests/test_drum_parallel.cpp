#include <cassert>
#include <cstdio>
#include <cstdlib>
#include "src/audio/drum_worker.h"
#include "src/dsp/miniacid_engine.h"
#include "src/input/musical_event_queue.h"

SerialMock Serial;
SDMock SD;

// Run each mode in a fresh process. Some vintage kits have function-static
// noise history. Two engines in one process are not independent references.
int main(int argc, char** argv) {
  assert(argc == 2);
  DrumWorker worker;
  MiniAcid e(kSampleRate, nullptr);
  e.init();
  assert(e.renderMode() == RenderMode::Serial);
  assert(!e.setRenderMode(RenderMode::Dual));
  assert(worker.begin());
  e.attachDrumWorker(worker);
  const auto mode = static_cast<RenderMode>(std::atoi(argv[1]));
  assert(e.setRenderMode(mode));
  e.setSongMode(false);
  e.setBpm(97);
  auto& s=e.sceneManager().currentScene();
  auto& kit=s.drumBanks[0].patterns[0];
  kit=DrumPatternSet{};
  for (int i=0;i<16;++i) {
    for (int v=0;v<8;++v) {
      auto& hit=kit.voices[v].steps[i];
      hit.hit = i%3 != 2 || v==2;
      hit.accent = (v+i)%2;
      hit.velocity = 76 + (i+v)%36;
      hit.fx = v%3==0 ? DRUM_FX_ROLL : (v%3==1 ? DRUM_FX_RETRIG : DRUM_FX_FLAM);
      hit.fxParam = 3+i%6;
    }
    s.synthABanks[0].patterns[0].steps[i].note=48+i;
    s.synthBBanks[0].patterns[0].steps[i].note=56-i;
    s.dx.patterns[0].steps[i]=DxStep{61,92,21};
  }
  s.feel.swingPct = 63;
  e.setDrumPatternIndex(0);
  for (int v=0;v<2;++v) {
    e.set303PatternIndex(v,0);
    assert(e.refreshPatternRuntimeEvents(v,0,0));
  }
  e.setDxLocalEnabled(true);
  e.updateDrumReverbMix(.6f);
  e.updateDrumCompression(.65f);
  MusicalEventQueue q;
  q.setPhaseReader([](void* p) {return static_cast<MiniAcid*>(p)->transportPhaseSteps();},&e);
  e.setPatternEventQueue(&q);
  e.start();
  assert(!e.setRenderMode(mode==RenderMode::Dual ? RenderMode::Serial : RenderMode::Dual));
  assert(e.renderMode()==mode);
  std::FILE* pcm=std::fopen("render.pcm","wb");
  std::FILE* midi=std::fopen("midi.log","w");
  assert(pcm && midi);
  unsigned sent=0, on=0, clocks=0, starts=0, stops=0;
  const size_t lengths[]={1,15,16,17,31,127,129,159,160,161,511,512,513,512,512};
  const char* kits[]={"808","909","606","CR78","KPR77","SP12"};
  for (int j=0;j<900;++j) {
    if (j%150==0) e.setDrumEngine(kits[j/150]);
    if (j==78 || j==622) e.setTrackMuted(2, true);
    if (j==94 || j==798) e.setTrackMuted(2, false);
    if (j==560 || j==808) e.setTrackMuted(9, j==560);
    if (j==205) e.setBpm(173);
    if (j==405) e.setBpm(61);
    if (j==765) e.setBpm(97);
    if (j==460) e.stop();
    if (j==493) e.start();
    const auto n=lengths[j % (sizeof lengths / sizeof lengths[0])];
    int16_t samples[515]={};
    samples[0]=samples[n+1]=3131;
    q.beginMidiRenderBlock(j+1,n,e.transportPhaseSteps(),e.bpm(),kSampleRate,e.isPlaying());
    e.generateAudioBuffer(samples+1,n);
    q.endMidiRenderBlock();
    assert(samples[0]==3131 && samples[n+1]==3131);
    std::fwrite(samples+1,sizeof(int16_t),n,pcm);
    if (n < DrumSpan::kMinJob || (j >= 460 && j < 493)) {
      assert(!e.perfStats.renderParts[DspTiming::ParallelFrames]);
    }
    sent+=e.perfStats.renderParts[DspTiming::ParallelFrames];
    assert(e.perfStats.renderParts[DspTiming::ParallelFrames]<=n);
    std::fprintf(midi,"%d %u\n",j,unsigned(q.takePendingAllNotesOffMask()));
    ScheduledMidiTransportEvent t;
    while(q.transportQueue().tryPop(t)) {
      if (t.type == MidiTransportEventType::Clock) {
        assert(j < 460 || j >= 493);
        ++clocks;
      } else if (t.type == MidiTransportEventType::Start) {
        assert(j == (starts == 0 ? 0 : 493));
        ++starts;
      } else {
        assert(t.type == MidiTransportEventType::Stop && j == 460);
        ++stops;
      }
      std::fprintf(midi,"T %u %u %u\n",t.blockSequence,t.frameOffset,unsigned(t.type));
    }
    ScheduledMusicalEvent m;
    while(q.tryPop(m)) {
      const auto& ev=m.event;
      on+=ev.type==MusicalEventType::NoteOn;
      std::fprintf(midi,"N %u %u %d %d %d %d\n",m.blockSequence,m.frameOffset,int(ev.target),int(ev.type),ev.note,ev.velocity);
    }
  }
  std::fclose(pcm);
  std::fclose(midi);
  assert(starts==2 && stops==1);
  assert(on>100 && clocks>200 && !q.droppedCount());
  assert(mode==RenderMode::Dual ? sent>150000 : sent==0);
  std::printf("parallel=%u attacks=%u clocks=%u\n",sent,on,clocks);
}
