#pragma once

#include <atomic>
#include <cstdint>
#include "../audio/audio_config.h"

// Cross-core telemetry published by the audio task and sampled by UI/control
// code. Every field is atomic so the odd/even sequence protocol does not rely
// on undefined concurrent access to non-atomic payload values.
struct PerfStats {
  std::atomic<uint32_t> seq{0};  // odd = writer active, even = stable snapshot
  std::atomic<uint32_t> audioUnderruns{0};
  std::atomic<float> cpuAudioPctIdeal{0.0f};
  std::atomic<float> cpuAudioPctActual{0.0f};
  std::atomic<float> cpuAudioPeakPct{0.0f};
  std::atomic<uint32_t> dspTimeUs{0};

  std::atomic<uint32_t> dspVoicesUs{0};
  std::atomic<uint32_t> dspDrumsUs{0};
  std::atomic<uint32_t> dspFxUs{0};
  std::atomic<uint32_t> dspSamplerUs{0};

  std::atomic<uint32_t> heapFree{0};
  std::atomic<uint32_t> heapMinFree{0};
  std::atomic<uint32_t> lastCallbackMicros{0};

  static constexpr uint32_t blockBudgetUs = 1000000ULL * kBlockFrames / kSampleRate;
  std::atomic<uint32_t> maxRenderUs{0};
  std::atomic<uint32_t> maxBlockGapUs{0};
  std::atomic<uint32_t> maxGateUs{0};
  std::atomic<uint32_t> overBudgetBlocks{0};
  std::atomic<uint32_t> playbackBlocks{0};

  // One writer (AudioTask). Keep the last take readable after Stop. The
  // first interval includes the stopped state and is not a playback gap.
  void recordPlaybackBlock(bool playing, uint32_t render, uint32_t gap, uint32_t gate) {
    if (playing) {
      if (!previousPlaying_) {
        maxRenderUs.store(render, std::memory_order_relaxed);
        maxBlockGapUs.store(0, std::memory_order_relaxed);
        maxGateUs.store(0, std::memory_order_relaxed);
        overBudgetBlocks.store(0, std::memory_order_relaxed);
        playbackBlocks.store(1, std::memory_order_relaxed);
      } else {
        playbackBlocks.store(playbackBlocks.load(std::memory_order_relaxed) + 1,
                             std::memory_order_relaxed);
        recordMax(maxRenderUs, render);
        recordMax(maxBlockGapUs, gap);
        recordMax(maxGateUs, gate);
      }
      if (render > blockBudgetUs) overBudgetBlocks.fetch_add(1, std::memory_order_relaxed);
    }
    previousPlaying_ = playing;
  }

  // UI loop only. Measure input-service intervals, not the 40 ms draw timer.
  uint32_t maxUiGapUs{0};
  void recordUiLoop(bool playing, uint32_t now) {
    if (playing) {
      const uint32_t gap = now - lastUiLoopUs_;
      if (!uiPlaying_) maxUiGapUs = 0;
      else if (gap > maxUiGapUs) maxUiGapUs = gap;
    }
    lastUiLoopUs_ = now;
    uiPlaying_ = playing;
  }

  void beginWrite() {
    seq.fetch_add(1, std::memory_order_acq_rel);
  }

  void endWrite() {
    seq.fetch_add(1, std::memory_order_release);
  }
private:
  uint32_t lastUiLoopUs_{0};
  bool uiPlaying_{false};
  bool previousPlaying_{false};
  static void recordMax(std::atomic<uint32_t>& peak, uint32_t value) {
    if (value > peak.load(std::memory_order_relaxed))
      peak.store(value, std::memory_order_relaxed);
  }
};
