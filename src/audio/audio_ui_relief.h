#pragma once

#include <cstdint>

// Audio-task state only. Slow renders can leave DMA ready for every write
// and starve the lower-priority loop on the same core. Allow one delay per
// 100 ms after a successful fast write, only while playback is over budget.
class AudioUiRelief {
public:
  uint8_t yieldTicks(uint32_t nowUs, uint32_t lastUiUs, bool playing,
                     bool overBudget, uint32_t writeUs, bool pauseRequested) {
    if (!playing || !wasPlaying_) {
      wasPlaying_ = playing;
      yielded_ = false;
      lastWindowUs_ = nowUs;
      return 0;
    }
    if (lastUiUs != lastYieldUiUs_) yielded_ = false;
    if (!overBudget || pauseRequested || writeUs >= kFastWriteLimitUs ||
        nowUs - lastUiUs < kIntervalUs || nowUs - lastWindowUs_ < kIntervalUs) {
      return 0;
    }
    // One tick may end almost immediately. Only if that delay failed to
    // advance the heartbeat, span at least one full tick on the next try.
    const uint8_t ticks = yielded_ ? 2 : 1;
    lastWindowUs_ = nowUs;
    lastYieldUiUs_ = lastUiUs;
    yielded_ = true;
    return ticks;
  }

private:
  static constexpr uint32_t kFastWriteLimitUs = 1000;
  static constexpr uint32_t kIntervalUs = 100000;
  uint32_t lastWindowUs_ = 0;
  uint32_t lastYieldUiUs_ = 0;
  bool wasPlaying_ = false;
  bool yielded_ = false;
};

// UI task only. Count explicit redraws as well as periodic ones. A delayed
// frame must leave the next loop free to poll input before another refresh.
class UiDrawCadence {
public:
  void recordDraw(uint32_t startUs, uint32_t endUs) {
    const uint32_t elapsed = endUs - startUs;
    drawUs_ += elapsed;
    anchorUs_ = elapsed >= kFrameUs ? endUs : startUs;
  }

  bool due(uint32_t nowUs) const { return nowUs - anchorUs_ >= kFrameUs; }

  uint32_t takeDrawUs() {
    const uint32_t elapsed = drawUs_;
    drawUs_ = 0;
    return elapsed;
  }

private:
  static constexpr uint32_t kFrameUs = 40000;
  uint32_t anchorUs_ = 0;
  uint32_t drawUs_ = 0;
};
