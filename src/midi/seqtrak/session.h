#pragma once
#include "codec.h"
#include <array>
#include <cstdint>

namespace seqtrak {
// Dense-index EOF is permitted only after the caller explicitly enables it for
// a validated device profile. Part flags are independent simulator capabilities.
struct PullConfig {
  bool allowS1{}, allowS2{}, allowDX{}, denseIndex{};
  uint8_t localPart{};
  bool drums{};
  bool allowSampler{};
};
constexpr uint8_t kNoSynth = 0xff;
struct Snapshot {
  uint32_t usbGeneration{}, sessionId{}, revision{};
  // Project index comes from 01 10 15. Same-index reloads cannot be detected.
  uint8_t globalPart{}, localPart{}, slot{}, mode{}, project{};
  uint16_t steps{}, count{};
  // Synth rows are raw events. Drum rows are indexed by step and contain
  // the six wire bytes followed by the payload size (0 for an explicit rest).
  std::array<std::array<uint8_t, 8>, 128> raw{};
  bool isDrum() const { return localPart == kNoSynth; }
  bool hit(unsigned step) const { return isDrum() && step < count && raw[step][6] == 6; }
};
struct SnapshotHandle {
  uint8_t slot{0xff};
  uint32_t revision{};
};
enum class SessionState {
  Idle,
  Reading,
  Ready,
  Busy,
  Cancelled,
  Timeout,
  Unsupported,
  TooLarge,
  Stale,
  TransportError
};
struct PollResult {
  bool send{};
  Frame frame{};
};

class Session {
 public:
  static constexpr uint32_t kTimeoutMs = 750;
  static constexpr uint32_t kPaceMs = 2;
  bool waiting() const { return waiting_; }
  SessionState state() const { return state_; }
  // True when the last pull stopped because the device reported PLAY (status 1).
  bool devicePlaying() const { return playing_; }
  uint16_t progress() const {
    return state_ == SessionState::Reading ? slots_[work_].data.count : 0;
  }
  SnapshotHandle published() const { return published_; }
  const Snapshot* snapshot(SnapshotHandle h) const {
    return h.slot < 2 && slots_[h.slot].owned && slots_[h.slot].data.revision == h.revision
               ? &slots_[h.slot].data
               : nullptr;
  }
  bool release(SnapshotHandle h) {
    if (!snapshot(h)) return false;
    slots_[h.slot].owned = false;
    if (published_.slot == h.slot && published_.revision == h.revision) published_ = {};
    return true;
  }
  bool beginPull(PullConfig config, uint32_t generation, uint32_t nowMs) {
    if (state_ == SessionState::Reading) return false;
    const bool synthAllowed = config.denseIndex &&
        ((config.localPart == 0 && config.allowS1) || (config.localPart == 1 && config.allowS2) ||
         (config.localPart == 2 && config.allowDX) ||
         (config.localPart == 3 && config.allowSampler));
    if (config.drums ? config.localPart >= kDrumLanes : !synthAllowed) {
      state_ = SessionState::Unsupported;
      return false;
    }
    unsigned index = 0;
    while (index < 2 && slots_[index].owned) ++index;
    if (index == 2) {
      state_ = SessionState::Busy;
      return false;
    }
    work_ = static_cast<uint8_t>(index);
    slots_[work_].data = {};
    Snapshot& s = slots_[work_].data;
    s.usbGeneration = generation;
    s.localPart = config.drums ? kNoSynth : config.localPart;
    s.globalPart = config.drums ? config.localPart : static_cast<uint8_t>(7 + config.localPart);
    s.sessionId = nextId();
    s.revision = s.sessionId;
    phase_ = Phase::Status;
    checking_ = false;
    waiting_ = false;
    playing_ = false;
    generation_ = generation;
    lastSend_ = nowMs;
    firstSend_ = true;
    state_ = SessionState::Reading;
    return true;
  }
  // A returned frame has been handed to the transport. Call transportFailed()
  // if it cannot be sent; do not call poll again to retry it implicitly.
  PollResult poll(uint32_t nowMs) {
    PollResult out{};
    if (state_ != SessionState::Reading) return out;
    if (waiting_) {
      if (static_cast<uint32_t>(nowMs - lastSend_) >= kTimeoutMs) fail(SessionState::Timeout);
      return out;
    }
    if (!firstSend_ && static_cast<uint32_t>(nowMs - lastSend_) < kPaceMs) return out;
    expected_ = address();
    if (!encodeRead(expected_, out.frame)) {
      fail(SessionState::Unsupported);
      return out;
    }
    out.send = true;
    waiting_ = true;
    firstSend_ = false;
    lastSend_ = nowMs;
    return out;
  }
  void onFrame(const Frame& frame, uint32_t generation, uint32_t nowMs) {
    if (state_ != SessionState::Reading) return;
    if (generation != generation_) {
      fail(SessionState::Stale);
      return;
    }
    if (!waiting_) return;
    if (static_cast<uint32_t>(nowMs - lastSend_) >= kTimeoutMs) {
      fail(SessionState::Timeout);
      return;
    }
    const Reply r = decodeReply(frame, expected_);
    if (r.kind == ReplyKind::Foreign) return;
    if (r.kind == ReplyKind::Error || r.kind == ReplyKind::Unsupported) {
      fail(SessionState::Unsupported);
      return;
    }
    Snapshot& s = slots_[work_].data;
    if (phase_ == Phase::Events) {
      if (s.isDrum()) {
        if ((r.kind != ReplyKind::Hit && r.kind != ReplyKind::Rest) ||
            s.count >= s.steps || s.count >= s.raw.size()) {
          fail(SessionState::Unsupported);
          return;
        }
        auto& row = s.raw[s.count++];
        row = r.data;
        row[6] = static_cast<uint8_t>(r.size);
        if (s.count == s.steps) {
          checking_ = true;
          phase_ = Phase::Status;
        }
      } else if (r.kind == ReplyKind::End) {
        checking_ = true;
        phase_ = Phase::Status;
      } else if (r.kind != ReplyKind::Note) {
        fail(SessionState::Unsupported);
        return;
      } else if (s.count == 127) {
        fail(SessionState::TooLarge);
        return;
      } else {
        s.raw[s.count] = r.data;
        ++s.count;
      }
    } else {
      if (r.kind != ReplyKind::Value) {
        fail(SessionState::Unsupported);
        return;
      }
      const uint16_t value =
          r.size == 2 ? static_cast<uint16_t>(r.data[0] * 128U + r.data[1]) : r.data[0];
      if (phase_ == Phase::Status) {
        // 00 is stopped. Any other value is the transport running (the device
        // edit path treats every non-zero value as active too).
        if (value != 0) {
          playing_ = true;
          fail(SessionState::Stale);
          return;
        }
        phase_ = Phase::Project;
      } else if (phase_ == Phase::Project) {
        if (checking_ && s.project != value) { fail(SessionState::Stale); return; }
        s.project = static_cast<uint8_t>(value);
        phase_ = Phase::Mode;
      } else if (phase_ == Phase::Mode) {
        if (checking_ && s.mode != value) {
          fail(SessionState::Stale);
          return;
        }
        s.mode = static_cast<uint8_t>(value);
        phase_ = s.isDrum() ? Phase::Type : Phase::Slot;
      } else if (phase_ == Phase::Type) {
        if (value != 1) {
          fail(checking_ ? SessionState::Stale : SessionState::Unsupported);
          return;
        }
        phase_ = Phase::Slot;
      } else if (phase_ == Phase::Slot) {
        if (checking_ && s.slot != value) {
          fail(SessionState::Stale);
          return;
        }
        if (s.mode == 0 && value > 2) {
          fail(SessionState::Unsupported);
          return;
        }
        s.slot = static_cast<uint8_t>(value);
        phase_ = Phase::Steps;
      } else {
        if (checking_ && s.steps != value) {
          fail(SessionState::Stale);
          return;
        }
        s.steps = value;
        if (checking_) {
          slots_[work_].owned = true;
          published_ = {work_, s.revision};
          work_ = 0xff;
          state_ = SessionState::Ready;
        } else
          phase_ = Phase::Events;
      }
    }
    waiting_ = false;
  }
  void cancel() {
    if (state_ == SessionState::Reading) fail(SessionState::Cancelled);
  }
  void disconnect(uint32_t) {
    if (state_ == SessionState::Reading) fail(SessionState::Stale);
  }
  void transportFailed() {
    if (state_ == SessionState::Reading) fail(SessionState::TransportError);
  }

 private:
  enum class Phase { Status, Project, Mode, Type, Slot, Steps, Events };
  struct Slot {
    Snapshot data{};
    bool owned{};
  };
  uint32_t nextId() {
    if (++serial_ == 0) ++serial_;
    return serial_;
  }
  void fail(SessionState state) {
    state_ = state;
    waiting_ = false;
    work_ = 0xff;
  }
  Address address() const {
    const Snapshot& s = slots_[work_].data;
    Address a{};
    switch (phase_) {
      case Phase::Status:
        return statusAddress();
      case Phase::Project:
        return projectAddress();
      case Phase::Mode:
        return modeAddress();
      case Phase::Type:
        return drumTypeAddress(s.globalPart);
      case Phase::Slot:
        (void)slotAddress(s.globalPart, a);
        break;
      case Phase::Steps:
        (void)stepsAddress(s.globalPart, s.slot, a);
        break;
      case Phase::Events:
        if (s.isDrum()) return drumStepAddress(s.globalPart, static_cast<uint8_t>(s.count));
        (void)eventAddress(s.localPart, s.count, a);
        break;
    }
    return a;
  }
  std::array<Slot, 2> slots_{};
  SnapshotHandle published_{};
  Address expected_{};
  uint32_t serial_{}, generation_{}, lastSend_{};
  uint8_t work_{0xff};
  Phase phase_{Phase::Status};
  SessionState state_{SessionState::Idle};
  bool checking_{}, waiting_{}, firstSend_{}, playing_{};
};
}  // namespace seqtrak
