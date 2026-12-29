#pragma once

#include <cstdint>

// Audio-task state only. A run of slow renders can leave DMA ready for every
// write and starve the lower-priority loop on the same core. Bound any extra
// scheduling cost to one tick per 100 ms, after a successful write.
class AudioUiRelief {
public:
  bool shouldYield(uint32_t nowUs, uint32_t lastUiUs, bool playing,
                   bool overBudget, uint32_t writeUs, bool pauseRequested) {
    if (!playing || !wasPlaying_) {
      wasPlaying_ = playing;
      lastWindowUs_ = nowUs;
      return false;
    }
    if (!overBudget || pauseRequested || writeUs >= kFastWriteLimitUs ||
        nowUs - lastUiUs < kIntervalUs || nowUs - lastWindowUs_ < kIntervalUs) {
      return false;
    }
    lastWindowUs_ = nowUs;
    return true;
  }

private:
  static constexpr uint32_t kFastWriteLimitUs = 1000;
  static constexpr uint32_t kIntervalUs = 100000;
  uint32_t lastWindowUs_ = 0;
  bool wasPlaying_ = false;
};
