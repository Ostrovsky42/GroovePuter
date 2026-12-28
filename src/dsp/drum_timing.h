#pragma once

#include <algorithm>
#include <cstdint>

#include "../../scenes.h"

namespace GroovePuterDsp {

// Shared by the live 96 PPQN scheduler and the Song MIDI writer. Local SWING
// is a fraction of one sixteenth. AUTO inherits the FEEL ratio and lane mask.
class DrumTiming {
 public:
  DrumTiming(const PatternGroove& groove, int feelSwing, uint16_t feelMask)
      : localSwing_(groove.swing >= 0.0f),
        swingMask_(localSwing_ ? 0xffffu : feelMask),
        delay_(localSwing_
                   ? static_cast<int>(std::min(groove.swing, 0.66f) * 24 + 0.5f)
                   : ((std::clamp(feelSwing, 50, 75) - 50) * 24 + 25) / 50),
        range_(groove.humanize > 0.0f
                   ? static_cast<int>(std::min(groove.humanize, 1.0f) * 6 + 0.5f)
                   : 0) {}

  uint32_t tick(const DrumStep& step, int voice, int sourceStep,
                uint32_t barNumber) const {
    const int lane = static_cast<int>(VoiceId::DrumKick) + voice;
    int offset = step.timing;
    if ((sourceStep & 1) && (swingMask_ & (1u << lane))) offset += delay_;
    if (range_) {
      // Every scan of a hit must agree, including the lookahead scan. Keep
      // probability RNG untouched and reproduce the same performance on export.
      uint32_t seed = (barNumber * 16u + sourceStep) * 2654435761u +
                      (voice + 1u) * 2246822519u;
      seed ^= seed >> 15;
      offset += static_cast<int>(seed % (2 * range_ + 1)) - range_;
      // The scan reaches one step ahead. Never pull a downbeat into the
      // preceding pattern unless the player already set a negative microshift.
      offset = std::max(offset, sourceStep == 0 && step.timing >= 0 ? 0 : -24);
    }
    // A late local groove must not turn the last hit into a second downbeat.
    // Preserve the existing modulo behaviour of projects using only FEEL.
    if (sourceStep == 15 && (localSwing_ || range_)) offset = std::min(offset, 23);
    return static_cast<uint32_t>((sourceStep * 24 + offset + 384) % 384);
  }

 private:
  bool localSwing_;
  uint16_t swingMask_;
  int delay_;
  int range_;
};

}  // namespace GroovePuterDsp
