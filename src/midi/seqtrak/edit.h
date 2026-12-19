#pragma once
#include "config.h"
// Only explicitly opted-in builds contain the change-frame encoder.
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
#include "session.h"
#include "pattern_length.h"
#include <algorithm>
#include <array>
#include <cstdint>

namespace seqtrak {
enum class EditField : uint8_t { Gate, Pitch, Velocity, Move, Add, Delete, Length };
enum class PreviewError : uint8_t {
  Ok = 0,
  InvalidContext,
  MaxNotes,
  OutOfBounds,
  EndOfCycle,
  SamePitchOverlap,
  DifferentPitchOverlap,
  ValueRange,
  BadEvent,
};
struct InsertDefaults {
  uint8_t pitch{60};
  uint8_t velocity{100};
  uint8_t releaseVelocity{64};
  uint16_t gate{120};
  uint8_t timeOffset{};
};
struct EditCapabilities {
  bool enabled[4][7]{};
  bool overlapDifferentPitches{};
};
struct EditContext {
  bool projectKnown{}, stopped{}, originKnown{}, singleEditor{};
  uint64_t projectToken{};
  uint32_t usbGeneration{};
  uint8_t globalPart{}, localPart{}, slot{}, mode{};
  uint16_t steps{}, minGate{}, maxGate{};
  int32_t origin{};
};
struct EventRef {
  uint32_t sessionId{}, revision{};
  uint8_t index{};
};
enum class EditState {
  Idle,
  Draft,
  Checking,
  AwaitRelease,
  Sending,
  Verifying,
  Verified,
  Stale,
  Unknown
};

// All snapshots are owned by Session. The caller pins the original handle
// until verification finishes, and releases each comparison slot before Pull.
// Every method runs on the same thread as Session; do not release a pinned slot.
class EditTransaction {
 public:
  explicit EditTransaction(Session& session) : session_(session) {}
  EditField operation() const { return field_; }
  EditState state() const { return state_; }
  const std::array<uint8_t, 8>& before() const { return before_; }
  const std::array<uint8_t, 8>& after() const { return after_; }
  InsertDefaults insertDefaults() const { return insert_; }
  static PreviewError previewDetailed(const Snapshot& s, uint8_t index, EditField field,
                                      int32_t delta, const EditContext& context,
                                      bool allowDifferent, std::array<uint8_t, 8>& candidate,
                                      InsertDefaults insert = {},
                                      uint16_t gateStepTicks = 120) {
    if (gateStepTicks == 0 || gateStepTicks > 120) return PreviewError::InvalidContext;
    if (index > s.count || (index == s.count && field != EditField::Add) || s.count > 127 ||
        static_cast<unsigned>(field) > 5 || !validContext(s, context) || !s.steps ||
        s.steps > 128)
      return PreviewError::InvalidContext;
    const bool fresh = index == s.count;
    if (field == EditField::Add) {
      if (s.count >= 127) return PreviewError::MaxNotes;
      if (!delta) return PreviewError::InvalidContext;
    }
    if (fresh) {
      if (delta < 1 || delta > s.steps) return PreviewError::InvalidContext;
      if (insert.timeOffset >= 120 || insert.pitch > 127 || insert.velocity < 1 || insert.velocity > 127 ||
          insert.releaseVelocity > 127 || insert.gate < 1 || insert.gate > 16383 ||
          insert.gate < context.minGate || insert.gate > context.maxGate)
        return PreviewError::ValueRange;
      candidate = {0,
                   0,
                   0,
                   insert.pitch,
                   insert.velocity,
                   insert.releaseVelocity,
                   static_cast<uint8_t>(insert.gate / 128),
                   static_cast<uint8_t>(insert.gate % 128)};
    } else {
      candidate = s.raw[index];
    }
    for (auto b : candidate)
      if (b > 127) return PreviewError::BadEvent;
    if (candidate[2] != 0 || candidate[4] == 0) return PreviewError::BadEvent;
    if (field == EditField::Delete)
      return delta == 1 ? PreviewError::Ok : PreviewError::BadEvent;
    if (field == EditField::Move || field == EditField::Add) {
      // Move: delta is in Yamaha ticks (120 per 1/16 step). Add: delta is the cell.
      int64_t time = 0;
      if (fresh) time = context.origin + (delta - 1) * 120LL + insert.timeOffset;
      else time = candidate[0] * 128 + candidate[1] +
               (field == EditField::Move ? int64_t(delta) : int64_t(delta) * 120);
      if (time < 0 || time > 16383) return PreviewError::ValueRange;
      candidate[0] = static_cast<uint8_t>(time / 128);
      candidate[1] = static_cast<uint8_t>(time % 128);
      if (field == EditField::Add) index = s.count;
    } else if (field == EditField::Gate) {
      const int64_t gate = static_cast<int64_t>(candidate[6]) * 128 + candidate[7] +
                           static_cast<int64_t>(delta) * gateStepTicks;
      if (gate < context.minGate || gate > context.maxGate || gate < 1 || gate > 16383)
        return PreviewError::ValueRange;
      candidate[6] = static_cast<uint8_t>(gate / 128);
      candidate[7] = static_cast<uint8_t>(gate % 128);
    } else {
      const unsigned offset = field == EditField::Pitch ? 3 : 4;
      const int64_t value = static_cast<int64_t>(candidate[offset]) + delta;
      if (value < (field == EditField::Pitch ? 0 : 1) || value > 127)
        return PreviewError::ValueRange;
      candidate[offset] = static_cast<uint8_t>(value);
    }
    return safeGeometryDetailed(s, index, candidate, context, allowDifferent);
  }
  static bool preview(const Snapshot& s, uint8_t index, EditField field, int32_t delta,
                      const EditContext& context, bool allowDifferent,
                      std::array<uint8_t, 8>& candidate) {
    return previewDetailed(s, index, field, delta, context, allowDifferent, candidate) ==
           PreviewError::Ok;
  }
  bool stage(SnapshotHandle handle, EventRef ref, EditField field, int32_t delta,
             const EditCapabilities& caps, const EditContext& context,
             InsertDefaults insert = {}, uint16_t gateStepTicks = 120) {
    if (state_ != EditState::Idle && state_ != EditState::Draft) return false;
    const Snapshot* s = session_.snapshot(handle);
    const unsigned f = static_cast<unsigned>(field);
    if (!s || session_.state() != SessionState::Ready || !isPublished(handle) || f > 6 ||
        s->localPart > 3 || !caps.enabled[s->localPart][f] || !validContext(*s, context) ||
        ref.sessionId != s->sessionId || ref.revision != s->revision || ref.index > s->count ||
        s->count > 127 || s->steps == 0 || s->steps > 128)
      return false;
    // A draft is tied to one event and field; each delta is relative to the original.
    if (state_ == EditState::Draft &&
        (handle.slot != base_.slot || handle.revision != base_.revision ||
         ref.index != ref_.index || field != field_ || !sameContext(context_, context)))
      return false;
    std::array<uint8_t, 8> candidate{};
    if (field == EditField::Length) {
      if (delta < 1 || delta > 128 ||
          previewPatternLength(*s, uint16_t(delta), context.origin) != LengthPreviewError::Ok ||
          uint16_t(delta) == s->steps) return false;
    } else if (previewDetailed(*s, ref.index, field, delta, context, caps.overlapDifferentPitches,
                               candidate, insert, gateStepTicks) != PreviewError::Ok) return false;
    if (field != EditField::Delete && field != EditField::Add && field != EditField::Length && candidate == s->raw[ref.index]) {
      state_ = EditState::Idle;
      return true;
    }
    base_ = handle;
    ref_ = ref;
    field_ = field;
    insert_ = insert;
    before_ = {};
    if (ref.index < s->count) before_ = s->raw[ref.index];
    after_ = candidate;
    lengthTarget_ = field == EditField::Length ? uint16_t(delta) : 0;
    context_ = context;
    state_ = EditState::Draft;
    return true;
  }
  bool confirm() {
    if (state_ != EditState::Draft || !session_.snapshot(base_) ||
        session_.state() != SessionState::Ready || !isPublished(base_))
      return false;
    state_ = EditState::Checking;
    return true;
  }
  bool checkSnapshot(SnapshotHandle h, const EditContext& c) {
    if (state_ != EditState::Checking) return false;
    const Snapshot* base = session_.snapshot(base_);
    const Snapshot* check = session_.snapshot(h);
    if (!base || !check || session_.state() != SessionState::Ready || !isPublished(h) ||
        h.slot == base_.slot || check->sessionId == base->sessionId || !sameContext(context_, c) ||
        !validContext(*check, c) || !sameSnapshot(*base, *check, false)) {
      state_ = EditState::Stale;
      return false;
    }
    checked_ = h;
    state_ = EditState::AwaitRelease;
    return true;
  }
  // Context and the event must be freshly read immediately before the first packet.
  bool authorizeSend(const EditContext& c, const std::array<uint8_t, 8>& event, uint32_t nowMs) {
    if (state_ != EditState::AwaitRelease) return false;
    const Snapshot* base = session_.snapshot(base_);
    if (!base || session_.state() != SessionState::Ready || session_.published().slot != 0xff ||
        session_.snapshot(checked_) || !sameContext(context_, c) || !validContext(*base, c) ||
        event != before_) {
      state_ = EditState::Stale;
      return false;
    }
    frame_ = {};
    if (field_ == EditField::Length) {
      if (!preparePatternLengthFrame(*base, lengthTarget_, c.origin, frame_)) {
        state_ = EditState::Stale;
        return false;
      }
    } else {
    frame_.bytes = {0xf0,      0x43, 0x10, 0x7f,
                    0x1c,      0x0c, 0x73, static_cast<uint8_t>(base->localPart << 4),
                    ref_.index};
    for (unsigned i = 0; i < 8; ++i) frame_.bytes[9 + i] = after_[i];
    frame_.bytes[17] = 0xf7;
    frame_.size = 18;
    if (field_ == EditField::Add) {
      frame_.bytes[6] = 0x72;
      frame_.bytes[8] = 0;
    } else if (field_ == EditField::Delete) {
      frame_.bytes[6] = 0x74;
      frame_.bytes[9] = 0xf7;
      frame_.size = 10;
    }
    }
    position_ = 0;
    started_ = false;
    sendStart_ = nowMs;
    state_ = EditState::Sending;
    return true;
  }
  // The caller owns the transport and acknowledges accepted packets. Calling it
  // repeatedly under backpressure returns the same first unaccepted packet.
  bool nextPacket(uint32_t nowMs, Packet& out) {
    if (state_ != EditState::Sending) return false;
    if (static_cast<uint32_t>(nowMs - sendStart_) >= 750) {
      fail();
      return false;
    }
    out = {};
    const std::size_t remaining = frame_.size - position_;
    const std::size_t n = remaining > 3 ? 3 : remaining;
    out.bytes[0] = static_cast<uint8_t>(remaining > 3 ? 4 : 4 + n);
    for (std::size_t i = 0; i < n; ++i) out.bytes[i + 1] = frame_.bytes[position_ + i];
    offered_ = true;
    return true;
  }
  bool acceptPacket() {
    if (state_ != EditState::Sending || !offered_) return false;
    offered_ = false;
    started_ = true;
    const std::size_t remaining = frame_.size - position_;
    position_ += remaining > 3 ? 3 : remaining;
    if (position_ == frame_.size) state_ = EditState::Verifying;
    return true;
  }
  bool verifySnapshot(SnapshotHandle h, const EditContext& c) {
    if (state_ != EditState::Verifying) return false;
    const Snapshot* base = session_.snapshot(base_);
    const Snapshot* verify = session_.snapshot(h);
    if (!base || !verify || session_.state() != SessionState::Ready || !isPublished(h) ||
        h.slot == base_.slot || verify->sessionId == base->sessionId ||
        h.revision == checked_.revision ||
        !sameContext(context_, field_ == EditField::Length ? contextWithSteps(c, context_.steps) : c) || !validContext(*verify, c) ||
        !sameSnapshot(*base, *verify, true)) {
      state_ = EditState::Unknown;
      return false;
    }
    state_ = EditState::Verified;
    return true;
  }
  void fail() {
    if (state_ == EditState::Sending)
      state_ = started_ ? EditState::Unknown : EditState::Stale;
    else if (state_ == EditState::Verifying)
      state_ = EditState::Unknown;
    else if (state_ == EditState::Draft || state_ == EditState::Checking ||
             state_ == EditState::AwaitRelease)
      state_ = EditState::Stale;
  }
  void cancel() { fail(); }

 private:
  bool isPublished(SnapshotHandle h) const {
    const auto p = session_.published();
    return p.slot == h.slot && p.revision == h.revision;
  }
  static bool validContext(const Snapshot& s, const EditContext& c) {
    return c.projectKnown && c.stopped && c.originKnown && c.singleEditor && c.minGate >= 1 &&
           c.maxGate <= 16383 && c.minGate <= c.maxGate && s.usbGeneration == c.usbGeneration &&
           s.globalPart == c.globalPart && s.localPart == c.localPart &&
           s.globalPart == 7U + s.localPart && s.localPart < 4 && s.slot == c.slot &&
           s.mode == c.mode && s.steps == c.steps;
  }
  static bool sameContext(const EditContext& a, const EditContext& b) {
    return a.projectKnown && b.projectKnown && a.projectToken == b.projectToken && a.stopped &&
           b.stopped && a.originKnown && b.originKnown && a.singleEditor && b.singleEditor &&
           a.usbGeneration == b.usbGeneration && a.globalPart == b.globalPart &&
           a.localPart == b.localPart && a.slot == b.slot && a.mode == b.mode &&
           a.steps == b.steps && a.minGate == b.minGate && a.maxGate == b.maxGate &&
           a.origin == b.origin;
  }
  static PreviewError safeGeometryDetailed(const Snapshot& s, unsigned index,
                                           const std::array<uint8_t, 8>& n,
                                           const EditContext& c, bool allowDifferent) {
    const int64_t start = static_cast<int64_t>(n[0]) * 128 + n[1] - c.origin;
    const int64_t end = start + n[6] * 128U + n[7];
    const int64_t cycle = static_cast<int64_t>(s.steps) * 120;
    if (start < 0 || start >= cycle || end <= start) return PreviewError::OutOfBounds;
    if (end > cycle) return PreviewError::EndOfCycle;
    for (unsigned i = 0; i < s.count; ++i) {
      if (i == index) continue;
      const auto& other = s.raw[i];
      for (auto b : other)
        if (b > 127) return PreviewError::BadEvent;
      if (other[2] != 0) return PreviewError::BadEvent;
      const int64_t os = static_cast<int64_t>(other[0]) * 128 + other[1] - c.origin;
      const int64_t oe = os + other[6] * 128U + other[7];
      if (os < 0 || os >= cycle || oe <= os || oe > cycle) return PreviewError::BadEvent;
      if (start < oe && os < end) {
        if (n[3] == other[3]) return PreviewError::SamePitchOverlap;
        if (!allowDifferent) return PreviewError::DifferentPitchOverlap;
      }
    }
    return PreviewError::Ok;
  }
  static EditContext contextWithSteps(EditContext c, uint16_t steps) {
    c.steps = steps;
    return c;
  }
  bool sameSnapshot(const Snapshot& a, const Snapshot& b, bool changed) const {
    if (changed && field_ == EditField::Length) return verifyPatternLengthSnapshot(a, b, lengthTarget_);
    if (a.project != b.project || a.usbGeneration != b.usbGeneration ||
        a.globalPart != b.globalPart ||
        a.localPart != b.localPart || a.slot != b.slot || a.mode != b.mode || a.steps != b.steps ||
        a.count > 127 || b.count > 127)
      return false;
    if (changed && field_ >= EditField::Move) {
      // Yamaha can reorder events by onset. Consume each matching row once.
      bool used[127]{};
      auto match = [&](const auto& note) {
        for (unsigned j=0; j<b.count; ++j)
          if (!used[j] && b.raw[j]==note) { used[j]=true; return true; }
        return false;
      };
      if (b.count != a.count + (field_==EditField::Add) - (field_==EditField::Delete)) return false;
      for (unsigned i=0; i<a.count; ++i)
        if ((field_==EditField::Add || i!=ref_.index) && !match(a.raw[i])) return false;
      return field_==EditField::Delete || match(after_);
    }
    if (a.count != b.count) return false;
    for (unsigned i = 0; i < a.count; ++i)
      if (b.raw[i] != (changed && i == ref_.index ? after_ : a.raw[i])) return false;
    return true;
  }
  Session& session_;
  SnapshotHandle base_{}, checked_{};
  EventRef ref_{};
  EditContext context_{};
  std::array<uint8_t, 8> before_{}, after_{};
  Frame frame_{};
  std::size_t position_{};
  uint32_t sendStart_{};
  uint16_t lengthTarget_{};
  EditField field_{EditField::Gate};
  EditState state_{EditState::Idle};
  InsertDefaults insert_{};
  bool started_{}, offered_{};
};
#ifdef SEQTRAK_EDIT_SIMULATOR
using EditSimulator = EditTransaction;
#endif
}  // namespace seqtrak
#endif
