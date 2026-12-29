#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include "src/dsp/filter.h"
#include "src/dsp/output_dither.h"

static float saturate(float x) {
  return x / (1.0f + std::fabs(x));
}

// Reference the original four sequential stages, including the freshly
// updated previous stage. Exercise reset and rate changes with hot state.
static void checkDiode() {
  DiodeFilter filter(22050);
  float state[4]{};
  for (float rate : {22050.f, 44100.f, 16000.f}) {
    filter.setSampleRate(rate);
    for (int n = 0; n < 12000; ++n) {
      if (n == 4000) {
        filter.reset();
        for (float& value : state) value = 0;
      }
      const float input = static_cast<float>(n % 127 - 63) / 48.0f;
      const float cutoff = 50.0f + float(n * 71 % 11000);
      const float resonance = float(n % 96) * 0.01f;
      const float f = std::fmin(0.95f, 2.0f * cutoff / rate);
      float prev = input - (resonance * 17.0f) * state[3];
      for (float& stage : state) {
        stage += f * (saturate(prev) - saturate(stage));
        prev = stage;
      }
      const float actual = filter.process(input, cutoff, resonance);
      assert(std::memcmp(&actual, &state[3], sizeof(actual)) == 0);
    }
  }
}

int main() {
  checkDiode();
  // Both low halves of the generator depend only on the initial low 16 bits.
  for (uint32_t i = 0; i <= 65535; ++i) {
    uint32_t seed = i;
    const uint32_t first = i * 1664525u + 1013904223u;
    const uint32_t second = first * 1664525u + 1013904223u;
    const float r1 = (first & 65535u) * (1.0f / 65536.0f);
    const float r2 = (second & 65535u) * (1.0f / 65536.0f);
    assert(outputDither(seed) == (r1 - r2) * (1.0f / 32768.0f));
    assert(seed == second);
  }
}
