#pragma once
#include <cmath>
#include "src/audio/audio_config.h"
#include "src/output/output_owned_synth_voice.h"
#include "src/phrase/runtime_synth_playback.h"

namespace Lab {
using Action = PhraseRuntime::RuntimeSynthPlaybackAction;
struct Bank {
  virtual void apply(const Action& action) = 0;
  virtual float process() = 0;
  virtual void clear() = 0;
  virtual int held() const = 0;
};
inline Bank* bank = nullptr;
inline float dry[kBlockFrames]{};
inline float peak[4]{};
inline float observe(int index, float value) {
  peak[index] = std::max(peak[index], std::fabs(value));
  return value;
}
inline void edge(OutputOwnedSynthVoiceSlot& slot, const Action& action) {
  if (!bank || slot.engineType() != SynthEngineType::AY) return;
  if (action.type == PhraseRuntime::RuntimeSynthPlaybackActionType::Release ||
      GroovePuterOutput::allowsInternal(slot.track(), GroovePuterOutput::SourceClass::Pattern))
    bank->apply(action);
}
inline float tapA(OutputOwnedSynthVoiceSlot& slot, size_t index) {
  // Advance the mono owner even in the experiment, including its switch fade.
  float sample = slot.process();
  if (bank) {
    if (slot.engineType() == SynthEngineType::AY) sample = bank->process();
    else if (index == 0 && slot.switchPending()) bank->clear();
  }
  return dry[index] = observe(0, sample);
}
}  // namespace Lab
