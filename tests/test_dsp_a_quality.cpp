#include <cassert>
#include <cmath>
#include <cstring>
#include <cstdio>
#include "src/dsp/mini_tb303.h"
#include "src/dsp/ay_synth_voice.h"
#include "src/dsp/wave_morph_synth_voice.h"
#include "src/dsp/sound_quality_presets.h"
#include "src/dsp/swappable_synth_voice.h"

constexpr int sr = 22050;
// Keep the original, uncached coefficient path as a sample-by-sample oracle.
void filterCoefficientChanges() {
  ChamberlinFilter filter(sr);
  float lp = 0.0f, bp = 0.0f;
  for (float rate : {22050.0f, 44100.0f, 16000.0f}) {
    filter.setSampleRate(rate);
    for (float resonance : {0.0f, .65f, 1.2f, .95f, -.1f, .45f, NAN}) {
      for (float cutoff : {400.f, 400.f, 3000.f, 50000.f, -1.f, NAN, 800.f}) {
        const float input = .25f;
        const float hz = std::fmin(std::fmax(cutoff, 0.f), rate * .45f);
        const float res = std::fmin(std::fmax(resonance, 0.f), .95f);
        const float x = 3.14159265358979323846f * hz / rate;
        const float x2 = x * x;
        const float g = x * (105.f - 10.f * x2) / (105.f - 45.f * x2 + x2 * x2);
        const float damping = 1.f / (1.f + res * 4.f);
        const float norm = 1.f / (1.f + g * (g + damping));
        const float band = (bp + g * (input - lp)) * norm;
        const float low = lp + g * band;
        bp = 2.f * band - bp;
        lp = 2.f * low - lp;
        assert(filter.process(input, cutoff, resonance) == low);
      }
    }
  }
}

void stableFilter() {
  filterCoefficientChanges();
  for(float cutoff : {80.0f, 800.0f, 2500.0f, 6500.0f, 8000.0f}) {
    for(float resonance : {0.0f, .4f, .85f}) {
      ChamberlinFilter filter(sr);
      double lateEnergy = 0;
      float peak = 0;
      for(int i=0;i<sr;++i) {
        const float out=filter.process(i==0 ? 1.0f:0.0f,cutoff,resonance);
        assert(std::isfinite(out));
        peak=std::fmax(peak,std::fabs(out));
        if(i>=sr/2) lateEnergy+=out*out;
      }
      const double lateRms=std::sqrt(lateEnergy/(sr-sr/2));
      if(lateRms>=.0001 || peak>=8) std::fprintf(stderr,"filter cutoff=%g resonance=%g lateRms=%g peak=%g\n",cutoff,resonance,lateRms,peak);
      assert(lateRms < .0001 && peak < 8);
    }
  }
}
void automatedFilter() {
  ChamberlinFilter filter(sr);
  double tail=0;
  for(int i=0;i<3*sr;++i) {
    const float cutoff=i<2*sr ? 80.0f+(i%2048)*(7920.0f/2047) : 800.0f;
    const float input=i<2*sr ? .25f*std::sin(i*6.28318530718f*110/sr) : 0;
    const float out=filter.process(input,cutoff,.85f);
    assert(std::isfinite(out) && std::fabs(out)<8);
    if(i>=5*sr/2) tail+=out*out;
  }
  assert(std::sqrt(tail/(sr/2))<.0001);
}

void retriggerTb() {
  TB303Voice continuous(sr), retriggered(sr);
  continuous.startNote(110,false,false,100);retriggered.startNote(110,false,false,100);
  float before=0;
  for(int i=0;i<sr/2;++i) {before=continuous.process();retriggered.process();}
  const float expected=continuous.process();
  retriggered.startNote(110,false,false,100);
  const float actual=retriggered.process();
  std::printf("TB303 retrigger jump=%g continuous=%g\n",std::fabs(actual-before),std::fabs(expected-before));
  assert(std::fabs(actual-expected)<.02f);
  retriggered.release();
  for(int i=0;i<sr;++i) retriggered.process();
  assert(!retriggered.isVoiceActive() && retriggered.process()==0);
}
void retriggerWave() {
  WaveMorphSynthVoice continuous(sr), retriggered(sr);
  for(auto* voice : {&continuous,&retriggered}) {
    voice->setParameterNormalized(0,0);voice->setParameterNormalized(1,0);voice->setParameterNormalized(2,0);
    voice->startNote(110,false,false,127);
  }
  float before=0;
  for(int i=0;i<2*sr+53;++i) {before=continuous.process();retriggered.process();}
  const float expected=continuous.process();
  retriggered.startNote(110,false,false,127);
  const float actual=retriggered.process();
  std::printf("WAVEMORPH retrigger jump=%g continuous=%g\n",std::fabs(actual-before),std::fabs(expected-before));
  assert(std::fabs(actual-expected)<.02f);
  retriggered.release();
  for(int i=0;i<sr;++i) retriggered.process();
  assert(retriggered.process()==0);
}
void explicitPresets() {
  for (int i=0;i<3;++i) {
    TB303Voice tb(sr);
    tb.setParameter(TB303ParamId::MainVolume,.37f);
    assert(SoundQualityPresets::apply(tb,static_cast<SoundQualityPresets::Tb303>(i)));
    assert(tb.parameterValue(TB303ParamId::MainVolume)==.37f);
    assert(tb.parameterCount()==4);
    WaveMorphSynthVoice wave(sr);
    assert(SoundQualityPresets::apply(wave,static_cast<SoundQualityPresets::WaveMorph>(i)));
    assert(wave.parameterCount()==6);
    tb.startNote(110,false,false,100);wave.startNote(110,false,false,100);
    double tbEnergy=0,waveEnergy=0;
    for(int n=0;n<sr;++n) {
      float a=tb.process(),b=wave.process();assert(std::isfinite(a)&&std::isfinite(b));
      tbEnergy+=a*a;waveEnergy+=b*b;
    }
    assert(tbEnergy>1 && waveEnergy>1);
    tb.release();wave.release();
    for(int n=0;n<sr;++n){tb.process();wave.process();}
    assert(tb.process()==0 && wave.process()==0);
  }
  TB303Voice untouched(sr);
  assert(untouched.parameterValue(TB303ParamId::Cutoff)==800);
  assert(untouched.parameterValue(TB303ParamId::Resonance)==0);
  assert(!SoundQualityPresets::apply(untouched,SoundQualityPresets::Tb303::Count));
  assert(untouched.parameterValue(TB303ParamId::Cutoff)==800);
}

// A live edit and the same patch loaded before a sample-rate change must
// produce the exact same samples, including the release tail.
void compareVoiceSamples(IMonoSynthVoice& a, IMonoSynthVoice& b) {
  bool audible = false;
  for (int i = 0; i < 4096; ++i) {
    if (i == 2048) { a.release(); b.release(); }
    const float sample = a.process();
    assert(sample == b.process());
    audible |= sample != 0.0f;
  }
  assert(audible);
}

// Re-select the oscillator before every sample on the reference voice. A
// cached increment must also follow pitch and rate changes between attacks.
void tbPitchChanges() {
  using Id = TB303ParamId;
  TB303Voice live(sr), refreshed(sr);
  for (int osc = 0; osc < 5; ++osc) {
    for (auto* voice : {&live, &refreshed}) {
      voice->reset();
      voice->setSampleRate(sr);
      voice->startNote(220.5f, true, false);
      voice->setParameter(Id::Oscillator, osc);
      voice->setSubOscillator(osc % 2);
    }
    for (int i = 0; i < 8192; ++i) {
      for (auto* voice : {&live, &refreshed}) {
        if (i == 512) voice->startNote(440.25f, false, true);
        if (i == 1024) voice->setSampleRate(16000);
        if (i == 2048) {
          voice->startNote(123.75f, false, false);
          voice->glideFrom(330.25f, 100);
        }
        if (i == 4100) voice->setSampleRate(sr);
        if (i == 4500) voice->adjustParameter(Id::Oscillator, osc == 4 ? -1 : 1);
        if (i == 5000) voice->release();
      }
      refreshed.setParameter(Id::Oscillator, refreshed.oscillatorIndex());
      assert(live.process() == refreshed.process());
      if (i == 512) assert(live.playingFrequency() > 220.5f && live.playingFrequency() < 221.f);
      if (i == 3647) assert(live.playingFrequency() == 123.75f);
    }
  }
}

void voiceParameterChanges() {
  using Id = TB303ParamId;
  TB303Voice edited(sr), loaded(44100);
  edited.applyLoFiPreset(2);
  edited.adjustParameter(Id::Oscillator, 2);
  edited.adjustParameter(Id::FilterType, 1);
  edited.adjustParameter(Id::Resonance, 19);
  edited.adjustParameter(Id::EnvDecay, -7);
  assert(edited.oscillatorIndex() == 2);
  for (auto id : {Id::Cutoff, Id::EnvAmount, Id::EnvDecay, Id::Resonance})
    loaded.setParameter(id, edited.parameterValue(id));
  loaded.setParameterNormalized(Id::Oscillator, .5f);
  loaded.setParameterNormalized(Id::FilterType, 1.f / 6.f);
  loaded.setSampleRate(sr);
  edited.startNote(110, false, false);
  loaded.startNote(110, false, false);
  compareVoiceSamples(edited, loaded);
  edited.reset();
  TB303Voice defaults(sr);
  edited.startNote(220, false, false);
  defaults.startNote(220, false, false);
  compareVoiceSamples(edited, defaults);

  AySynthVoice live(sr);
  for (int shape = 0; shape < 4; ++shape) {
    live.reset();
    live.startNote(331, false, false);
    AySynthVoice patch(44100);
    const float controls[] = {.15f + shape * .2f, .08f + shape * .1f,
                              .9f - shape * .2f, shape / 3.f};
    for (uint8_t p = 0; p < live.parameterCount(); ++p) {
      live.setParameterNormalized(p, controls[p]);
      patch.setParameterNormalized(p, controls[p]);
    }
    patch.setSampleRate(sr);
    patch.startNote(331, false, false);
    compareVoiceSamples(live, patch);
  }
}

void persistedTbControls() {
  SwappableSynthVoice source(sr,SynthEngineType::TB303);
  auto* tb=static_cast<TB303Voice*>(source.activeVoice());assert(tb);
  for(uint8_t i=0;i<4;++i) source.setParameterNormalized(i,.11f*(i+1));
  tb->setParameter(TB303ParamId::Oscillator,3);
  tb->setParameter(TB303ParamId::FilterType,4);
  tb->setParameter(TB303ParamId::MainVolume,.37f);
  const auto state=source.getState();
  assert(state.paramCount==6 && source.parameterCount()==4);
  SwappableSynthVoice restored(sr,SynthEngineType::WAVEMORPH);
  restored.setState(state);
  tb=static_cast<TB303Voice*>(restored.activeVoice());assert(tb);
  assert(tb->oscillatorIndex()==3);
  assert(tb->parameter(TB303ParamId::FilterType).optionIndex()==4);
  assert(tb->parameterValue(TB303ParamId::MainVolume)==.8f); // internal trim is not a saved user control
  for(uint8_t i=0;i<4;++i) assert(restored.getParameterNormalized(i)==state.params[i]);
  // Old four-parameter projects retain the prior default interpretation.
  auto legacy=state;legacy.paramCount=4;
  restored.setState(legacy);tb=static_cast<TB303Voice*>(restored.activeVoice());assert(tb);
  assert(tb->oscillatorIndex()==0 && tb->parameter(TB303ParamId::FilterType).optionIndex()==0);
  assert(tb->parameterValue(TB303ParamId::MainVolume)==.8f);
  for(uint8_t i=0;i<4;++i) assert(restored.getParameterNormalized(i)==legacy.params[i]);
}

int main(int argc,char**argv) {
  if(argc!=2) return 2;
  if(!std::strcmp(argv[1],"filter")) stableFilter();
  else if(!std::strcmp(argv[1],"tb-retrigger")) retriggerTb();
  else if(!std::strcmp(argv[1],"wave-retrigger")) retriggerWave();
  else if(!std::strcmp(argv[1],"presets")) explicitPresets();
  else if(!std::strcmp(argv[1],"automation")) automatedFilter();
  else if(!std::strcmp(argv[1],"state")) { persistedTbControls(); voiceParameterChanges(); tbPitchChanges(); }
  else return 2;
}
