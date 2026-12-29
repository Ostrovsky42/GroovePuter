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
  checkTransientHistory();
  std::puts("drum render coefficients: PASS");
}
