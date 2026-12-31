#pragma once
#include "probe.h"
#include "src/dsp/local_pitch.h"

namespace Lab {
// Audio slots only. RuntimeSynthPlaybackState retains all deadlines and MIDI
// ownership. Dropped local pitches stay dropped until their next onset.
template<int N>
class AyBank final : public Bank {
  struct Slot {
    AySynthVoice voice{kSampleRate};
    int key = -1;
    Slot() {
      voice.setParameterNormalized(0, 0);  // noise
      voice.setParameterNormalized(2, 0);  // chorus
      voice.setParameterNormalized(3, 1);  // Gate, 35 ms release coefficient
    }
  };
  Slot slots[N];
  int order[N]{};  // oldest held key first
  int count = 0;
  void remove(int rank) {
    auto& s = slots[order[rank]];
    s.voice.release();
    s.key = -1;
    --count;
    for (int i = rank; i < count; ++i) order[i] = order[i + 1];
  }
public:
  int held() const override { return count; }
  void clear() override {
    for (auto& s : slots) {
      s.voice.reset();
      s.key = -1;
    }
    count = 0;
  }
  void apply(const Action& action) override {
    const int pitch = action.event.note;
    for (int i = 0; i < count; ++i) {
      if (slots[order[i]].key == pitch) { remove(i); break; }
    }
    if (action.type == PhraseRuntime::RuntimeSynthPlaybackActionType::Release) return;
    if (count == N) remove(0);
    int index = 0;
    while (slots[index].key != -1) ++index;
    auto& s = slots[index];
    order[count++] = index;
    s.key = pitch;
    const float hz = 440.0f * std::exp2((LocalPitch::oscillator(pitch) - 69) / 12.0f);
    s.voice.startNote(hz, false, false, action.event.velocity);
  }
  float process() override {
    float mix = 0;
    for (auto& s : slots) mix += s.voice.process();  // includes release tails
    return mix / N;
  }
};
}  // namespace Lab
