#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>

#include "src/dsp/audio_wavetables.h"
#include "src/dsp/mini_drumvoices.h"
#include "src/dsp/transient_shaper.h"

namespace {
// Compare a ringing oscillator against its original per-sample calculations.
// A sample-rate change must refresh both the decay and the pitch increment.
template<class Voice>
void checkHighTom(float hz, float decayMs) {
  // Reused storage must not determine the first tom phase (KPR-77 in dx.7).
  alignas(Voice) unsigned char storage[sizeof(Voice)];
  std::memset(storage, 0x3e, sizeof(storage));
  Voice& voice = *new (storage) Voice(22050.0f);
  voice.triggerHighTom(false, 127);
  float phase = 0.0f;
  float env = 1.0f;
  for (float sr : {22050.0f, 16000.0f, 0.0f}) {
    if (sr != 22050.0f) voice.setSampleRate(sr);
    const float rate = sr > 0.0f ? sr : 44100.0f;
    for (int i = 0; i < 512; ++i) {
      env *= std::exp(-1.0f / (decayMs * 0.001f * rate));
      phase += hz / rate;
      if (phase >= 1.0f) phase -= 1.0f;
      const auto index = static_cast<uint32_t>(phase * 4294967296.0f);
      assert(voice.processHighTom() == Wavetable::lookupSine(index) * env);
    }
  }
  voice.~Voice();
}

// Retriggering a clap restarts the bursts and filters. Both kits consume
// the same noise sequence regardless of accent, so a reused filter must
// match one recomputed after a sample-rate change.
template<class Voice>
void checkClapRetrigger() {
  Voice cached(22050.0f), rebuilt(22050.0f);
  for (bool accent : {false, true, true, false}) {
    cached.triggerClap(accent, 107);
    rebuilt.setSampleRate(44100.0f);
    rebuilt.setSampleRate(22050.0f);
    rebuilt.triggerClap(accent, 107);
    bool firstBurst = false;
    for (int i = 0; i < 1024; ++i) {
      const float sample = cached.processClap();
      assert(sample == rebuilt.processClap());
      if (i < 16 && sample != 0.0f) firstBurst = true;
    }
    assert(firstBurst);
  }
}

// Accent changes must not leak filter history across hits. Both voices
// advance their shared noise state equally before the common retrigger.
void check808ClapAccent() {
  TR808DrumSynthVoice switched(22050.f), steady(22050.f);
  for (bool accent : {true, false, true}) {
    switched.triggerClap(!accent, 102);
    steady.triggerClap(accent, 102);
    for (int i = 0; i < 700; ++i) {
      switched.processClap();
      steady.processClap();
    }
    switched.triggerClap(accent, 111);
    steady.triggerClap(accent, 111);
    switched.triggerKick(accent, 99);
    steady.triggerKick(accent, 99);
    for (int i = 0; i < 2048; ++i) {
      if (i == 250) {
        switched.setSampleRate(32000.f);
        steady.setSampleRate(32000.f);
      }
      assert(switched.processKick() == steady.processKick());
      assert(switched.processClap() == steady.processClap());
    }
  }
}

void checkTransientHistory() {
  TransientShaper neutral, active;
  active.setAttackAmount(0.5f);
  active.setSustainAmount(-0.5f);
  // Both followers must keep tracking the signal while the knobs are neutral.
  for (int i = 0; i < 512; ++i) {
    const float input = i % 2 ? -0.2f : 0.2f;
    assert(neutral.process(input) == input);
    active.process(input);
  }
  neutral.setAttackAmount(0.5f);
  neutral.setSustainAmount(-0.5f);
  for (int i = 0; i < 512; ++i) {
    assert(neutral.process(0.03f) == active.process(0.03f));
  }
}
}  // namespace

int main() {
  checkHighTom<CR78DrumSynthVoice>(220.0f, 120.0f);
  checkHighTom<KPR77DrumSynthVoice>(150.0f, 150.0f);
  checkClapRetrigger<TR808DrumSynthVoice>();
  checkClapRetrigger<TR909DrumSynthVoice>();
  check808ClapAccent();
  checkTransientHistory();
  std::puts("drum render coefficients: PASS");
}
