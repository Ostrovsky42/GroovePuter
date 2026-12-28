#pragma once
#include "config.h"
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
#include "codec.h"
#include "edit.h"
#include "session.h"
#include <algorithm>
#include <array>
#include <cstdint>

namespace seqtrak {

// Timing: one existing hit, micro timing only (the pinned 70 10|lane frame).
enum class DrumEditOp : uint8_t { Add = 1, Delete = 2, Timing = 3 };
enum class DrumEditOutcome : uint8_t {
  None = 0,
  Verified = 1,
  Refused = 2,
  Unknown = 3,
  Locked = 4,
  // The Add was verified (the hit is on the device) but the micro timing command
  // was refused, mismatched, timed out or lost. Nothing more is sent after it.
  HitWrittenTimingNotApplied = 5
};

struct DrumEditRequest {
  uint32_t usbGeneration{};
  uint8_t project{};
  uint8_t lane{};
  uint8_t slot{};
  uint16_t steps{};
  uint8_t step{};
  DrumEditOp op{DrumEditOp::Add};
  uint8_t note{60};
  uint8_t velocity{100};
  uint16_t gate{120};
  bool forceDeleteLocked{false};
  // Optional micro timing after a verified Add: sent only when the value is not
  // the neutral centre (60). Ignored for Delete.
  bool withTiming{false};
  uint8_t microtiming{kDrumDefaultMicrotiming};
  // REPLACE: a Delete of a hit that must still read back exactly as expectedRaw,
  // with the default retrigger, and both lock probes clear. Never forced.
  bool replaceExpected{false};
  // A manual force-delete also pins the exact hit from the lock prompt.
  std::array<uint8_t, 8> expectedRaw{};
};

// Do not queue a replacement DELETE, a timing write, or the ADD half of
// an unverified two-frame timed insert. A deliberate single-step erase is
// independent of a paste and retains its preflight and readback.
inline bool permittedDrumEdit(const DrumEditRequest& req) {
  return kBenchWrites || (!req.replaceExpected && !req.withTiming &&
         (req.op == DrumEditOp::Add || req.op == DrumEditOp::Delete));
}

// Dispatcher-only single-step verified drum editor.
// Sends only pinned 70 (00|p) Add (15B) or 70 (20|p) Delete (11B) after full
// preflight + witness neighbor read, and verifies target + witness + context
// after send. Never emits unverified 70 (10|p) or 30 00 70..73 commands.
class DrumStepEdit {
 public:
  bool start(const DrumEditRequest& req, uint32_t now) {
    if (!permittedDrumEdit(req) || active() || req.lane >= kDrumLanes || req.slot > 5 ||
        req.steps < 1 || req.steps > 128 || req.step >= req.steps) {
      return false;
    }
    if (req.forceDeleteLocked &&
        (req.op != DrumEditOp::Delete || req.expectedRaw[1] == 0)) return false;
    if (req.replaceExpected &&
        (req.op == DrumEditOp::Add || (req.op == DrumEditOp::Delete && req.forceDeleteLocked))) {
      return false;
    }
    // A timing edit changes one existing hit: it must be the exact hit the user saw.
    if (req.op == DrumEditOp::Timing &&
        (!req.replaceExpected || req.forceDeleteLocked || req.microtiming > kDrumMicrotimingMax)) {
      return false;
    }
    if (req.op == DrumEditOp::Add) {
      if (req.note > 127 || req.velocity < 1 || req.velocity > 127 ||
          req.gate < 1 || req.gate > 16383) {
        return false;
      }
      if (!encodeDrumAdd(req.lane, req.step, req.note, req.velocity, req.gate,
                         txFrame_)) {
        return false;
      }
    } else if (req.op == DrumEditOp::Delete) {
      if (!encodeDrumDelete(req.lane, req.step, txFrame_)) {
        return false;
      }
    } else if (req.op == DrumEditOp::Timing) {
      if (!encodeDrumMicroTiming(req.lane, req.step, req.microtiming, txFrame_)) {
        return false;
      }
    } else {
      return false;
    }
    if (!packetizeDrumWrite(txFrame_, 0, txPackets_)) return false;
    // The timing stage exists only for a non-neutral value on an Add.
    const bool timing = req.op == DrumEditOp::Add && req.withTiming &&
                        req.microtiming != kDrumDefaultMicrotiming;
    if (timing) {
      if (!encodeDrumMicroTiming(req.lane, req.step, req.microtiming, timingFrame_) ||
          !packetizeDrumWrite(timingFrame_, 0, timingPackets_)) {
        return false;
      }
    }

    req_ = req;
    timing_ = timing;
    timingStage_ = false;
    phase_ = Phase::Checking;
    outcome_ = DrumEditOutcome::None;
    probeIdx_ = 0;
    txNext_ = 0;
    outstanding_ = false;
    started_ = false;
    hasWitness_ = req.steps > 1;
    witnessStep_ = hasWitness_
        ? static_cast<uint8_t>((req.step + 1u) % req.steps)
        : 0;
    witnessHadHit_ = false;
    witnessBytes_ = {};
    customOrLocked_ = false;
    lockReadFailed_ = false;
    conflict_ = false;
    microOnlyMismatch_ = false;
    targetRaw_ = {};
    expectedMode_ = 0;
    last_ = now;
    phaseStart_ = now;
    return true;
  }

  EditState state() const {
    switch (phase_) {
      case Phase::Idle:
        return EditState::Idle;
      case Phase::Checking:
        return EditState::Checking;
      case Phase::Sending:
        return EditState::Sending;
      case Phase::Verifying:
        return EditState::Verifying;
      case Phase::Done:
        if (outcome_ == DrumEditOutcome::Verified) return EditState::Verified;
        if (outcome_ == DrumEditOutcome::Unknown) return EditState::Unknown;
        return EditState::Stale;
    }
    return EditState::Idle;
  }

  DrumEditOutcome outcome() const { return outcome_; }
  bool customOrLockedDetected() const { return customOrLocked_; }
  // True when a param or cond lock probe returned a reply that could not be
  // read as Rest, Hit or Value 0. Such an edit is Refused with nothing sent.
  bool lockReadFailed() const { return lockReadFailed_; }
  const DrumEditRequest& request() const { return req_; }
  // The last target read, including the hit which raised a delete prompt.
  const std::array<uint8_t, 8>& readback() const { return targetRaw_; }
  bool isOwnTimingEcho(const Frame& frame) const {
    if (phase_ != Phase::Verifying || (!timingStage_ && req_.op != DrumEditOp::Timing)) {
      return false;
    }
    const Frame& own = req_.op == DrumEditOp::Timing ? txFrame_ : timingFrame_;
    return frame.size == own.size &&
           std::equal(frame.bytes.begin(), frame.bytes.begin() + frame.size, own.bytes.begin());
  }

  bool active() const {
    return phase_ == Phase::Checking || phase_ == Phase::Sending ||
           phase_ == Phase::Verifying;
  }
  bool partial() const {
    return phase_ == Phase::Sending && started_ && txNext_ > 0 &&
           txNext_ < txPackets_.size;
  }
  bool waiting() const { return active() && outstanding_; }
  void reset() {
    if (!active()) phase_ = Phase::Idle;
  }

  PollResult poll(uint32_t now) {
    if (!active()) return {};
    if ((phase_ == Phase::Checking || phase_ == Phase::Verifying) &&
        now - phaseStart_ >= kPhaseTimeoutMs) {
      failSilentProbe();
      return {};
    }
    if (phase_ == Phase::Sending) {
      if (now - last_ >= kTxTimeoutMs) fail();
      return {};
    }
    if (outstanding_) {
      if (now - last_ >= Session::kTimeoutMs) failSilentProbe();
      return {};
    }
    if (now - last_ < Session::kPaceMs) return {};
    PollResult q{};
    const Address addr = currentProbeAddress();
    q.send = encodeRead(addr, q.frame) || encodeDrumLockRead(addr, q.frame);
    if (!q.send) {
      fail();
      return {};
    }
    outstanding_ = true;
    last_ = now;
    return q;
  }

  // Something outside this edit changed the device or the link (USB reset, a
  // conflicting frame). Only matters for the timing stage's outcome.
  void noteConflict() { conflict_ = true; }

  void observe(const Frame& frame, uint32_t generation) {
    if (!active()) return;
    if (generation != req_.usbGeneration || contextConflicts(frame)) {
      conflict_ = true;
      fail();
    }
  }

  void onFrame(const Frame& frame, uint32_t generation, uint32_t now) {
    if (!active()) return;
    if (generation != req_.usbGeneration) {
      conflict_ = true;
      fail();
      return;
    }
    if (contextConflicts(frame)) {
      conflict_ = true;
      fail();
      return;
    }
    if (!outstanding_ || (phase_ != Phase::Checking && phase_ != Phase::Verifying)) {
      return;
    }
    const Address expected = currentProbeAddress();
    const Reply r = decodeReply(frame, expected);
    if (r.kind == ReplyKind::Foreign) return;
    outstanding_ = false;
    if (now - phaseStart_ >= kPhaseTimeoutMs || now - last_ >= Session::kTimeoutMs) {
      // A lock reply that arrives after its timeout is the same silent lock read.
      if (isLockProbe(expected)) lockReadFailed_ = true;
      fail();
      return;
    }
    if (!handleProbeReply(expected, r, now)) {
      return;
    }
    last_ = now;
  }

  bool nextPacket(uint32_t now, Packet& out) {
    if (phase_ != Phase::Sending || txNext_ >= txPackets_.size) return false;
    if (now - last_ < Session::kPaceMs) return false;
    if (!started_ && now - phaseStart_ >= kPhaseTimeoutMs) {
      fail();
      return false;
    }
    if (now - last_ < kTxTimeoutMs) {
      out = txPackets_.packets[txNext_];
      return true;
    }
    fail();
    return false;
  }

  bool acceptPacket(uint32_t now) {
    if (phase_ != Phase::Sending || txNext_ >= txPackets_.size) return false;
    started_ = true;
    last_ = now;
    ++txNext_;
    if (txNext_ == txPackets_.size) {
      phase_ = Phase::Verifying;
      probeIdx_ = 0;
      outstanding_ = false;
      phaseStart_ = now;
    }
    return true;
  }

  void fail() {
    if (!active()) return;
    if (timingStage_) {
      // The hit was verified before this stage. Code 5 (hit written, timing not
      // applied) only when no timing packet was accepted and nothing conflicted;
      // every other failure here leaves the device state unknown (3).
      const bool beforeFirstPacket = phase_ == Phase::Sending && !started_;
      outcome_ = (beforeFirstPacket && !conflict_)
          ? DrumEditOutcome::HitWrittenTimingNotApplied
          : DrumEditOutcome::Unknown;
      phase_ = Phase::Done;
      outstanding_ = false;
      return;
    }
    if (outcome_ == DrumEditOutcome::Locked) {
      phase_ = Phase::Done;
      outstanding_ = false;
      return;
    }
    outcome_ = (started_ || phase_ == Phase::Verifying)
        ? DrumEditOutcome::Unknown
        : DrumEditOutcome::Refused;
    phase_ = Phase::Done;
    outstanding_ = false;
  }

  static bool isDefaultStandardHit(const std::array<uint8_t, 8>& raw) {
    const DrumStepRecord rec = decodeDrumStepData(raw);
    return rec.note == kDrumDefaultNote &&
           rec.velocity == kDrumDefaultVelocity &&
           rec.retrigger == kDrumDefaultRetrigger &&
           rec.microtiming == kDrumDefaultMicrotiming &&
           rec.gate == kDrumDefaultGate;
  }

 private:
  enum class Phase : uint8_t { Idle, Checking, Sending, Verifying, Done };
  static constexpr uint32_t kTxTimeoutMs = 50;
  static constexpr uint32_t kPhaseTimeoutMs = 3000;

  bool isLockProbe(Address a) const {
    return phase_ == Phase::Checking &&
           (a == drumParamLockAddress(req_.lane, req_.step) ||
            a == drumCondLockAddress(req_.lane, req_.step));
  }

  // Timeout with a probe in flight. Silence on a lock probe is an unreadable
  // lock (Refused, nothing sent). Any other timeout, and cancel/invalidate,
  // leave the flag clear.
  void failSilentProbe() {
    if (outstanding_ && isLockProbe(currentProbeAddress())) lockReadFailed_ = true;
    fail();
  }

  Address currentProbeAddress() const {
    Address addr{};
    if (phase_ == Phase::Checking) {
      switch (probeIdx_) {
        case 0: return statusAddress();
        case 1: return projectAddress();
        case 2: return modeAddress();
        case 3: return drumTypeAddress(req_.lane);
        case 4:
          slotAddress(req_.lane, addr);
          return addr;
        case 5:
          stepsAddress(req_.lane, req_.slot, addr);
          return addr;
        case 6: return drumStepAddress(req_.lane, req_.step);
        case 7:
          if (!req_.forceDeleteLocked) {
            return drumParamLockAddress(req_.lane, req_.step);
          }
          return hasWitness_ ? drumStepAddress(req_.lane, witnessStep_) : Address{};
        case 8: return drumCondLockAddress(req_.lane, req_.step);
        case 9: return hasWitness_ ? drumStepAddress(req_.lane, witnessStep_) : Address{};
        default: return {};
      }
    }
    // Phase::Verifying (same order without param/cond lock probes):
    switch (probeIdx_) {
      case 0: return statusAddress();
      case 1: return projectAddress();
      case 2: return modeAddress();
      case 3: return drumTypeAddress(req_.lane);
      case 4:
        slotAddress(req_.lane, addr);
        return addr;
      case 5:
        stepsAddress(req_.lane, req_.slot, addr);
        return addr;
      case 6: return drumStepAddress(req_.lane, req_.step);
      case 7: return hasWitness_ ? drumStepAddress(req_.lane, witnessStep_) : Address{};
      default: return {};
    }
  }

  uint8_t lastCheckProbe() const {
    if (!req_.forceDeleteLocked) {
      return hasWitness_ ? 9 : 8;
    }
    return hasWitness_ ? 7 : 6;
  }

  uint8_t lastVerifyProbe() const { return hasWitness_ ? 7 : 6; }

  static unsigned decodeValue(const Reply& r) {
    return r.size == 2 ? (unsigned(r.data[0]) * 128u + r.data[1]) : r.data[0];
  }

  bool handleProbeReply(Address expected, const Reply& r, uint32_t now) {
    Address slotAddr{}, stepsAddr{};
    slotAddress(req_.lane, slotAddr);
    stepsAddress(req_.lane, req_.slot, stepsAddr);

    if (expected == statusAddress()) {
      if (r.kind != ReplyKind::Value || decodeValue(r) != 0u) {
        fail();
        return false;
      }
    } else if (expected == projectAddress()) {
      if (r.kind != ReplyKind::Value || decodeValue(r) != req_.project) {
        fail();
        return false;
      }
    } else if (expected == modeAddress()) {
      if (r.kind != ReplyKind::Value) {
        fail();
        return false;
      }
      if (phase_ == Phase::Checking) {
        expectedMode_ = r.data[0];
      } else if (r.data[0] != expectedMode_) {
        fail();
        return false;
      }
    } else if (expected == drumTypeAddress(req_.lane)) {
      if (r.kind != ReplyKind::Value || decodeValue(r) != 1u) {
        fail();
        return false;
      }
    } else if (expected == slotAddr) {
      if (r.kind != ReplyKind::Value || decodeValue(r) != req_.slot) {
        fail();
        return false;
      }
    } else if (expected == stepsAddr) {
      if (r.kind != ReplyKind::Value || decodeValue(r) != req_.steps) {
        fail();
        return false;
      }
    } else if (expected == drumStepAddress(req_.lane, req_.step)) {
      targetRaw_ = r.data;
      if (phase_ == Phase::Checking) {
        if (req_.op == DrumEditOp::Add) {
          if (r.kind != ReplyKind::Rest) {
            fail();
            return false;
          }
        } else if (req_.replaceExpected) {
          // REPLACE: the hit must be exactly the one previewed. Nothing is sent on
          // any mismatch; a custom retrigger is Locked, the rest Refused.
          if (r.kind != ReplyKind::Hit) {
            fail();
            return false;
          }
          if (decodeDrumStepData(r.data).retrigger != kDrumDefaultRetrigger) {
            customOrLocked_ = true;
            outcome_ = DrumEditOutcome::Locked;
            phase_ = Phase::Done;
            return false;
          }
          if (r.data != req_.expectedRaw) {
            fail();
            return false;
          }
        } else {
          if (r.kind != ReplyKind::Hit ||
              (req_.forceDeleteLocked && r.data != req_.expectedRaw)) {
            fail();
            return false;
          }
          if (!isDefaultStandardHit(r.data)) {
            customOrLocked_ = true;
            if (!req_.forceDeleteLocked) {
              outcome_ = DrumEditOutcome::Locked;
              phase_ = Phase::Done;
              return false;
            }
          }
        }
      } else {
        if (req_.op == DrumEditOp::Add) {
          const DrumStepRecord rec = decodeDrumStepData(r.data);
          const uint8_t wantMicro =
              timingStage_ ? req_.microtiming : kDrumDefaultMicrotiming;
          if (r.kind != ReplyKind::Hit || rec.note != req_.note ||
              rec.velocity != req_.velocity ||
              rec.retrigger != kDrumDefaultRetrigger ||
              rec.gate != req_.gate) {
            fail();
            return false;
          }
          if (rec.microtiming != wantMicro) {
            // Only the micro timing differs. Keep probing: the witness decides.
            if (!timingStage_) {
              fail();
              return false;
            }
            microOnlyMismatch_ = true;
          }
        } else if (req_.op == DrumEditOp::Timing) {
          // Timing only: note, velocity, retrigger and gate must read back unchanged.
          // A micro timing that differs alone is the code-5 case.
          const DrumStepRecord rec = decodeDrumStepData(r.data);
          if (r.kind != ReplyKind::Hit || rec.note != req_.note ||
              rec.velocity != req_.velocity ||
              rec.retrigger != kDrumDefaultRetrigger || rec.gate != req_.gate) {
            fail();
            return false;
          }
          if (rec.microtiming != req_.microtiming) microOnlyMismatch_ = true;
        } else {
          if (r.kind != ReplyKind::Rest) {
            fail();
            return false;
          }
        }
      }
    } else if (expected == drumParamLockAddress(req_.lane, req_.step)) {
      if (r.kind == ReplyKind::Hit) {
        customOrLocked_ = true;
        outcome_ = DrumEditOutcome::Locked;
        phase_ = Phase::Done;
        return false;
      }
      if (r.kind != ReplyKind::Rest) {
        lockReadFailed_ = true;
        fail();
        return false;
      }
    } else if (expected == drumCondLockAddress(req_.lane, req_.step)) {
      if (r.kind == ReplyKind::Value && r.data[0] != 0) {
        customOrLocked_ = true;
        outcome_ = DrumEditOutcome::Locked;
        phase_ = Phase::Done;
        return false;
      }
      if (!(r.kind == ReplyKind::Rest ||
            (r.kind == ReplyKind::Value && r.data[0] == 0))) {
        lockReadFailed_ = true;
        fail();
        return false;
      }
    } else if (hasWitness_ &&
               expected == drumStepAddress(req_.lane, witnessStep_)) {
      if (r.kind != ReplyKind::Hit && r.kind != ReplyKind::Rest) {
        fail();
        return false;
      }
      if (phase_ == Phase::Checking) {
        witnessHadHit_ = (r.kind == ReplyKind::Hit);
        witnessBytes_ = r.data;
      } else {
        const bool nowHit = (r.kind == ReplyKind::Hit);
        if (nowHit != witnessHadHit_ ||
            (nowHit && r.data != witnessBytes_)) {
          fail();
          return false;
        }
      }
    } else {
      fail();
      return false;
    }

    if (phase_ == Phase::Checking && probeIdx_ == lastCheckProbe()) {
      phase_ = Phase::Sending;
      last_ = now;
      phaseStart_ = now;
      return true;
    }
    if (phase_ == Phase::Verifying && probeIdx_ == lastVerifyProbe()) {
      if (req_.op == DrumEditOp::Timing) {
        outcome_ = microOnlyMismatch_ ? DrumEditOutcome::HitWrittenTimingNotApplied
                                      : DrumEditOutcome::Verified;
        phase_ = Phase::Done;
        return true;
      }
      if (timingStage_) {
        // Witness and context were read last and matched: code 5 only when the
        // target differed in micro timing alone.
        outcome_ = microOnlyMismatch_ ? DrumEditOutcome::HitWrittenTimingNotApplied
                                      : DrumEditOutcome::Verified;
        phase_ = Phase::Done;
        return true;
      }
      if (timing_ && !timingStage_) {
        // The hit is verified. Now the micro timing command, pinned form only.
        timingStage_ = true;
        txPackets_ = timingPackets_;
        txNext_ = 0;
        started_ = false;
        outstanding_ = false;
        probeIdx_ = 0;
        phase_ = Phase::Sending;
        last_ = now;
        phaseStart_ = now;
        return true;
      }
      outcome_ = DrumEditOutcome::Verified;
      phase_ = Phase::Done;
      return true;
    }
    ++probeIdx_;
    return true;
  }

  bool contextConflicts(const Frame& frame) const {
    if (frame.size < 10 || frame.size > kMaxFrame) return false;
    const auto opcode = frame.bytes[6];
    if (opcode == 0x70 && (frame.bytes[7] & 0x0f) == req_.lane) {
      const uint8_t grp = static_cast<uint8_t>(frame.bytes[7] & 0xf0);
      if (grp == 0x00 || grp == 0x20 || grp == 0x10) {
        const uint8_t targetStep = frame.bytes[9];
        if (phase_ == Phase::Verifying && targetStep == req_.step) {
          // Accept the expected device echo for our own in-flight write only.
          if (req_.op == DrumEditOp::Add && grp == 0x00 && frame.size == 15) {
            bool exact = true;
            for (std::size_t i = 0; i < 15; ++i) {
              if (frame.bytes[i] != txFrame_.bytes[i]) {
                exact = false;
                break;
              }
            }
            if (exact) return false;
          }
          if (req_.op == DrumEditOp::Delete && grp == 0x20 && frame.size == 11) {
            return false;
          }
          if (grp == 0x10 && isOwnTimingEcho(frame)) return false;
        }
        if (targetStep == req_.step ||
            (hasWitness_ && targetStep == witnessStep_)) {
          return true;
        }
      }
      return false;
    }
    const Address addr{frame.bytes[6], frame.bytes[7], frame.bytes[8]};
    Address slotAddr{}, stepsAddr{};
    slotAddress(req_.lane, slotAddr);
    stepsAddress(req_.lane, req_.slot, stepsAddr);
    if (!(addr == statusAddress()) && !(addr == projectAddress()) &&
        !(addr == modeAddress()) && !(addr == drumTypeAddress(req_.lane)) &&
        !(addr == slotAddr) && !(addr == stepsAddr) &&
        !(addr == drumStepAddress(req_.lane, req_.step)) &&
        !(hasWitness_ && addr == drumStepAddress(req_.lane, witnessStep_))) {
      return false;
    }
    const auto r = decodeReply(frame, addr);
    if (r.kind == ReplyKind::Foreign) return false;
    if (r.kind == ReplyKind::Error || r.kind == ReplyKind::Unsupported) return true;
    if (addr == statusAddress()) return decodeValue(r) != 0u;
    if (addr == projectAddress()) return decodeValue(r) != req_.project;
    if (addr == modeAddress()) return phase_ == Phase::Verifying && r.data[0] != expectedMode_;
    if (addr == drumTypeAddress(req_.lane)) return decodeValue(r) != 1u;
    if (addr == slotAddr) return decodeValue(r) != req_.slot;
    if (addr == stepsAddr) return decodeValue(r) != req_.steps;
    if (hasWitness_ && addr == drumStepAddress(req_.lane, witnessStep_)) {
      if (probeIdx_ > lastCheckProbe() || phase_ != Phase::Checking) {
        const bool nowHit = (r.kind == ReplyKind::Hit);
        if (nowHit != witnessHadHit_ || (nowHit && r.data != witnessBytes_)) {
          return true;
        }
      }
    }
    return false;
  }

  DrumEditRequest req_{};
  Frame txFrame_{};
  PacketList txPackets_{};
  Frame timingFrame_{};
  PacketList timingPackets_{};
  std::array<uint8_t, 8> witnessBytes_{};
  std::array<uint8_t, 8> targetRaw_{};
  uint32_t last_{}, phaseStart_{};
  Phase phase_{Phase::Idle};
  DrumEditOutcome outcome_{DrumEditOutcome::None};
  uint8_t probeIdx_{}, txNext_{}, witnessStep_{}, expectedMode_{};
  bool outstanding_{}, started_{}, hasWitness_{}, witnessHadHit_{},
      customOrLocked_{}, lockReadFailed_{}, timing_{}, timingStage_{},
      conflict_{}, microOnlyMismatch_{};
};

}  // namespace seqtrak
#endif
