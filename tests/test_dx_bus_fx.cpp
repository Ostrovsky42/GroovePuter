#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>

// Exercise the private delay-tap conversion without exposing it to the UI.
#include "src/dsp/drum_reverb.cpp"
#include "src/dsp/one_knob_compressor.h"
#include "src/dsp/tube_distortion.h"

static void checkTap(float input) {
  const float bounded = std::clamp(input, -1.0f, 1.0f);
  assert(floatToInt16(input) == std::lrintf(bounded * 32767.0f));
}

// An impulse reaches the earliest comb after the predelay. Disabling the
// return must freeze all seven delay cursors, even across multiple wraps.
static void checkDrumReverb() {
  DrumReverb paused, continuous;
  for (auto* reverb : {&paused, &continuous}) {
    reverb->setSampleRate(22050.f);
    reverb->setDecay(0.73f);
    reverb->setMix(0.6f);
  }
  for (int i = 0; i < 4096; ++i) {
    if (i == 490 || i == 1240) {
      paused.setMix(0.f);
      for (int j = 0; j < 139; ++j) assert(paused.process(-0.2f) == -0.2f);
      paused.setMix(0.6f);
    }
    const float input = i == 0 ? -0.75f : 0.f;
    const float sample = paused.process(input);
    assert(sample == continuous.process(input));
    if (i > 0 && i < 176 + 326) assert(sample == 0.f);
    if (i == 176 + 326) assert(sample != 0.f);
  }
  paused.reset();
  for (int i = 0; i < 1024; ++i) assert(paused.process(0.f) == 0.f);
}

int main() {
  // Check both signs, the half-way cases and their immediate neighbours.
  // A multiply fused with the rounding bias would change some of these.
  for (int i = -32767; i < 32767; ++i) {
    const float x = (i + 0.5f) / 32767.0f;
    checkTap(std::nextafter(x, -1.0f));
    checkTap(x);
    checkTap(std::nextafter(x, 1.0f));
  }
  for (float x : {-2.f, -1.f, -0.f, 0.f, 1.f, 2.f}) checkTap(x);
  checkDrumReverb();

  // Changing the control during a release must update all coefficients
  // without disturbing the compressor's envelope.
  OneKnobCompressor compressor;
  compressor.setEnabled(true);
  float envelope = 0.f;
  for (float amount : {0.f, 1.f, 0.25f, 0.5f, 0.f}) {
    compressor.setAmount(amount);
    for (float input : {0.f, 0.125f, -1.f, 0.625f, 0.f, -0.5f}) {
      const float driven = input * (1.f + amount * 2.f);
      const float level = std::fabs(driven);
      envelope += (level - envelope) * (level > envelope ? 0.25f : 0.02f);
      const float threshold = 0.45f - 0.40f * amount;
      const float ratio = 1.f + amount * 19.f;
      float gain = 1.f;
      if (envelope > threshold) {
        const float compressed = threshold + (envelope - threshold) / ratio;
        gain = compressed / (envelope + 0.000001f);
      }
      assert(compressor.process(input) == driven * gain * (1.f + amount));
    }
  }

  TubeDistortion distortion;
  distortion.setEnabled(true);
  for (float mix : {0.f, 0.5f, 1.f}) {
    distortion.setMix(mix);
    for (float zero : {-0.f, 0.f}) {
      const float output = distortion.process(zero);
      assert(output == 0.f && std::signbit(output) == std::signbit(zero));
    }
  }
  std::puts("DX bus FX: PASS");
}
