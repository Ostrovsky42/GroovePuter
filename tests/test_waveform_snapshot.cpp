#include <cassert>
#include <cstdio>
#include <cstring>
#include "src/dsp/miniacid_engine.h"

SerialMock Serial;
SDMock SD;

int main() {
  MiniAcid engine(kSampleRate, nullptr);
  engine.setTestTone(true);
  int16_t audio[AUDIO_BUFFER_SAMPLES]{};
  engine.generateAudioBuffer(audio, AUDIO_BUFFER_SAMPLES);
  assert(engine.lastAudioPeak() > 0);
  assert(engine.getWaveformBuffer().count == 0);  // First request.

#if GROOVEPUTER_ENABLE_WAVEFORM
  constexpr size_t points = MiniAcid::WaveformBuffer::kPoints;
  static_assert(points == 128);
  engine.generateAudioBuffer(audio, AUDIO_BUFFER_SAMPLES);
  const auto& wave = engine.getWaveformBuffer();
  assert(wave.count == points);
  const auto saved = wave;

  // Slow UI: the first requested block stays ready, and the displayed one
  // remains unchanged no matter how many subsequent audio blocks arrive.
  int16_t first[7]{};
  engine.generateAudioBuffer(first, 7);
  for (int i = 0; i < 15; ++i)
    engine.generateAudioBuffer(audio, AUDIO_BUFFER_SAMPLES);
  assert(wave.count == saved.count);
  assert(std::memcmp(saved.data, wave.data, sizeof(saved.data)) == 0);
  const auto& small = engine.getWaveformBuffer();
  assert(small.count == 7 && std::memcmp(first, small.data, sizeof(first)) == 0);
  assert(&engine.getWaveformBuffer() == &small);  // No new block yet.

  for (size_t n = 1; n <= AUDIO_BUFFER_SAMPLES; ++n) {
    engine.generateAudioBuffer(audio, n);
    const auto& snapshot = engine.getWaveformBuffer();
    assert(snapshot.count == (n < points ? n : points));
    for (size_t i = 0; i < snapshot.count; ++i) {
      const size_t begin = i * n / snapshot.count;
      const size_t end = (i + 1) * n / snapshot.count;
      int32_t sum = 0;
      for (size_t j = begin; j < end; ++j) sum += audio[j];
      assert(snapshot.data[i] == sum / static_cast<int32_t>(end - begin));
    }
  }
#else
  engine.generateAudioBuffer(audio, AUDIO_BUFFER_SAMPLES);
  assert(engine.getWaveformBuffer().count == 0);
#endif
  std::puts("PCM snapshot: peak, reader ownership and block sizes PASS");
}
