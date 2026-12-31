#include "src/input/live_parameter.h"
#include "src/performance/live_control_mix.h"
#include <cassert>
#include <cstdio>

SerialMock Serial;
SDMock SD;

static bool measuring;
static unsigned allocated;
extern "C" {
#define WRAP(symbol, args, vals) \
  void* __real_##symbol args; \
  void* __wrap_##symbol args { if(measuring) ++allocated; return __real_##symbol vals; }
WRAP(_Znwm, (size_t n), (n))
WRAP(_Znam, (size_t n), (n))
WRAP(malloc, (size_t n), (n))
WRAP(calloc, (size_t n, size_t m), (n,m))
WRAP(realloc, (void* p, size_t n), (p,n))
#undef WRAP
}

static int baseline() {
  MiniAcid e(SAMPLE_RATE,nullptr);
  e.init();
  GroovePuterPerformance::LiveControlMix mix;
  mix.open(0x405);
  LiveLearn::writeBank(e,0,9,100);
  assert(mix.save(0));
  mix.open(0x001);
  LiveLearn::writeBank(e,0,9,20);
  assert(mix.recall(0));
  e.setLiveControlActiveMask(mix.effective());
  assert(e.liveControlActiveMask()==0x405);
  if (LiveLearn::readBank(e,0,9)!=100) {
    std::fprintf(stderr,"RED: group restored mask only, expected A=100, actual=%d\n",
                 LiveLearn::readBank(e,0,9));
    return 1;
  }
  return 0;
}

#include "live_state.h"
#include <chrono>
#include <fstream>
#include <algorithm>

using namespace LiveExperiment;
using SongLive::LaunchWhen;
constexpr uint32_t project=0xabcd0311;
using Clock=std::chrono::steady_clock;

static void setPanel(MiniAcid& e, int value, int oscillator, bool delay) {
  for (int v=0;v<2;v++) {
    e.set303DelayEnabled(v,delay);
    e.tempoDelay(v).setBeats(.125f);
    for(int p=0;p<4;p++)
      e.set303ParameterNormalized(TB303ParamId(p),(value+v+p)/127.f,v);
    e.set303Parameter(TB303ParamId::Oscillator,oscillator+v,v);
    e.set303Parameter(TB303ParamId::FilterType,oscillator+1+v,v);
    LiveLearn::writeBank(e,v,12,value+v);
    LiveLearn::writeBank(e,v,13,value+5+v);
  }
  for(int p=9;p<=11;p++) LiveLearn::writeBank(e,0,p,value+p-9);
  LiveLearn::writeBank(e,0,14,value+1);
  e.sceneManager().currentScene().feel.driveEnabled=delay;
  LiveLearn::writeBank(e,0,15,value);
}

static void checkPanel(MiniAcid& e,int value, int oscillator,bool enabled){
  for(int v=0;v<2;v++) {
    assert(e.is303DelayEnabled(v)==enabled);
    assert(e.parameter303(TB303ParamId::Oscillator,v).optionIndex()==oscillator+v);
    assert(e.parameter303(TB303ParamId::FilterType,v).optionIndex()==oscillator+1+v);
    assert(LiveLearn::readBank(e,v,12)==value+v);
    assert(LiveLearn::readBank(e,v,13)==value+5+v);
    for(int p=0;p<4;p++) assert(LiveLearn::readParameter(e,v,p)==value+v+p);
  }
  for(int p=9;p<=11;p++) assert(LiveLearn::readBank(e,0,p)==value+p-9);
  assert(LiveLearn::readBank(e,0,14)==value+1);
  assert(e.sceneManager().currentScene().feel.driveEnabled==enabled);
  assert(std::abs(LiveLearn::readBank(e,0,15)-value)<=1);
}

static void save(MiniAcid& e) {
  States s;
  s.mix.open(0x445);
  s.mix.toggle(0x140); // Just the first PERC 1 voice was active before mute.
  s.solo(e,4); // never bake a temporary DX solo into A
  setPanel(e,100,2,true);
  assert(s.store(e,0));
  assert(!s.store(e,4));
  s.mix.open(3);
  setPanel(e,40,0,false);
  assert(s.store(e,1));
  s.mix.open(0x7ff);
  setPanel(e,76,1,true);
  assert(s.store(e,3));
  auto data=s.encode(project);
  std::ofstream out("bank.tmp",std::ios::binary);
  out.write(reinterpret_cast<const char*>(data.data()),data.size());
  out.close();
  assert(out && std::rename("bank.tmp","bank.lvs")==0);
  std::printf("SAVE 3 groups sidecar=%zu bytes\n",data.size());
}

static float impulse(TempoDelay& d) {
  float peak=0;
  for(int i=0;i<4500;++i) peak=std::max(peak,std::abs(d.process(0)));
  return peak;
}

static void measure(MiniAcid& e, States& s, bool extended) {
  std::vector<long> dsp, control, clear;
  dsp.reserve(3000);
  control.reserve(1200);
  clear.reserve(100);
  int16_t block[kBlockFrames]{};
  e.setSongPosition(0);
  setPanel(e,20,0,true);
  s.mix.open(1);
  s.solo(e,0);
  e.start();
  e.generateAudioBuffer(block,kBlockFrames);
  using Ns=std::chrono::nanoseconds;
  for(int i=0;i<96;i++) {
    int group=i%2;
    if(extended) assert(s.launch(e,group,group+1,LaunchWhen::Beat));
    else assert(e.requestLiveLaunch(group+1,group+1,1,LaunchWhen::Beat)==SongLive::Result::Queued);
    int steps=0;
    while(steps<12) {
      assert(dsp.size()<3000);
      measuring=true;
      auto t0=Clock::now();
      e.generateAudioBuffer(block,kBlockFrames);
      auto t1=Clock::now();
      bool changed=false;
      if(extended) changed=s.service(e);
      else if(e.liveLaunchResult()==SongLive::Result::Started && steps==0) {
        assert(s.mix.recall(group));
        e.setLiveControlActiveMask(s.mix.effective());
        changed=true;
      }
      auto t2=Clock::now();
      measuring=false;
      dsp.push_back(std::chrono::duration_cast<Ns>(t1-t0).count());
      if(changed) {
        auto elapsed=std::chrono::duration_cast<Ns>(t2-t1).count();
        control.push_back(elapsed);
        if(steps==11 && group==1) clear.push_back(elapsed);
      }
      if(steps || changed) ++steps;
    }
  }
  e.stop();
  assert(dsp.size()>2500 && control.size()==(extended?1152:96));
  auto stats=[&](const char* which,std::vector<long>& values) {
    std::sort(values.begin(),values.end());
    std::printf("COST %s %s n=%zu ns p50=%ld p99=%ld max=%ld\n",
      extended?"states":"masks",which,values.size(),values[values.size()/2],
      values[(values.size()*99-1)/100],values.back());
  };
  stats("audio512",dsp);
  stats("apply",control);
  if(extended) stats("bypass",clear);
}

static void run(MiniAcid& e) {
  States s;
  std::ifstream input("bank.lvs",std::ios::binary);
  std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input),{}};
  assert(s.load(project,bytes));
  assert(!s.mix.solo() && !s.mix.has(2));
  assert(!s.load(project+1,bytes));
  for(size_t n=0;n<bytes.size();++n) {
    auto damaged=bytes;
    damaged[n]^=1;
    assert(!s.load(project,damaged));
    damaged.resize(n);
    assert(!s.load(project,damaged));
  }
  for(auto index : {3, 8, 10, 13, 20, 34}) {
    // Valid checksum but invalid version, marker, masks, oscillator or FX flags.
    auto malformed=bytes;
    malformed[index]=255;
    malformed.resize(bytes.size()-4);
    MelodyStore::put32(malformed,MelodyStore::crc32(malformed.data(),malformed.size()));
    assert(!s.load(project,malformed));
  }
  assert(s.encode(project)==bytes);
  std::puts("PASS cold load, wrong project, corruption, truncation, atomic rejection");

  e.setSongLength(3);
  for(int row=0;row<3;++row)
    for(auto track:{SongTrack::SynthA,SongTrack::SynthB,SongTrack::Drums})
      e.setSongPattern(row,track,0);
  e.setSongMode(true);
  e.setSongPosition(0);
  e.setBpm(97);
  setPanel(e,20,0,true);
  auto& d=e.tempoDelay(0);
  d.reset();
  d.setBpm(97);
  d.process(1);
  e.set303DelayEnabled(0,false);
  assert(impulse(d)==0);
  e.set303DelayEnabled(0,true);
  const auto frozen=impulse(d);
  assert(frozen>.05f);
  d.reset();
  const auto originalMask=e.liveControlActiveMask();
  const auto master=e.mainVolume();
  s.mix.open(1);
  s.solo(e,0);
  e.start();
  int16_t pcm[128]{};
  auto render=[&]{
    measuring=true;
    e.generateAudioBuffer(pcm,128);
    measuring=false;
  };
  render();
  assert(!s.launch(e,2,1,LaunchWhen::Beat)); // empty
  assert(!s.launch(e,0,1,LaunchWhen::Phrase));
  assert(s.launch(e,0,1,LaunchWhen::Beat));
  assert(!s.launch(e,1,2,LaunchWhen::Bar));
  assert(!s.store(e,0));
  assert(!s.load(project,bytes));

  auto until=[&](uint32_t due, int before,int after) {
    for(int i=0;i<1000 && e.transportElapsedTicks()<due;i++) {
      assert(e.currentSongPosition()==before);
      assert(!s.service(e));
      render();
    }
    assert(e.transportElapsedTicks()==due);
    assert(e.currentSongPosition()==after && e.liveLaunchResult()==SongLive::Result::Started);
    std::printf("PASS boundary row=%d tick=%u\n",after,due);
  };
  until(96,0,1);
  assert(e.liveControlActiveMask()==1);
  checkPanel(e,20,0,true);
  // A live impulse must survive the enabled -> enabled transition.
  d.reset(); d.process(1);
  int last=20;
  for(int i=0;i<12;++i) {
    assert(s.service(e));
    assert(e.liveControlActiveMask()==0x405);
    int now=LiveLearn::readBank(e,0,9);
    assert(now>last && now-last<=7);
    last=now;
    if(i==5) {
      assert(now==60 && LiveLearn::readParameter(e,0,0)==60);
      assert(LiveLearn::readBank(e,0,12)>50 && LiveLearn::readBank(e,0,12)<70);
    }
    render();
  }
  assert(!s.service(e));
  checkPanel(e,100,2,true);
  // Verify the delayed impulse through the actual output, independent of other lanes.
  s.solo(e,1);
  const float gain=e.getTrackVolume(VoiceId::SynthA);
  e.setTrackVolume(VoiceId::SynthA,0);
  int peak=0, peakFrame=0;
  for(int j=0;j<20;j++) {
    render();
    for(int k=0;k<128;k++) if(std::abs(int(pcm[k]))>peak) {
      peak=std::abs(int(pcm[k]));
      peakFrame=(j+12)*128+k+1;
    }
  }
  assert(peak>500 && peakFrame>=1704 && peakFrame<=1710);
  std::printf("PASS enabled delay PCM peak=%d at frame=%d\n",peak,peakFrame);
  e.setTrackVolume(VoiceId::SynthA,gain);
  s.solo(e,0);
  s.mix.toggle(0x140);
  assert(s.mix.base()==0x445);
  s.mix.toggle(0x140);

  s.solo(e,5); // A + DX held over recall
  assert(e.liveControlActiveMask()==0x401);
  assert(s.launch(e,1,2,LaunchWhen::Bar));
  until(384,1,2);
  d.reset(); d.process(1);
  for(int i=0;i<12;i++){
    assert(s.service(e));
    assert(e.liveControlActiveMask()==0x401);
    if(i==10) assert(d.isEnabled() && d.mixValue()==0);
    render();
  }
  checkPanel(e,40,0,false);
  s.solo(e,0);
  assert(e.liveControlActiveMask()==3);
  assert(s.launch(e,0,1,LaunchWhen::Beat));
  until(480,2,1);
  float ghost=0;
  for(int i=0;i<12;i++) {
    assert(s.service(e));
    for(int j=0;j<128;j++) ghost=std::max(ghost,std::abs(d.process(0)));
  }
  ghost=std::max(ghost,impulse(d));
  assert(ghost==0);
  assert(e.liveControlActiveMask()==0x405);
  checkPanel(e,100,2,true);
  assert(e.mainVolume()==master && e.bpm()==97 && s.encode(project)==bytes);
  std::printf("PASS solo, release, PERC1, A -> S -> A, bypass plain=%.6f protected=%.6f\n",frozen,ghost);
  assert(s.launch(e,3,2,LaunchWhen::Beat));
  until(576,1,2);
  for(int i=0;i<12;i++) { assert(s.service(e)); render(); }
  checkPanel(e,76,1,true);
  assert(e.liveControlActiveMask()==0x7ff);
  assert(s.launch(e,0,1,LaunchWhen::Beat));
  e.stop();e.start();render();
  assert(!s.service(e));
  checkPanel(e,76,1,true);
  assert(s.launch(e,3,2,LaunchWhen::Beat));
  GroovePuterState::markSceneLoadSucceeded();
  assert(!s.service(e));
  assert(e.liveQueuedRow()<0);
  assert(!s.launch(e,3,2,LaunchWhen::Beat));
  assert(!s.store(e,0));
  assert(s.load(project,bytes));
  e.stop();
  e.clearLiveControlActiveMask();
  assert(e.liveControlActiveMask()==originalMask);
  std::printf("CONFIG sample_rate=%d frames=%u bpm=%.0f\n",SAMPLE_RATE,kBlockFrames,e.bpm());
  std::printf("SIZE host masks=%zu states=%zu delta=%zu sidecar3=%zu\n",
      sizeof(Mix),sizeof(States),sizeof(States)-sizeof(Mix),bytes.size());
  measure(e,s,false);
  measure(e,s,true);
  e.setSynthEngine(1,"WAVEMORPH");
  assert(!s.store(e,1));
  assert(s.encode(project)==bytes);
  std::printf("PASS stop/restart, stale scene, unsupported voice, callback allocation calls=%u\n",allocated);
  assert(!allocated);
}

int main(int argc, char** argv) {
  if(argc==2 && std::string(argv[1])=="--red") return baseline();
  MiniAcid e(SAMPLE_RATE,nullptr);
  e.init();
  if(argc==2 && std::string(argv[1])=="--save") save(e);
  else run(e);
}
