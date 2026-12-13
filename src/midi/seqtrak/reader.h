#pragma once
#include "config.h"
#include <atomic>
#include "read_link.h"
#include "session.h"
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
#include "device_edit.h"
#endif

namespace seqtrak {

// One UI consumer and one dispatcher. Publishing a new command gives the
// previous snapshot back to the dispatcher. Only the UI may post commands.
class Reader {
 public:
  explicit Reader(PullConfig capabilities
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
                  , uint32_t editPermissions = 0
#endif
                  )
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
                  : editPermissions_(editPermissions & 0x3ffffu), capabilities_(capabilities)
#else
                  : capabilities_(capabilities)
#endif
                  {}
  bool request(uint8_t part) {
    if (part > 2 || command_.load(std::memory_order_acquire)) return false;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (editUnknown() && part != editPart_) return false;
#endif
    command_.store(part + 1, std::memory_order_release);
    return true;
  }
  bool requestDrum(uint8_t lane) {
    if (lane >= kDrumLanes || command_.load(std::memory_order_acquire)) return false;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (editUnknown()) return false;
#endif
    command_.store(kDrumRead + lane, std::memory_order_release);
    return true;
  }
  void close() {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    const auto previous = command_.exchange(kClose, std::memory_order_acq_rel);
    if (previous == kApply || previous == kCancel) {
      uint8_t pending = 0;
      // Do not overwrite UNKNOWN if the dispatcher completed concurrently.
      editResult_.compare_exchange_strong(pending, 2, std::memory_order_acq_rel);
    }
#else
    command_.store(kClose, std::memory_order_release);
#endif
  }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  bool applyEdit(uint32_t revision, uint8_t index, DeviceField field, int delta,
                 int origin = 0) {
    if (command_.load(std::memory_order_acquire) || status() != SessionState::Ready ||
        delta < -127 || delta > (field == DeviceField::Add ? 128 : 127) || !delta || origin < 0 || origin >= 120) return false;
    const Snapshot* base = view();
    if (!base || base->revision != revision || base->localPart > 2 ||
        static_cast<unsigned>(field) > 5 ||
        !(editPermissions_ & (1u << (base->localPart * 3u + static_cast<unsigned>(field) + (field >= DeviceField::Move ? 6u : 0u)))))
      return false;
    editPart_ = base->localPart;
    editProject_ = base->project;
    editSlot_ = base->slot;
    editRevision_ = revision;
    editIndex_ = index;
    editField_ = field;
    editDelta_ = delta;
    editOrigin_ = origin;
    editResult_.store(0, std::memory_order_relaxed);
    command_.store(kApply, std::memory_order_release);
    return true;
  }
  void cancelEdit() { command_.store(kCancel, std::memory_order_release); }
  bool editFinished() const { return editResult_.load(std::memory_order_acquire) != 0; }
  bool editSucceeded() const { return editResult_.load(std::memory_order_acquire) == 1; }
  bool editUnknown() const { return editResult_.load(std::memory_order_acquire) == 3; }
  uint8_t unknownPart() const { return editPart_; }
  uint8_t unknownProject() const { return editProject_; }
  uint8_t unknownSlot() const { return editSlot_; }
#endif
  SessionState status() const {
    if (command_.load(std::memory_order_acquire)) return SessionState::Reading;
    return state_.load(std::memory_order_acquire);
  }
  Address lastRequest() const {
    const auto a = lastRequest_.load(std::memory_order_relaxed);
    return {uint8_t(a >> 16), uint8_t(a >> 8), uint8_t(a)};
  }
  uint16_t progress() const { return progress_.load(std::memory_order_relaxed); }
  const Snapshot* view() const {
    return status() == SessionState::Ready && published_ && !published_->isDrum() ? published_ : nullptr;
  }
  const Snapshot* drumView() const {
    return status() == SessionState::Ready && published_ && published_->isDrum() ? published_ : nullptr;
  }

  // Everything below runs on the dispatcher. Invalidation hides but never
  // mutates a published buffer until the UI relinquishes it.
  bool takeRefresh() { return refresh_.exchange(false); }
  bool engaged() const {
    return active_ || link_.busy() || command_.load(std::memory_order_acquire)
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        || failed_
#endif
        ;
  }
  bool partial() const {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (failed_ || edit_.partial()) return true;
#endif
    return link_.partial();
  }
  const ReadLink::Diagnostics& diagnostics() const { return link_.diagnostics(); }
  void invalidate() {
    if (!active_) return;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (edit_.active()) {
      if (edit_.partial()) failed_ = true;
      edit_.fail();
      editResult_.store(edit_.state() == DeviceState::Unknown ? 3 : 2, std::memory_order_release);
    } else if (edit_.state() == DeviceState::Verified) {
      editResult_.store(1, std::memory_order_release);
    } else if (edit_.state() == DeviceState::Unknown) {
      // RX may already have failed the transaction before Start/disconnect
      // invalidates the reader in this same dispatcher iteration.
      editResult_.store(3, std::memory_order_release);
    } else if (edit_.state() == DeviceState::Stale &&
               editResult_.load(std::memory_order_relaxed) == 0) {
      editResult_.store(2, std::memory_order_release);
    }
#endif
    active_ = false;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    rxWhileSending_ = false;
#endif
    if (session_.state() == SessionState::Reading) quiet_ = true;
    session_.cancel();
    link_.cancel();
    state_.store(SessionState::Stale, std::memory_order_release);
  }
  void receive(const Packet& packet, uint32_t now, uint32_t generation) {
    if ((packet.bytes[0] >> 4) != 0) return;
    // Once a request is abandoned, drain its late replies for one timeout.
    // Unrelated device notifications must not extend this pause forever.
    if (quiet_ || !active_) return;
    lastRx_ = now;
    const bool ready = published_ && session_.state() == SessionState::Ready;
    // A step notification can arrive while a different step request is still
    // being sent. Discard the incomplete lane instead of mixing two revisions.
    if ((ready || drumLane_ < kDrumLanes) && updates_.consume(packet)==AssembleResult::Complete) {
      const auto& f=updates_.frame();
      const auto& b=f.bytes;
      if (f.size>=10 && b[1]==0x43 && b[2]==0x10 && b[3]==0x7f && b[4]==0x1c && b[5]==0x0c) {
        const bool changedHit = drumLane_ < kDrumLanes && b[6]==0x70 &&
                                (b[7]&15)==drumLane_ && b[7]<0x30;
        if (!ready && changedHit) { invalidate(); return; }
        if (ready) {
          Address slot{}, steps{};
          slotAddress(published_->globalPart,slot);
          stepsAddress(published_->globalPart,published_->slot,steps);
          const Address a{b[6],b[7],b[8]};
          const bool event = b[6]>=0x72 && b[6]<=0x74 && (b[7]>>4)==published_->localPart;
          const bool type = published_->isDrum() && a==drumTypeAddress(drumLane_);
          if (event || changedHit) {
            refresh_.store(true);
          } else if (type || a==slot || a==steps || a==projectAddress() || a==modeAddress()) {
            const auto expected = type ? 1 : a==slot ? published_->slot : a==steps ? published_->steps :
                                  a==projectAddress() ? published_->project : published_->mode;
            const auto value = decodeReply(f, a);
            if (value.kind==ReplyKind::Value &&
                (value.size==2 ? value.data[0]*128+value.data[1] : value.data[0]) != expected)
              refresh_.store(true);
          }
        }
      }
    }
    if (ready) return;
#ifndef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (link_.busy()) return;
#else
    if (link_.busy() && !edit_.active()) return;
    if (link_.busy()) rxWhileSending_ = true;
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (!edit_.active() && session_.state() != SessionState::Reading) return;
#else
    if (session_.state() != SessionState::Reading) return;
#endif
    auto result = link_.receive(packet, now
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
                                , edit_.active()
#endif
                                );
    if (result == AssembleResult::Complete) {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      if (edit_.active()) {
        const bool hadPartial = edit_.partial();
        if (rxWhileSending_) edit_.observe(link_.frame(), generation);
        else edit_.onFrame(link_.frame(), generation, now);
        rxWhileSending_ = false;
        if (hadPartial && edit_.state() == DeviceState::Unknown) failed_ = true;
      } else
#endif
      session_.onFrame(link_.frame(), generation, now);
      progress_.store(session_.progress(), std::memory_order_relaxed);
    } else if (result != AssembleResult::None) {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      if (edit_.active()) {
        if (edit_.partial()) failed_ = true;
        rxWhileSending_ = false;
        edit_.fail();
      } else
#endif
      session_.transportFailed();
    }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    else if ((packet.bytes[0] & 0x0f) >= 5 && (packet.bytes[0] & 0x0f) <= 7) {
      rxWhileSending_ = false;
    }
#endif
  }
  // A missed seqlock sample during an audio block publication is not PLAY.
  // Pause TX until a fresh STOP is available. Persistent misses fail closed
  // within the fragment deadline, without reusing a previous STOP.
  template <class Sink>
  void serviceStopped(uint32_t now, uint32_t generation, bool connected,
                      bool enabled, bool idle, bool missed, bool stopped, Sink send) {
    if (missed && connected && enabled) {
      if (generation != generation_) resetConnection(generation);
      if (!waitingForClock_) clockMissSince_ = now;
      waitingForClock_ = true;
      if (now - clockMissSince_ < 20) return;
    } else {
      waitingForClock_ = false;
    }
    service(now,generation,connected,enabled && !missed && stopped,idle,send);
  }
  template <class Sink>
  void service(uint32_t now, uint32_t generation, bool connected, bool permitted, bool idle,
               Sink send) {
    if (!connected || generation != generation_) resetConnection(generation);
    if (!permitted) invalidate();
    if (quiet_ && now - lastRx_ >= Session::kTimeoutMs) quiet_ = false;
    const auto cmd = command_.load(std::memory_order_acquire);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (cmd == kApply) {
      const auto* base = published_;
      published_ = nullptr;
      state_.store(SessionState::Reading, std::memory_order_release);
      if (!active_ || !connected || !permitted || !base || base->usbGeneration != generation || base->revision != editRevision_ ||
          !edit_.start(*base, editIndex_, editField_, editDelta_, now, editOrigin_)) {
        if (active_ && base && base->usbGeneration == generation) published_ = base;
        state_.store(published_ ? SessionState::Ready : SessionState::Stale, std::memory_order_release);
        editResult_.store(2, std::memory_order_release);
      }
      auto expected = cmd;
      command_.compare_exchange_strong(expected, 0, std::memory_order_release);
    } else
    if (cmd == kCancel) {
      invalidate();
      // A queued APPLY may have been replaced by CANCEL before service.
      // Preserve UNKNOWN if a previous failure has already published it.
      if (editResult_.load(std::memory_order_relaxed) == 0)
        editResult_.store(2, std::memory_order_release);
      auto expected = cmd;
      command_.compare_exchange_strong(expected, 0, std::memory_order_release);
    } else
#endif
    if (cmd) {
      updates_.reset();
      refresh_.store(false);
      if (active_) lastRx_ = now;
      invalidate();
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      if (!edit_.active()) edit_.reset();
#endif
      if (session_.snapshot(session_.published())) {
        session_.release(session_.published());
        published_ = nullptr;
      }
      progress_.store(0, std::memory_order_relaxed);
      lastRequest_.store(0, std::memory_order_relaxed);
      auto initial = SessionState::Idle;
      if (cmd != kClose) {
        initial = SessionState::TransportError;
        if (connected && permitted && !failed_ && !link_.busy()) {
          auto config = capabilities_;
          config.drums = cmd >= kDrumRead;
          config.localPart = config.drums ? cmd - kDrumRead : cmd - 1;
          drumLane_ = config.drums ? config.localPart : kDrumLanes;
          active_ = session_.beginPull(config, generation, now);
          initial = session_.state();
        }
      }
      state_.store(initial, std::memory_order_release);
      auto expected = cmd;
      // A concurrent Close must survive this acknowledgement.
      command_.compare_exchange_strong(expected, 0, std::memory_order_release);
    }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (active_ && !published_ && !link_.busy() && edit_.active()) {
      if (edit_.state() == DeviceState::Sending) {
        Packet packet{};
        const bool hadPartial = edit_.partial();
        if (!link_.receiving() && (idle || hadPartial) && edit_.nextPacket(now, packet) && send(packet))
          edit_.acceptPacket(now);
        else
          (void)edit_.poll(now);
        if (hadPartial && !edit_.active() && edit_.state() != DeviceState::Verified)
          failed_ = true;
      } else {
        const auto q = edit_.poll(now);
        if (q.send && !link_.enqueue(q.frame, now)) edit_.fail();
      }
    }
    if (active_ && !published_ && !edit_.active() &&
        edit_.state() != DeviceState::Idle) {
      const bool ok = edit_.state() == DeviceState::Verified;
      published_ = ok ? session_.snapshot(session_.published()) : nullptr;
      state_.store(ok && published_ ? SessionState::Ready : SessionState::Stale,
                   std::memory_order_release);
      editResult_.store(ok && published_ ? 1 : edit_.state() == DeviceState::Unknown ? 3 : 2, std::memory_order_release);
      // The terminal outcome is now published. Do not reuse it for the next edit.
      edit_.reset();
      if (!ok) { active_ = false; quiet_ = true; lastRx_ = now; }
    }
#endif
    if (active_ && !published_ && !link_.busy() && !quiet_
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        && !edit_.active() && edit_.state() == DeviceState::Idle
#endif
        ) {
      if (idle || session_.waiting()) {
        const auto next = session_.poll(now);
        if (next.send) {
          const auto& b = next.frame.bytes;
          lastRequest_.store((uint32_t(b[6])<<16) | (uint32_t(b[7])<<8) | b[8],
                             std::memory_order_relaxed);
          if (!link_.enqueue(next.frame, now)) session_.transportFailed();
        }
      }
      const auto state = session_.state();
      if (state == SessionState::Ready) {
        published_ = session_.snapshot(session_.published());
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        // Only a fresh read of the affected project, part and pattern resolves UNKNOWN.
        if (published_ && editUnknown()) {
          if (published_->project == editProject_ && published_->localPart == editPart_ &&
              published_->slot == editSlot_) {
            editResult_.store(0, std::memory_order_release);
          } else {
            published_ = nullptr;
            active_ = false;
            state_.store(SessionState::Stale, std::memory_order_release);
            return;
          }
        }
#endif
      } else if (state != SessionState::Reading) {
        active_ = false;
        quiet_ = true;
        lastRx_ = now;
      }
      state_.store(state, std::memory_order_release);
    }
    const bool readPartial = link_.partial();
    if (link_.busy() && !link_.service(now, [&](const Packet& p) {
          return (idle || link_.partial()) && send(p);
        })) {
      failed_ = readPartial;
      invalidate();
      state_.store(SessionState::TransportError, std::memory_order_release);
    }
  }

 private:
  void resetConnection(uint32_t generation) {
    invalidate();
    link_.reset();
    generation_ = generation;
    failed_ = quiet_ = waitingForClock_ = false;
  }
  static constexpr uint8_t kClose = 4, kDrumRead = 0x10;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  static constexpr uint8_t kApply = 5, kCancel = 6;
  std::atomic<uint8_t> editResult_{0};
  uint32_t editRevision_{};
  uint32_t editPermissions_{};
  uint8_t editIndex_{}, editPart_{}, editProject_{}, editSlot_{};
  DeviceField editField_{DeviceField::Gate};
  int editDelta_{}, editOrigin_{};
  bool rxWhileSending_{};
#endif
  std::atomic<uint8_t> command_{0};
  std::atomic<uint16_t> progress_{0};
  std::atomic<uint32_t> lastRequest_{0};
  std::atomic<SessionState> state_{SessionState::Idle};
  const Snapshot* published_{};
  Session session_;
  ReadLink link_;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  DeviceEdit edit_{session_};
#endif
  uint8_t drumLane_{kDrumLanes};
  Assembler updates_{0};
  std::atomic<bool> refresh_{false};
  PullConfig capabilities_;
  uint32_t generation_{};
  uint32_t lastRx_{};
  uint32_t clockMissSince_{};
  bool active_{}, failed_{}, quiet_{}, waitingForClock_{};
};

static_assert(sizeof(Reader) < 3072, "reserve at least 1 KiB for UI state");
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
// One dispatcher and one pair of snapshots for synth editing and drum reads.
inline Reader& deviceReader() {
  static Reader instance({true, true, true, true, 0}
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
                         , 0x3ffffu
#endif
                         );
  return instance;
}
#endif
}  // namespace seqtrak
