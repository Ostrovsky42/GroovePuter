#pragma once
#ifndef GROOVEPUTER_AUDIO_MUTATION_GATE_H
#define GROOVEPUTER_AUDIO_MUTATION_GATE_H

#include "src/platform/gp_breadcrumb.h"
#include <atomic>
#include <cstdint>

#if defined(ARDUINO)
#include <Arduino.h>
#else
#include <thread>
#endif

// Coordinates control-plane mutations with the real-time renderer without
// holding a mutex while a DSP block is being generated. The control thread
// requests a pause, and the audio thread acknowledges it only at a block
// boundary. Existing UI mutation lambdas can then run without racing DSP.
class AudioMutationGate {
public:
  void setAudioTaskActive(bool active) {
    audioTaskActive_.store(active, std::memory_order_release);
    if (!active) {
      pauseRequested_.store(false, std::memory_order_release);
      audioPaused_.store(false, std::memory_order_release);
    }
  }

  void lockControl() {
    // The UI may enter a top-level guarded event and then call an existing
    // withAudioGuard() lambda. Only the outermost level owns the pause.
    if (controlDepth_++ > 0) return;
    if (!audioTaskActive_.load(std::memory_order_acquire)) return;

    const uint32_t blocksAtWait = audioBlocks_.load(std::memory_order_relaxed);
    pauseRequested_.store(true, std::memory_order_release);
    // Diagnostics only, no watchdog feed: a wait that never ends trips the
    // watchdog, and the record shows the step and the audio blocks seen since.
    while (!audioPaused_.load(std::memory_order_acquire)) {
      reportWait_(GroovePuterCrash::AudioGateStep::LockWait, blocksAtWait);
      yieldCurrentThread_();
    }
    endWait_(blocksAtWait);
  }

  void unlockControl() {
    if (controlDepth_ == 0) return;
    --controlDepth_;
    if (controlDepth_ != 0) return;

    pauseRequested_.store(false, std::memory_order_release);
  }

  // The outermost control mutation may temporarily release audio while it
  // performs storage I/O against an immutable candidate. Its caller must
  // reacquire before publishing any RAM state and before its Scope ends.
  bool openControlIoWindow() {
    if (controlDepth_ != 1 || ioWindowOpen_) return false;
    const uint32_t blocksAtWait = audioBlocks_.load(std::memory_order_relaxed);
    ioWindowOpen_ = true;
    pauseRequested_.store(false, std::memory_order_release);
    while (audioTaskActive_.load(std::memory_order_acquire) &&
           audioPaused_.load(std::memory_order_acquire)) {
      reportWait_(GroovePuterCrash::AudioGateStep::IoWindowOpen, blocksAtWait);
      yieldCurrentThread_();
    }
    endWait_(blocksAtWait);
    return true;
  }

  bool closeControlIoWindow() {
    if (controlDepth_ != 1 || !ioWindowOpen_) return false;
    if (audioTaskActive_.load(std::memory_order_acquire)) {
      const uint32_t blocksAtWait = audioBlocks_.load(std::memory_order_relaxed);
      pauseRequested_.store(true, std::memory_order_release);
      while (!audioPaused_.load(std::memory_order_acquire)) {
        reportWait_(GroovePuterCrash::AudioGateStep::IoWindowClose, blocksAtWait);
        yieldCurrentThread_();
      }
      endWait_(blocksAtWait);
    }
    ioWindowOpen_ = false;
    return true;
  }

  // Cardputer wraps dispatch in one control scope. Drop that scope while
  // preparing a stopped edit so its individual publication guards own the gate.
  template<class F>
  auto prepareOutsideDispatch(F&& fn) {
    const bool release = controlDepth_ == 1 && !ioWindowOpen_;
    if (release) unlockControl();
    struct Resume {
      AudioMutationGate* gate;
      ~Resume() { if (gate) gate->lockControl(); }
    } resume{release ? this : nullptr};
    return fn();
  }

  void waitAtAudioBoundary() {
    // Once per audio block, before any pause check. Diagnostics only: the
    // control thread compares it to see whether the audio task still advances.
    audioBlocks_.fetch_add(1, std::memory_order_relaxed);
    if (!pauseRequested_.load(std::memory_order_acquire)) return;

    audioPaused_.store(true, std::memory_order_release);
    while (pauseRequested_.load(std::memory_order_acquire)) {
      yieldCurrentThread_();
    }
    audioPaused_.store(false, std::memory_order_release);
  }

  bool pauseRequested() const {
    return pauseRequested_.load(std::memory_order_acquire);
  }

  bool audioPaused() const {
    return audioPaused_.load(std::memory_order_acquire);
  }

  // Audio blocks that reached a block boundary so far (wraps).
  uint32_t audioBlockCount() const {
    return audioBlocks_.load(std::memory_order_relaxed);
  }

private:
  uint8_t gateFlags_(uint8_t extra) const {
    uint8_t flags = extra;
    if (pauseRequested_.load(std::memory_order_relaxed)) flags |= GroovePuterCrash::kGatePauseRequested;
    if (audioPaused_.load(std::memory_order_relaxed)) flags |= GroovePuterCrash::kGateAudioPaused;
    return flags;
  }

  // Writes the wait state into the crash record. Light: no heap, no lock. The
  // first call of a wait saves the loop phase, so endWait_() can restore it. A
  // wait with no iteration writes nothing.
  void reportWait_(GroovePuterCrash::AudioGateStep step, uint32_t blocksAtWait) {
    // Only the owner task (the UI loop) keeps wait state; other tasks spin
    // without touching it.
    if (!GroovePuterCrash::currentTaskOwnsMarks()) return;
    if (!waitActive_) {
      const GroovePuterCrash::Record before = GroovePuterCrash::latestRecord();
      savedStage_ = before.stage;
      savedSub_ = before.sub;
      waitActive_ = true;
    }
    const uint32_t blocks = audioBlocks_.load(std::memory_order_relaxed) - blocksAtWait;
    GroovePuterCrash::markGateWait(static_cast<uint16_t>(step), blocks, gateFlags_(0));
  }

  // Ends a wait that ran at least one iteration: restores the loop phase saved
  // before it, with the gate note. A later hang still names the loop phase.
  void endWait_(uint32_t blocksAtWait) {
    if (!GroovePuterCrash::currentTaskOwnsMarks() || !waitActive_) return;
    waitActive_ = false;
    const uint32_t blocks = audioBlocks_.load(std::memory_order_relaxed) - blocksAtWait;
    GroovePuterCrash::markGateState(static_cast<GroovePuterCrash::Stage>(savedStage_), savedSub_,
                                    blocks, gateFlags_(GroovePuterCrash::kGateWaited));
  }

  static void yieldCurrentThread_() {
#if defined(ARDUINO)
    delay(1);
#else
    std::this_thread::yield();
#endif
  }

  std::atomic<bool> audioTaskActive_{false};
  std::atomic<bool> pauseRequested_{false};
  std::atomic<bool> audioPaused_{false};
  std::atomic<uint32_t> audioBlocks_{0};

  // Accessed only by the single control/UI thread.
  uint32_t controlDepth_ = 0;
  bool ioWindowOpen_ = false;
  bool waitActive_ = false;
  uint16_t savedStage_ = 0;
  uint16_t savedSub_ = 0;
};

class AudioMutationScope {
public:
  explicit AudioMutationScope(AudioMutationGate& gate) : gate_(gate) {
    gate_.lockControl();
  }

  ~AudioMutationScope() {
    gate_.unlockControl();
  }

  AudioMutationScope(const AudioMutationScope&) = delete;
  AudioMutationScope& operator=(const AudioMutationScope&) = delete;

private:
  AudioMutationGate& gate_;
};

#endif  // GROOVEPUTER_AUDIO_MUTATION_GATE_H
