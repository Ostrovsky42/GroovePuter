#pragma once
#include "config.h"
#if defined(ARDUINO) && defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT) && !defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
#error "SEQTRAK device edit requires the diagnostic USB transport"
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
#include "edit.h"
#include <optional>

namespace seqtrak {
using DeviceField = EditField;
using DeviceState = EditState;

// Dispatcher only. The caller checks the profile, connection generation, STOP,
// single-editor confirmation and part/field permissions before starting. Call
// fail() immediately on invalidation, cancellation or a transport error.
class DeviceEdit {
 public:
  explicit DeviceEdit(Session& session) : session_(session) {}
  DeviceState state() const {
    if (!tx_) return DeviceState::Idle;
    return probing() ? DeviceState::Checking : tx_->state();
  }
  bool active() const {
    return state() == DeviceState::Checking || state() == DeviceState::Sending ||
           state() == DeviceState::Verifying;
  }
  void reset() {
    if (!active()) tx_.reset();
  }
  bool partial() const { return state() == DeviceState::Sending && started_; }
  bool waiting() const { return probing() ? outstanding_ : active() && session_.waiting(); }

  // origin=0 denotes raw Yamaha time for the bench display, not a calibration.
  static PreviewError previewDetailed(const Snapshot& s, uint8_t index, DeviceField field,
                                      int32_t delta, std::array<uint8_t, 8>& out,
                                      int32_t origin = 0, InsertDefaults insert = {},
                                      uint16_t gateStepTicks = 120) {
    return EditTransaction::previewDetailed(s, index, field, delta, context(s, origin), true, out,
                                            insert, gateStepTicks);
  }
  static bool preview(const Snapshot& s, uint8_t index, DeviceField field, int32_t delta,
                      std::array<uint8_t, 8>& out, int32_t origin = 0) {
    return EditTransaction::preview(s, index, field, delta, context(s, origin), true, out);
  }

  // On success the UI has relinquished base. Keep its slot pinned throughout
  // both pulls. Only a verified replacement is left published on completion.
  bool start(const Snapshot& base, uint8_t index, DeviceField field, int32_t delta,
             uint32_t now, int32_t origin = 0, InsertDefaults insert = {},
             uint16_t gateStepTicks = 120) {
    if (active() || !delta || base.localPart > 3 || static_cast<unsigned>(field) > 6 ||
        session_.snapshot(session_.published()) != &base)
      return false;
    tx_.emplace(session_);
    base_ = session_.published();
    index_ = index;
    origin_ = origin;
    lengthTarget_ = field == DeviceField::Length ? uint16_t(delta) : 0;
    started_ = outstanding_ = false;
    EditCapabilities caps{};
    caps.enabled[base.localPart][static_cast<unsigned>(field)] = true;
    caps.overlapDifferentPitches = true;
    if (!tx_->stage(base_, {base.sessionId, base.revision, index}, field, delta, caps,
                    context(base, origin), insert, gateStepTicks) ||
        !tx_->confirm() || !beginPull(base, now)) {
      tx_.reset();
      return false;
    }
    last_ = now;
    return true;
  }

  // Re-read the target event and active context after the full comparison.
  // The device does not support atomic compare-and-swap.
  PollResult poll(uint32_t now) {
    if (!active()) return {};
    if ((probing() || (state() == DeviceState::Sending && !started_)) &&
        now - preflightStart_ >= kPreflightTimeoutMs) { fail(); return {}; }
    if (state() == DeviceState::Sending) {
      if (now - last_ >= kTxTimeoutMs) fail();
      return {};
    }
    if (now - last_ < Session::kPaceMs) return {};
    if (probing()) {
      PollResult q{};
      if (outstanding_) {
        if (now - last_ >= Session::kTimeoutMs) fail();
      } else {
        q.send = encodeRead(probe_, q.frame);
        if (!q.send) fail();
        else {
          outstanding_ = true;
          last_ = now;
        }
      }
      return q;
    }
    const auto q = session_.poll(now);
    if (session_.state() != SessionState::Reading) fail();
    return q;
  }

  // Frames received while a request is still being sent are notifications,
  // never answers to that request. Inspect them without advancing the transaction.
  void observe(const Frame& frame, uint32_t generation) {
    if (!active()) return;
    const auto* base = session_.snapshot(base_);
    if (!base || generation != base->usbGeneration || contextConflicts(frame, *base)) fail();
  }

  void onFrame(const Frame& frame, uint32_t generation, uint32_t now) {
    if (!active()) return;
    const auto* base = session_.snapshot(base_);
    if (!base || generation != base->usbGeneration) return fail();
    // Unsolicited context changes can arrive between requests or during TX.
    // Ignore an identical echo but abort on a contradictory value.
    if (contextConflicts(frame, *base)) return fail();
    if (!waiting()) return;
    if (probing()) {
      if (now - preflightStart_ >= kPreflightTimeoutMs ||
          now - last_ >= Session::kTimeoutMs) return fail();
      const auto r = decodeReply(frame, probe_);
      if (r.kind == ReplyKind::Foreign) return;
      outstanding_ = false;
      if (probe_.high == 0x75) {
        if (index_ == base->count ? r.kind != ReplyKind::End : (r.kind != ReplyKind::Note || r.data != tx_->before())) return fail();
        probe_ = modeAddress();
      } else {
        if (r.kind != ReplyKind::Value) return fail();
        if (probe_ == modeAddress()) {
          if (r.data[0] != base->mode || !slotAddress(base->globalPart, probe_)) return fail();
        } else if (probe_.low == 0x0f) {
          if (r.data[0] != base->slot) return fail();
          if (!stepsAddress(base->globalPart, base->slot, probe_)) return fail();
        } else if (probe_.high == 0x30 && probe_.middle >= 0x57 &&
                   probe_.low >= 0x16 && probe_.low <= 0x20) {
          if (r.size != 2 || r.data[0] * 128u + r.data[1] != base->steps) return fail();
          probe_ = projectAddress();
        } else if (probe_ == projectAddress()) {
          if (r.data[0] != base->project) return fail();
          probe_ = statusAddress();
        } else if (!(probe_ == statusAddress()) || r.data[0] != 0 ||
                   !tx_->authorizeSend(context(*base, origin_), tx_->before(), now)) {
          return fail();
        }
      }
      last_ = now;
      return;
    }
    session_.onFrame(frame, generation, now);
    if (session_.state() == SessionState::Reading) return;
    if (session_.state() != SessionState::Ready) return fail();
    const auto h = session_.published();
    const auto* read = session_.snapshot(h);
    if (!read) return fail();
    const auto c = context(*read, origin_);
    if (state() == DeviceState::Checking) {
      if (!tx_->checkSnapshot(h, c) || !session_.release(h) ||
          !eventAddress(base->localPart, index_, probe_))
        return fail();
      last_ = now;
      preflightStart_ = now;
    } else {
      if (!tx_->verifySnapshot(h, c)) return fail();
      session_.release(base_);
    }
  }

  // Retry only the first unaccepted USB packet. Never restart a change frame.
  bool nextPacket(uint32_t now, Packet& out) {
    if (state() != DeviceState::Sending || now - last_ < Session::kPaceMs) return false;
    if (!started_ && now - preflightStart_ >= kPreflightTimeoutMs) { fail(); return false; }
    if (now - last_ < kTxTimeoutMs && tx_->nextPacket(now, out)) return true;
    fail();
    return false;
  }
  bool acceptPacket(uint32_t now) {
    if (!tx_ || !tx_->acceptPacket()) return false;
    started_ = true;
    if (state() == DeviceState::Verifying) {
      last_ = now;
      const auto* base = session_.snapshot(base_);
      if (!base || !beginPull(*base, now)) fail();
    }
    return true;
  }
  void fail() {
    if (!tx_ || !session_.snapshot(base_)) return;
    tx_->fail();
    session_.cancel();
    session_.release(session_.published());
    session_.release(base_);
  }

 private:
  // Match ReadLink's packet deadline. Never use a stale preflight after
  // prolonged dispatcher contention.
  static constexpr uint32_t kTxTimeoutMs = 50;
  static constexpr uint32_t kPreflightTimeoutMs = 3000;
  bool contextConflicts(const Frame& frame, const Snapshot& base) const {
    if (frame.size < 10 || frame.size > kMaxFrame) return false;
    const auto opcode = frame.bytes[6];
    if ((opcode == 0x72 || opcode == 0x74) && (frame.bytes[7] >> 4) == base.localPart) {
      // An add or delete can invalidate every subsequent event index.
      if (state() != DeviceState::Verifying) return true;
      if (opcode == 0x74)
        return tx_->operation()!=DeviceField::Delete || frame.size!=10 || frame.bytes[8]!=index_ ||
               frame.bytes[7]!=(base.localPart<<4);
      if (tx_->operation()!=DeviceField::Add || frame.size!=18 || frame.bytes[8]!=0 ||
          frame.bytes[7]!=(base.localPart<<4)) return true;
      for (unsigned i=0;i<8;++i) if (frame.bytes[9+i]!=tx_->after()[i]) return true;
      return false;
    }
    Frame normalized = frame;
    // Parameter Change notifications use 0x73 where the event read uses 0x75.
    if (normalized.bytes[6] == 0x73) normalized.bytes[6] = 0x75;
    const Address addr{normalized.bytes[6], normalized.bytes[7], normalized.bytes[8]};
    Address slot{}, steps{}, event{};
    if (!slotAddress(base.globalPart, slot) || !stepsAddress(base.globalPart, base.slot, steps) ||
        !eventAddress(base.localPart, index_, event)) return true;
    const bool eventForPart = addr.high == 0x75 && addr.middle == (base.localPart << 4);
    if (!(addr == statusAddress()) && !(addr == projectAddress()) &&
        !(addr == modeAddress()) && !(addr == slot) && !(addr == steps) && !eventForPart)
      return false;
    const auto reply = decodeReply(normalized, addr);
    if (reply.kind == ReplyKind::Foreign) return false;
    if (reply.kind == ReplyKind::Error || reply.kind == ReplyKind::Unsupported) return true;
    if (eventForPart) {
      const unsigned index = addr.low;
      if (state() == DeviceState::Verifying && tx_->operation() == EditField::Length) {
        if (reply.kind == ReplyKind::End) return index < base.count;
        return reply.kind != ReplyKind::Note || index >= base.count || reply.data != base.raw[index];
      }
      if (state() == DeviceState::Verifying && tx_->operation() >= EditField::Move) {
        const auto op = tx_->operation();
        const unsigned count = base.count + (op==DeviceField::Add) - (op==DeviceField::Delete);
        if (reply.kind==ReplyKind::End) return index<count;
        if (index>=count || reply.kind!=ReplyKind::Note) return true;
        if (op!=DeviceField::Delete && reply.data==tx_->after()) return false;
        for (unsigned i=0; i<base.count; ++i)
          if ((op==DeviceField::Add || i!=index_) && reply.data==base.raw[i]) return false;
        return true;
      }
      if (reply.kind == ReplyKind::End) return index < base.count;
      if (reply.kind != ReplyKind::Note) return false;
      if (index >= base.count) return true;
      const auto& expected = state() == DeviceState::Verifying && index == index_
                                 ? tx_->after() : base.raw[index];
      return reply.data != expected;
    }
    if (reply.kind != ReplyKind::Value) return false;
    const unsigned value = reply.size == 2 ? reply.data[0] * 128u + reply.data[1] : reply.data[0];
    if (addr == statusAddress()) return value != 0;
    if (addr == projectAddress()) return value != base.project;
    if (addr == modeAddress()) return value != base.mode;
    if (addr == slot) return value != base.slot;
    if (tx_->operation() == DeviceField::Length && state() == DeviceState::Verifying)
      return value != base.steps && value != lengthTarget_;
    return value != base.steps;
  }
  bool probing() const { return tx_ && tx_->state() == DeviceState::AwaitRelease; }
  static EditContext context(const Snapshot& s, int32_t origin) {
    return {true, true, true, true, s.project, s.usbGeneration, s.globalPart,
            s.localPart, s.slot, s.mode, s.steps, 1, 16383, origin};
  }
  bool beginPull(const Snapshot& s, uint32_t now) {
    return session_.beginPull({true, true, true, true, s.localPart, false, s.localPart == 3}, s.usbGeneration, now);
  }

  Session& session_;
  std::optional<EditTransaction> tx_;
  SnapshotHandle base_{};
  uint32_t last_{}, preflightStart_{};
  int32_t origin_{};
  Address probe_{};
  uint16_t lengthTarget_{};
  uint8_t index_{};
  bool started_{}, outstanding_{};
};
}  // namespace seqtrak
#endif
