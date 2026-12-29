#pragma once

#include <atomic>
#include <cstdint>
#include "../audio/audio_config.h"
#include "dsp_timing.h"
#include "src/platform/core_idle_probe.h"

// Cross-core telemetry published by the audio task and sampled by UI/control
// code. Shared fields are atomic. Scratch and UI-only fields have one owner.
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

  // Audio task scratch. Never read from the UI.
  DspTiming::Times renderParts{};
  DspTiming::JobTotals jobTotals{};
  RenderMode blockMode = RenderMode::Serial;

  bool readProfile(DspTiming::Snapshot& out) const {
    for (int attempt = 0; attempt < 3; ++attempt) {
      const uint32_t before = seq.load(std::memory_order_acquire);
      if (before & 1u) continue;
      const auto blocks = playbackBlocks.load(std::memory_order_relaxed);
      if (!blocks) return false;
      out.worstStep = worstStep_.load(std::memory_order_relaxed);
      out.lateStep = lateStep_.load(std::memory_order_relaxed);
      out.lateAtStep = lateAtStep_.load(std::memory_order_relaxed);
      out.mode = recordedMode_.load(std::memory_order_relaxed);
      out.idleTicks = idleTicks_.load(std::memory_order_relaxed);
      out.totalTicks = totalTicks_.load(std::memory_order_relaxed);
      for (int i = 0; i < DspTiming::Count; ++i) {
        const uint64_t high = sumHigh_[i].load(std::memory_order_relaxed);
        const uint32_t low = sumLow_[i].load(std::memory_order_relaxed);
        out.average[i] = ((high << 32) | low) / blocks;
        out.worst[i] = worstUs_[i].load(std::memory_order_relaxed);
      }
      std::atomic_thread_fence(std::memory_order_acquire);
      if (before == seq.load(std::memory_order_relaxed)) return true;
    }
    return false;
  }

  // One writer (AudioTask). Keep the last take readable after Stop. The
  // first interval includes the stopped state and is not a playback gap.
  void recordPlaybackBlock(bool playing, uint32_t render, uint32_t gap, uint32_t gate) {
    // Publish serial counters inside the same beginWrite/endWrite as the
    // callback duration, before Other is expanded to the full residual.
    dspVoicesUs.store(renderParts[DspTiming::SynthA] + renderParts[DspTiming::SynthB] +
                      renderParts[DspTiming::Dx], std::memory_order_relaxed);
    dspDrumsUs.store(renderParts[DspTiming::Drums], std::memory_order_relaxed);
    dspSamplerUs.store(renderParts[DspTiming::Other], std::memory_order_relaxed);
    dspFxUs.store(renderParts[DspTiming::Effects], std::memory_order_relaxed);
    if (playing) {
      // A rapid Stop / change / Play can fit between two audio callbacks.
      const bool first = !previousPlaying_ ||
                         blockMode != recordedMode_.load(std::memory_order_relaxed) ||
                         playbackBlocks.load(std::memory_order_relaxed) == UINT32_MAX;
      const bool slowest = first || render > maxRenderUs.load(std::memory_order_relaxed);
      if (first) {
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
      if (first) {
        recordedMode_.store(blockMode, std::memory_order_relaxed);
        haveStart_ = false;
        idleTicks_.store(0, std::memory_order_relaxed);
        totalTicks_.store(0, std::memory_order_relaxed);
      }
      uint32_t idle, total;
      if (CoreIdleProbe::snapshot(idle, total)) {
        if (!haveStart_) {
          startIdle_ = idle;
          startTicks_ = total;
          haveStart_ = true;
        }
        idleTicks_.store(idle - startIdle_, std::memory_order_relaxed);
        totalTicks_.store(total - startTicks_, std::memory_order_relaxed);
      }
      recordJobs(first, slowest, render > blockBudgetUs);
      recordProfile(render, first, slowest);
    }
    renderParts = {};
    jobTotals = {};
    previousPlaying_ = playing;
  }

  // UI loop only. Measure input-service intervals, not the 40 ms draw timer.
  uint32_t maxUiGapUs{0};
  // Same window as maxUiGapUs. Drawing can be preempted by audio, so these
  // two durations overlap. The first/last render may straddle this window.
  uint32_t uiGapRenderUs{0};
  uint32_t uiGapDrawUs{0};
  void recordUiLoop(bool playing, uint32_t now, uint32_t totalRenderUs = 0,
                    uint32_t drawUs = 0) {
    if (playing) {
      const uint32_t gap = now - lastUiLoopUs_;
      if (!uiPlaying_) {
        maxUiGapUs = uiGapRenderUs = uiGapDrawUs = 0;
      } else if (gap > maxUiGapUs) {
        maxUiGapUs = gap;
        uiGapRenderUs = totalRenderUs - lastUiRenderUs_;
        uiGapDrawUs = drawUs;
      }
    }
    lastUiRenderUs_ = totalRenderUs;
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
  std::atomic<RenderMode> recordedMode_{RenderMode::Serial};
  std::atomic<uint32_t> idleTicks_{0}, totalTicks_{0};
  uint32_t startIdle_ = 0, startTicks_ = 0;
  // Single audio writer. Publish only the leading step and its count.
  std::array<uint32_t, 16> lateByStep_{};
  std::atomic<uint32_t> worstStep_{0}, lateStep_{0}, lateAtStep_{0};

  void recordJobs(bool first, bool slowest, bool late) {
    if (first) {
      lateByStep_.fill(0);
      lateStep_.store(0, std::memory_order_relaxed);
      lateAtStep_.store(0, std::memory_order_relaxed);
    }
    const auto step = jobTotals.peakStep;
    if (slowest) worstStep_.store(step, std::memory_order_relaxed);
    if (late && step && step <= lateByStep_.size()) {
      const auto count = ++lateByStep_[step - 1];
      if (count > lateAtStep_.load(std::memory_order_relaxed)) {
        lateAtStep_.store(count, std::memory_order_relaxed);
        lateStep_.store(step, std::memory_order_relaxed);
      }
    }
    renderParts[DspTiming::Dispatch] = jobTotals.dispatch;
    renderParts[DspTiming::DrumVoices] = jobTotals.voices;
    renderParts[DspTiming::DrumBus] = jobTotals.fx;
    renderParts[DspTiming::Resume] = jobTotals.resume;
  }

  bool haveStart_ = false;
  // Keep 64-bit division on the display task. The sequence guard covers
  // both halves of each sum, using only native 32-bit atomics on the S3.
  std::atomic<uint32_t> sumLow_[DspTiming::Count]{};
  std::atomic<uint32_t> sumHigh_[DspTiming::Count]{};
  std::atomic<uint32_t> worstUs_[DspTiming::Count]{};
  void recordProfile(uint32_t render, bool first, bool slowest) {
    // The measured audio callback includes sequencing, sampler, vocals and
    // work outside the sample loop. Keep those in the residual, without wrap.
    uint32_t remaining = render;
    for (int i = 0; i < DspTiming::Other; ++i) {
      remaining = remaining > renderParts[i] ? remaining - renderParts[i] : 0;
    }
    renderParts[DspTiming::Other] = remaining;
    renderParts[DspTiming::Total] = render;
    for (int i = 0; i < DspTiming::Count; ++i) {
      const uint32_t low = first ? 0 : sumLow_[i].load(std::memory_order_relaxed);
      const uint32_t next = low + renderParts[i];
      sumLow_[i].store(next, std::memory_order_relaxed);
      if (first) sumHigh_[i].store(0, std::memory_order_relaxed);
      else if (next < low) {
        sumHigh_[i].store(sumHigh_[i].load(std::memory_order_relaxed) + 1,
                          std::memory_order_relaxed);
      }
      if (slowest) worstUs_[i].store(renderParts[i], std::memory_order_relaxed);
    }
  }

  uint32_t lastUiRenderUs_{0};
  uint32_t lastUiLoopUs_{0};
  bool uiPlaying_{false};
  bool previousPlaying_{false};
  static void recordMax(std::atomic<uint32_t>& peak, uint32_t value) {
    if (value > peak.load(std::memory_order_relaxed))
      peak.store(value, std::memory_order_relaxed);
  }
};
