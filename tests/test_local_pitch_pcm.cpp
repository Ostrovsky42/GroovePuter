// Exercise the internal audio path at the ADV sample rate. The test inspects
// floating-point PCM from the actual oscillators, not their target fields.
#define main existing_range_main
#include "test_pattern_range_engine.cpp"
#undef main

namespace {
constexpr double rate = 22050.;
constexpr int count = 4096;
double amplitude(const float *pcm, double hz) {
  double re = 0, im = 0;
  for (int i = 0; i < count; ++i) {
    const double phase = (2 * M_PI / rate) * hz * i;
    const double sample = pcm[i] * (0.5 - 0.5 * cos(2 * M_PI * i / (count - 1)));
    re += sample * cos(phase);
    im -= sample * sin(phase);
  }
  return 4 * std::hypot(re, im) / count;
}

void inspect(SynthEngineType type, int n) {
  SwappableSynthVoice voice(rate, type);
  const int played = MiniAcid::internalVoiceNote(n);
  voice.startNote(hzOf(played), false, false, 110);
  float samples[count];
  for (int i = 0; i < 200; ++i) voice.process();
  for (auto& sample : samples) sample = voice.process();
  const auto requested = hzOf(n);
  double best = 0, peak = 0;
  for (int cents = -40; cents <= 40; ++cents) {
    const double f = requested * exp2(cents / 1200.);
    const double a = amplitude(samples, f);
    if (a > best) { best = a; peak = f; }
  }
  const auto sub = amplitude(samples, requested / 2);
  std::printf("%s %d want %.2f Hz peak %.2f amplitude %.6f octave-below %.6f\n",
              voice.getEngineName(), n, requested, peak, best, sub);
  expect(best > 0.001 && std::isfinite(best), "written fundamental reaches PCM");
  expect(std::abs(peak - requested) < requested * 0.015, "dominant partial within 1.5%");
  if (type == SynthEngineType::TB303) {
    expect(best > sub, "TB303 fundamental stronger than octave below");
    expect(std::abs(peak - requested) < requested * 0.01, "TB303 within 1%");
  }
}
} // namespace

int main() {
  for (auto type : {SynthEngineType::TB303, SynthEngineType::SID, SynthEngineType::AY,
                    SynthEngineType::SH101, SynthEngineType::SN76489, SynthEngineType::WAVEMORPH,
#ifdef GROOVEPUTER_FELUCCA_ANALOG
                    SynthEngineType::FELUCCA_ANALOG,
#endif
                   }) {
    for (int n : {60, 71, 72, 73, 84, 96}) inspect(type, n);
  }
  return g_ok ? 0 : 1;
}
