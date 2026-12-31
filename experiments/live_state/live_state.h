#pragma once
#include "src/input/live_parameter.h"
#include "src/performance/live_control_mix.h"
#include "src/state/melody_store.h"
#include "src/ui/project_mute_keys.h"

// Host control thread only. One caller owns LIVE launch and FX service.
// The existing audio renderer is linked unmodified.
namespace LiveExperiment {
using Mix = GroovePuterPerformance::LiveControlMix;
using Bytes = std::vector<uint8_t>;
struct Panel {
  uint8_t levels[3]{};         // A, B, drums
  uint8_t tb[2][6]{};         // four continuous controls, oscillator, filter
  FxBank::Patch fx{};
};

class States {
  static constexpr uint16_t perc = GroovePuterUi::projectTrackMask(GroovePuterUi::kPerc1Track);
  static constexpr int steps = 12;
  Panel panels[Mix::kGroupCount]{};
  Panel from{};
  uint32_t serial{}, stops{}, revision{GroovePuterState::sceneRevisionSnapshot().currentRevision};
  int row{}, slot{-1}, left{};

  bool supported(MiniAcid& e) const {
    return revision==GroovePuterState::sceneRevisionSnapshot().currentRevision &&
           e.currentSynthEngineName(0)=="TB303" && e.currentSynthEngineName(1)=="TB303";
  }
  static Panel capture(MiniAcid& e) {
    Panel p;
    for(int i=0;i<3;++i) p.levels[i]=LiveLearn::readBank(e,0,9+i);
    for(int v=0;v<2;++v) {
      for(int k=0;k<4;++k) p.tb[v][k]=LiveLearn::readParameter(e,v,k);
      for(int k=4;k<6;++k) p.tb[v][k]=e.parameter303(TB303ParamId(k),v).optionIndex();
    }
    p.fx=LiveLearn::captureSpace(e);
    return p;
  }
  void abandon(MiniAcid& e) {
    if(serial && e.liveLaunchSerial()==serial) e.cancelLiveLaunch();
    if(left && FxBank::ramp.left==left) FxBank::ramp.left=0;
    serial=left=0;
    slot=-1;
  }

 public:
  Mix mix; // The sole owner of the four masks, partial PERC 1 and solo.
  void solo(MiniAcid& e,uint16_t digits) {
    mix.setSolo(GroovePuterUi::projectSoloMask(digits));
    e.setLiveControlActiveMask(mix.effective());
  }
  bool store(MiniAcid& e,unsigned group) {
    if(slot!=-1 || FxBank::ramp.left || !supported(e) || !mix.save(group)) return false;
    panels[group]=capture(e);
    return true;
  }
  bool launch(MiniAcid& e,unsigned group,int target,SongLive::LaunchWhen when) {
    using namespace SongLive;
    if(slot!=-1 || !mix.has(group) || !supported(e) || FxBank::ramp.left ||
       !e.isPlaying() || !e.songModeEnabled() || e.liveQueuedRow()>=0 ||
       (when!=LaunchWhen::Beat && when!=LaunchWhen::Bar)) return false;
    // A single-row window is explicit in this experiment, never a hidden
    // launch just to obtain a clock. No private tick counter or second queue.
    if(e.requestLiveLaunch(target,target,1,when)!=Result::Queued) return false;
    row=target;
    slot=group;
    serial=e.liveLaunchSerial();
    stops=e.transportStopCount();
    return true;
  }
  bool service(MiniAcid& e) {
    if(slot<0) return false;
    if(!e.isPlaying() || !supported(e) || stops!=e.transportStopCount() ||
       FxBank::ramp.left!=left) {
      abandon(e);
      return false;
    }
    const Panel& to=panels[slot];
    if(serial) {
      if(e.liveLaunchSerial()==serial) return false;
      if(e.liveLaunchResult()!=SongLive::Result::Started || e.currentSongPosition()!=row) {
        abandon(e);
        return false;
      }
      serial=0;
      from=capture(e);
      mix.recall(slot);
      e.setLiveControlActiveMask(mix.effective());
      for(int v=0;v<2;v++)
        for(int k=4;k<6;k++) e.set303Parameter(TB303ParamId(k),to.tb[v][k],v);
      left=steps;
      FxBank::ramp={to.fx,steps};
    }
    auto interpolate=[this](int start,int end) {
      return (start*(left-1)+end*(steps+1-left)+steps/2)/steps;
    };
    for(int i=0;i<3;i++)
      LiveLearn::writeBank(e,0,9+i,interpolate(from.levels[i],to.levels[i]));
    for(int v=0;v<2;v++)
      for(int k=0;k<4;k++)
        e.set303ParameterNormalized(TB303ParamId(k),interpolate(from.tb[v][k],to.tb[v][k])/127.f,v);
    LiveLearn::serviceSpace(e,nullptr);
    if(--left==0) {
      // Bypass freezes the line. Drop stale echoes only after wet reached
      // zero. Measure this linear clear separately from the renderer.
      for(int v=0;v<2;v++)
        if((from.fx.flags & ~to.fx.flags) & (1<<v)) e.tempoDelay(v).reset();
      slot=-1;
    }
    return true;
  }

  // Host sidecar. No raw object layout, DSP buffers or temporary overlays.
  Bytes encode(uint32_t project) const {
    Bytes out{'L','V','S',1};
    MelodyStore::put32(out,project);
    Mix copy=mix;
    for(unsigned i=0;i<Mix::kGroupCount;i++) {
      out.push_back(copy.has(i));
      if(!copy.recall(i)) continue;
      const auto mask=copy.base();
      MelodyStore::put16(out,mask);
      copy.toggle(perc);
      MelodyStore::put16(out,copy.base() & perc); // unmute result, incl. legacy partial
      const auto& p=panels[i];
      for(auto x:p.levels) out.push_back(x);
      for(auto& voice:p.tb) for(auto x:voice) out.push_back(x);
      for(auto x:p.fx.v) out.push_back(x);
      out.push_back(p.fx.flags);
    }
    MelodyStore::put32(out,MelodyStore::crc32(out.data(),out.size()));
    return out;
  }

  bool load(uint32_t project,const Bytes& bytes) {
    if(slot!=-1 || bytes.size()<16 || bytes.size()>120) return false;
    const size_t end=bytes.size()-4;
    auto* b=bytes.data();
    if(std::memcmp(b,"LVS\1",4) || MelodyStore::read32(b+4)!=project ||
       MelodyStore::crc32(b,end)!=MelodyStore::read32(b+end)) return false;
    States candidate;
    size_t n=8;
    for(unsigned i=0;i<Mix::kGroupCount;i++) {
      if(n>=end || b[n]>1) return false;
      if(!b[n++]) continue;
      if(end-n<26) return false;
      const auto active=MelodyStore::read16(b+n);
      const auto restore=MelodyStore::read16(b+n+2);
      n+=4;
      if((active & ~Mix::kAll) || (restore & ~perc) || bool(active&perc)==bool(restore))
        return false;
      candidate.mix.open(active|restore);
      if(restore) candidate.mix.toggle(perc);
      candidate.mix.save(i);
      Panel& p=candidate.panels[i];
      for(auto& x:p.levels) if((x=b[n++])>127) return false;
      for(auto& voice:p.tb) {
        for(auto& x:voice) if((x=b[n++])>127) return false;
        if(voice[4]>4 || voice[5]>6) return false;
      }
      for(auto& x:p.fx.v) if((x=b[n++])>127) return false;
      if((p.fx.flags=b[n++])>7) return false;
    }
    if(n!=end) return false;
    candidate.mix.open(mix.base());
    *this=candidate;
    return true;
  }
};
} // namespace LiveExperiment
