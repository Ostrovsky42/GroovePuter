#pragma once
#include <array>
#include <atomic>
#include <cstdint>

namespace seqtrak {

// Lock-free UI/control -> MidiDispatchTask channel for live audition notes and
// immediate SEQTRAK CCs. Coalesces rapid updates to the same (ch, cc) while
// preserving independent ordered delivery across distinct (ch, cc) pairs.
// One full 11-track mute sweep and one fader fit even while SysEx owns the wire.
class QuickMidi {
 public:
  static constexpr std::size_t kCcSlots = 12;

  void requestAudition(uint8_t zeroBasedChannel, uint8_t note, uint8_t velocity,
                       uint16_t durationMs = 120) {
    const uint16_t forbidden = auditionAck_.load(std::memory_order_acquire);
    const uint16_t seq = nextSeqSkipping(auditionSeqGen_, forbidden);
    auditionDurationReq_.store(durationMs, std::memory_order_relaxed);
    auditionReq_.store(pack(zeroBasedChannel, note, velocity, seq),
                       std::memory_order_release);
  }

  // Release the latest held audition without discarding unrelated CC messages.
  void releaseAudition() {
    releaseSeq_.store(seqOf(auditionReq_.load(std::memory_order_acquire)),
                      std::memory_order_release);
  }

  // Only supersede the same controller. A full mailbox refuses a new address
  // without disturbing any accepted message or advancing its sequence.
  bool requestCc(uint8_t zeroBasedChannel, uint8_t cc, uint8_t value) {
    const uint8_t ch = static_cast<uint8_t>(zeroBasedChannel & 0x0fu);
    const uint8_t c = static_cast<uint8_t>(cc & 0x7fu);
    std::size_t target = kCcSlots;
    std::size_t freeIdx = kCcSlots;
    for (std::size_t i = 0; i < kCcSlots; ++i) {
      const uint32_t w = ccSlots_[i].load(std::memory_order_relaxed);
      const uint16_t s = seqOf(w);
      const uint16_t ack = ccAck_[i].load(std::memory_order_acquire);
      if (s != 0u && chanOf(w) == ch && data1Of(w) == c) {
        target = i;
        break;
      }
      if (freeIdx == kCcSlots && (s == 0u || s == ack)) {
        freeIdx = i;
      }
    }
    if (target == kCcSlots) target = freeIdx;
    if (target == kCcSlots) return false;
    const uint16_t ack = ccAck_[target].load(std::memory_order_acquire);
    const uint16_t seq = nextSeqSkipping(ccSeqGen_, ack);
    ccSlots_[target].store(pack(ch, c, value, seq), std::memory_order_release);
    return true;
  }

  void cancelPending() {
    cancelGen_.fetch_add(1u, std::memory_order_release);
  }

  uint32_t ccSentCount() const {
    return ccSentCount_.load(std::memory_order_relaxed);
  }
  bool wireReady() const {
    return wireReady_.load(std::memory_order_acquire);
  }
  bool sysexBlocked() const {
    return sysexBlocked_.load(std::memory_order_acquire);
  }

  // Runs exclusively on the MIDI dispatcher thread.
  template <class NoteOnFn, class NoteOffFn, class CcFn>
  void service(uint32_t nowMs, bool wireReady, bool sysexTransferActive,
               bool sysexFrameActive, NoteOnFn&& noteOn, NoteOffFn&& noteOff,
               CcFn&& cc) {
    wireReady_.store(wireReady, std::memory_order_release);
    sysexBlocked_.store(sysexTransferActive || sysexFrameActive,
                        std::memory_order_release);

    const uint32_t aWord = auditionReq_.load(std::memory_order_acquire);
    const uint16_t aDur = auditionDurationReq_.load(std::memory_order_relaxed);
    const uint16_t auditionSeq = seqOf(aWord);
    const uint32_t cancelGen = cancelGen_.load(std::memory_order_acquire);
    const uint16_t releaseSeq = releaseSeq_.load(std::memory_order_acquire);

    if (!wireReady) {
      auditionActive_ = false;
      forceNoteOff_ = false;
      lastAuditionSeq_ = auditionSeq;
      auditionAck_.store(auditionSeq, std::memory_order_release);
      dropAllPendingCcs();
      lastCancelGen_ = cancelGen;
      return;
    }

    if (cancelGen != lastCancelGen_) {
      lastCancelGen_ = cancelGen;
      lastAuditionSeq_ = auditionSeq;
      auditionAck_.store(auditionSeq, std::memory_order_release);
      dropAllPendingCcs();
      if (auditionActive_) {
        forceNoteOff_ = true;
      }
    }

    if (releaseSeq && auditionActive_ && releaseSeq == activeAuditionSeq_)
      forceNoteOff_ = true;
    if (releaseSeq && auditionSeq == releaseSeq && auditionSeq != lastAuditionSeq_) {
      lastAuditionSeq_ = auditionSeq;
      auditionAck_.store(auditionSeq, std::memory_order_release);
    }

    if (releaseSeq) {
      auto observed = releaseSeq;
      releaseSeq_.compare_exchange_strong(observed, 0, std::memory_order_acq_rel);
    }

    // Never split an in-flight SysEx TX packet sequence.
    if (sysexFrameActive) {
      return;
    }

    // Urgent NoteOff must fire even while a higher-level SysEx read/edit
    // session is between frames, so released keys/cancelled previews never hang.
    if (auditionActive_ &&
        (forceNoteOff_ ||
         (auditionDurationMs_ != 0 && static_cast<uint32_t>(nowMs - auditionStartMs_) >= auditionDurationMs_))) {
      if (!noteOff(auditionChan_, auditionNote_, 0)) {
        return;
      }
      auditionActive_ = false;
      forceNoteOff_ = false;
    }

    if (sysexTransferActive) {
      return;
    }

    if (auditionSeq != 0u && auditionSeq != lastAuditionSeq_) {
      if (auditionActive_) {
        if (!noteOff(auditionChan_, auditionNote_, 0)) {
          return;
        }
        auditionActive_ = false;
        forceNoteOff_ = false;
      }
      const uint8_t ch = chanOf(aWord);
      const uint8_t note = data1Of(aWord);
      const uint8_t vel = data2Of(aWord);
      if (vel == 0u) {
        lastAuditionSeq_ = auditionSeq;
        auditionAck_.store(auditionSeq, std::memory_order_release);
      } else if (noteOn(ch, note, vel)) {
        auditionActive_ = true;
        forceNoteOff_ = false;
        activeAuditionSeq_ = auditionSeq;
        auditionChan_ = ch;
        auditionNote_ = note;
        auditionStartMs_ = nowMs;
        auditionDurationMs_ = aDur;
        lastAuditionSeq_ = auditionSeq;
        auditionAck_.store(auditionSeq, std::memory_order_release);
      }
    }

    // Drain all pending distinct (ch, cc) slots in sequence order.
    for (;;) {
      std::size_t bestIdx = kCcSlots;
      uint32_t bestWord = 0;
      uint16_t bestSeq = 0;
      uint16_t minSeq = 0xffffu;
      struct PendingSlot {
        std::size_t idx;
        uint32_t word;
        uint16_t seq;
      };
      PendingSlot pending[kCcSlots]{};
      std::size_t pendingCount = 0;
      for (std::size_t i = 0; i < kCcSlots; ++i) {
        const uint32_t w = ccSlots_[i].load(std::memory_order_acquire);
        const uint16_t s = seqOf(w);
        const uint16_t ack = ccAck_[i].load(std::memory_order_relaxed);
        if (s != 0u && s != ack) {
          pending[pendingCount++] = {i, w, s};
        }
      }
      if (pendingCount == 0) break;
      // Order around 14-bit wrap: the latest-sent item has predecessors within
      // a small modular backward window; pick the slot with no predecessor.
      bestIdx = pending[0].idx;
      bestWord = pending[0].word;
      bestSeq = pending[0].seq;
      (void)minSeq;
      for (std::size_t a = 0; a < pendingCount; ++a) {
        bool hasOlder = false;
        for (std::size_t b = 0; b < pendingCount; ++b) {
          if (a == b) continue;
          const uint16_t diff = static_cast<uint16_t>(
              (pending[a].seq + 16383u - pending[b].seq) % 16383u);
          if (diff > 0u && diff < 8192u) {
            hasOlder = true;
            break;
          }
        }
        if (!hasOlder) {
          bestIdx = pending[a].idx;
          bestWord = pending[a].word;
          bestSeq = pending[a].seq;
          break;
        }
      }
      if (!cc(chanOf(bestWord), data1Of(bestWord), data2Of(bestWord))) {
        break;
      }
      ccAck_[bestIdx].store(bestSeq, std::memory_order_release);
      ccSentCount_.fetch_add(1u, std::memory_order_relaxed);
    }
  }

  template <class NoteOnFn, class NoteOffFn, class CcFn>
  void service(uint32_t nowMs, bool wireReady, bool sysexBusy,
               NoteOnFn&& noteOn, NoteOffFn&& noteOff, CcFn&& cc) {
    service(nowMs, wireReady, sysexBusy, sysexBusy, noteOn, noteOff, cc);
  }

  template <class ReaderT, class NoteOnFn, class NoteOffFn, class CcFn>
  void serviceForTransport(uint32_t nowMs, uint32_t usbGeneration,
                           bool profileReady, bool wireReady,
                           const ReaderT& reader, NoteOnFn&& noteOn,
                           NoteOffFn&& noteOff, CcFn&& cc) {
    if (!profileReady ||
        (lastGeneration_ != 0u && usbGeneration != lastGeneration_)) {
      cancelPending();
    }
    wasProfileReady_ = profileReady;
    lastGeneration_ = usbGeneration;
    service(nowMs, wireReady, reader.sysexTransferActive(),
            reader.sysexFrameActive(), noteOn, noteOff, cc);
  }

 private:
  void dropAllPendingCcs() {
    for (std::size_t i = 0; i < kCcSlots; ++i) {
      const uint32_t w = ccSlots_[i].load(std::memory_order_acquire);
      ccAck_[i].store(seqOf(w), std::memory_order_release);
    }
  }

  static uint16_t nextSeqSkipping(uint16_t& gen, uint16_t forbidden) {
    uint16_t seq = gen;
    for (int tries = 0; tries < 2; ++tries) {
      gen = (seq >= 16383u) ? 1u : static_cast<uint16_t>(seq + 1u);
      if (seq != 0u && seq != forbidden) return seq;
      seq = gen;
    }
    return seq;
  }

  static uint32_t pack(uint8_t ch, uint8_t d1, uint8_t d2, uint16_t seq) {
    return static_cast<uint32_t>(ch & 0x0fu) |
           (static_cast<uint32_t>(d1 & 0x7fu) << 4) |
           (static_cast<uint32_t>(d2 & 0x7fu) << 11) |
           (static_cast<uint32_t>(seq & 0x3fffu) << 18);
  }

  static uint8_t chanOf(uint32_t word) { return static_cast<uint8_t>(word & 0x0fu); }
  static uint8_t data1Of(uint32_t word) { return static_cast<uint8_t>((word >> 4) & 0x7fu); }
  static uint8_t data2Of(uint32_t word) { return static_cast<uint8_t>((word >> 11) & 0x7fu); }
  static uint16_t seqOf(uint32_t word) { return static_cast<uint16_t>((word >> 18) & 0x3fffu); }

  std::atomic<uint32_t> auditionReq_{0};
  std::atomic<uint16_t> auditionDurationReq_{120};
  std::atomic<uint16_t> auditionAck_{0};
  std::atomic<uint16_t> releaseSeq_{0};
  std::array<std::atomic<uint32_t>, kCcSlots> ccSlots_{};
  std::array<std::atomic<uint16_t>, kCcSlots> ccAck_{};
  std::atomic<uint32_t> ccSentCount_{0};
  std::atomic<uint32_t> cancelGen_{0};
  std::atomic<bool> wireReady_{false};
  std::atomic<bool> sysexBlocked_{false};
  uint16_t auditionSeqGen_{1};
  uint16_t ccSeqGen_{1};
  uint16_t lastAuditionSeq_{0};
  uint16_t activeAuditionSeq_{0};
  uint32_t lastCancelGen_{0};
  uint32_t lastGeneration_{0};
  uint32_t auditionStartMs_{0};
  uint16_t auditionDurationMs_{120};
  uint8_t auditionChan_{0};
  uint8_t auditionNote_{0};
  bool auditionActive_{false};
  bool forceNoteOff_{false};
  bool wasProfileReady_{false};
};

static_assert(sizeof(QuickMidi) <= 128, "QuickMidi static RAM must stay <= 128 bytes");

inline QuickMidi& quickMidi() {
  static QuickMidi instance;
  return instance;
}

}  // namespace seqtrak
