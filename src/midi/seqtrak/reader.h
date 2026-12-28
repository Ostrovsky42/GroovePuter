#pragma once
#include "src/platform/gp_breadcrumb.h"
#include "config.h"
#include <atomic>
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
#include <variant>
#endif
#include "read_link.h"
#include "session.h"
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
#include "device_edit.h"
#include "drum_edit.h"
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
                  : editPermissions_(editPermissions & 0xfffffffu), capabilities_(capabilities)
#else
                  : capabilities_(capabilities)
#endif
                  {}
  bool request(uint8_t part) {
    GP_MARK_LIGHT(SeqtrakReader, 1);
    if (part > 3 || command_.load(std::memory_order_acquire)) return false;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (editUnknown() && (editIsDrum_ || part != editPart_)) return false;
#endif
    command_.store(part == 3 ? kSamplerRead : part + 1, std::memory_order_release);
    return true;
  }
  bool requestDrum(uint8_t lane) {
    if (lane >= kDrumLanes || command_.load(std::memory_order_acquire)) return false;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (editUnknown() && (!editIsDrum_ || lane != editPart_)) return false;
#endif
    command_.store(kDrumRead + lane, std::memory_order_release);
    return true;
  }
  void close() {
    GP_MARK_LIGHT(SeqtrakReader, 2);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    const auto previous = command_.exchange(kClose, std::memory_order_acq_rel);
    if (previous == kApply || previous == kDrumApply || previous == kCancel) {
      uint8_t pending = 0;
      // Do not overwrite UNKNOWN if the dispatcher completed concurrently.
      editResult_.compare_exchange_strong(pending, 2, std::memory_order_acq_rel);
    }
#else
    command_.store(kClose, std::memory_order_release);
#endif
  }
  uint8_t takeDrumDirtyMask() {
    return drumDirtyMask_.exchange(0, std::memory_order_acq_rel);
  }
  bool usbConnected() const {
    return usbConnected_.load(std::memory_order_acquire);
  }
  uint32_t usbGeneration() const {
    return usbGen_.load(std::memory_order_acquire);
  }
  bool wireLocked() const {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    return wireLocked_.load(std::memory_order_acquire);
#else
    return false;
#endif
  }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  // Move and Gate drafts are totals in ticks (up to a 128-step cycle); PreviewError
  // stays the authority for the actual range. Add and Length are cells.
  static bool deltaInRange(DeviceField field, int delta) {
    if (field == DeviceField::Move || field == DeviceField::Gate) return delta >= -16383 && delta <= 16383;
    if (field == DeviceField::Add || field == DeviceField::Length) return delta >= -127 && delta <= 128;
    return delta >= -127 && delta <= 127;
  }
  bool applyEdit(uint32_t revision, uint8_t index, DeviceField field, int delta,
                 int origin = 0, InsertDefaults insert = {}, uint16_t gateStepTicks = 120) {
    if (gateStepTicks == 0 || gateStepTicks > 120) return false;
    if (command_.load(std::memory_order_acquire) || editUnknown() ||
        probeWaiting_.load(std::memory_order_acquire) ||
        status() != SessionState::Ready ||
        !deltaInRange(field, delta) || !delta || origin < 0 || origin >= 120) return false;
    const Snapshot* base = view();
    if (!base || base->revision != revision || base->localPart > 3 ||
        static_cast<unsigned>(field) > 6 ||
        !(editPermissions_ & (1u << (field == DeviceField::Length ? 24u + base->localPart : base->localPart == 3 ? 18u + static_cast<unsigned>(field) : base->localPart * 3u + static_cast<unsigned>(field) + (field >= DeviceField::Move ? 6u : 0u)))))
      return false;
    editIsDrum_ = false;
    editPart_ = base->localPart;
    editProject_ = base->project;
    editSlot_ = base->slot;
    editRevision_ = revision;
    editIndex_ = index;
    editField_ = field;
    editDelta_ = delta;
    editOrigin_ = origin;
    editInsert_ = insert;
    editGateStepTicks_ = gateStepTicks;
    editResult_.store(0, std::memory_order_relaxed);
    command_.store(kApply, std::memory_order_release);
    return true;
  }
  bool applyDrumEdit(const DrumEditRequest& req) {
    if (!permittedDrumEdit(req)) return false;
    // A consumed command no longer occupies the mailbox. Its transaction
    // still owns the reader through the final readback.
    if (status() == SessionState::Reading || editUnknown() ||
        probeWaiting_.load(std::memory_order_acquire) ||
        req.lane >= kDrumLanes || req.slot > 5 || req.steps < 1 ||
        req.steps > 128 || req.step >= req.steps) {
      return false;
    }
    drumEditReq_ = req;
    editResult_.store(0, std::memory_order_relaxed);
    drumLockReadFailed_.store(false, std::memory_order_relaxed);
    command_.store(kDrumApply, std::memory_order_release);
    return true;
  }
  void cancelEdit() { command_.store(kCancel, std::memory_order_release); }
  bool editFinished() const { return editResult_.load(std::memory_order_acquire) != 0; }
  bool editSucceeded() const { return editResult_.load(std::memory_order_acquire) == 1; }
  bool editUnknown() const { return editResult_.load(std::memory_order_acquire) == 3; }
  bool editLocked() const { return editResult_.load(std::memory_order_acquire) == 4; }
  uint8_t editOutcomeCode() const { return editResult_.load(std::memory_order_acquire); }
  // Set before the Refused code is published; valid once editFinished().
  bool drumLockReadFailed() const { return drumLockReadFailed_.load(std::memory_order_acquire); }
  // The last target read. Code 4 on Delete pins the hit awaiting confirmation.
  const std::array<uint8_t, 8>& drumEditReadback() const { return drumEditReadback_; }
  bool unknownIsDrum() const { return editIsDrum_; }
  uint8_t unknownPart() const { return editPart_; }
  uint8_t unknownProject() const { return editProject_; }
  uint8_t unknownSlot() const { return editSlot_; }
#else
  bool editUnknown() const { return false; }
  bool unknownIsDrum() const { return false; }
  uint8_t unknownPart() const { return 0; }
  uint8_t unknownProject() const { return 0; }
  uint8_t unknownSlot() const { return 0; }
#endif
  SessionState status() const {
    if (command_.load(std::memory_order_acquire)) return SessionState::Reading;
    return state_.load(std::memory_order_acquire);
  }
  // The SEQTRAK reported PLAY when the last read stopped. Valid while status() is Stale.
  bool devicePlaying() const { return devicePlaying_.load(std::memory_order_acquire); }
  // Set while the status poll gets no answer; the UI then falls back to STALE.
  bool probeLost() const { return probeLost_.load(std::memory_order_acquire); }
  // UI side. On only while the STOP SEQTRAK notice is shown; the dispatcher
  // then polls the status about once a second and nothing else.
  void setStatusWatch(bool on) { watch_.store(on, std::memory_order_release); }
  // True once after a poll found the device stopped. The UI then starts a normal read.
  // A stop only counts while the lane is Stale: a late stop never re-reads a Ready lane.
  bool takeDeviceStopped() {
    const bool seen = stopSeen_.exchange(false, std::memory_order_acq_rel);
    return seen && state_.load(std::memory_order_acquire) == SessionState::Stale;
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
    // A probe waits for its reply with an idle link; the dispatcher must still
    // deliver that SysEx to receive().
    return active_ || quiet_ || link_.busy() || probeWaiting_ || readTerminate_ ||
           command_.load(std::memory_order_acquire)
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        || failed_
#endif
        ;
  }
  bool partial() const {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (failed_ || editPartial()) return true;
#endif
    return readTerminate_ || link_.partial();
  }
  bool sysexFrameActive() const {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (editPartial()) return true;
#endif
    return readTerminate_ || link_.partial();
  }
  bool sysexTransferActive() const {
    if (command_.load(std::memory_order_acquire) != 0) return true;
    if (quiet_ || readTerminate_ || link_.busy() || link_.receiving()) return true;
    if (session_.state() == SessionState::Reading) return true;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (editActive()) return true;
#endif
    return false;
  }
  const ReadLink::Diagnostics& diagnostics() const { return link_.diagnostics(); }
  void invalidate() {
    if (probeWaiting_) {
      // Terminate a partly sent probe frame with its EOX, as a read does.
      probeWaiting_ = false;
      link_.cancel();
    }
    if (!active_) return;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (auto* se = synthEdit()) {
      if (se->active()) {
        if (se->partial()) setFailed(true);
        se->fail();
        editResult_.store(se->state() == DeviceState::Unknown ? 3 : 2, std::memory_order_release);
      } else if (se->state() == DeviceState::Verified) {
        editResult_.store(1, std::memory_order_release);
      } else if (se->state() == DeviceState::Unknown) {
        editResult_.store(3, std::memory_order_release);
      } else if (se->state() == DeviceState::Stale &&
                 editResult_.load(std::memory_order_relaxed) == 0) {
        editResult_.store(2, std::memory_order_release);
      }
    } else if (auto* de = drumEdit()) {
      drumLockReadFailed_.store(de->lockReadFailed(), std::memory_order_release);
      drumEditReadback_ = de->readback();
      if (de->active()) {
        if (de->partial()) setFailed(true);
        // A reset is a USB loss or replug: the device state is not known.
        de->noteConflict();
        de->fail();
      }
      if (de->outcome() == DrumEditOutcome::Verified) {
        editResult_.store(1, std::memory_order_release);
      } else if (de->outcome() == DrumEditOutcome::Unknown) {
        editResult_.store(3, std::memory_order_release);
      } else if (de->outcome() == DrumEditOutcome::Locked) {
        editResult_.store(4, std::memory_order_release);
      } else if (de->outcome() == DrumEditOutcome::HitWrittenTimingNotApplied) {
        editResult_.store(5, std::memory_order_release);
      } else if (de->state() != DeviceState::Idle &&
                 editResult_.load(std::memory_order_relaxed) == 0) {
        editResult_.store(2, std::memory_order_release);
      }
    }
#endif
    active_ = false;
    sessionActive_ = false;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    rxWhileSending_ = false;
#endif
    if (session_.state() == SessionState::Reading) quiet_ = true;
    session_.cancel();
    link_.cancel();
    state_.store(SessionState::Stale, std::memory_order_release);
  }
  void receive(const Packet& packet, uint32_t now, uint32_t generation) {
    if (generation != generation_ || (packet.bytes[0] >> 4) != 0) return;
    if (probeWaiting_) {
      receiveProbe(packet, now);
      return;
    }
    // Once a request is abandoned, drain its late replies for one timeout.
    // Unrelated device notifications must not extend this pause forever.
    if (quiet_ || !active_) return;
    lastRx_ = now;
    const bool ready = published_ && session_.state() == SessionState::Ready;
    // Track notifications across all 7 drum lanes (both during Ready and while
    // scanning another lane) without interfering with active write TX/RX.
    if ((ready || drumContext_) &&
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        !editActive() &&
#endif
        updates_.consume(packet) == AssembleResult::Complete) {
      recordDrumNotification(updates_.frame(), ready, false);
    }
    if (ready) return;
#ifndef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (link_.busy()) return;
#else
    if (link_.busy() && !editActive()) return;
    if (link_.busy()) rxWhileSending_ = true;
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (!editActive() && session_.state() != SessionState::Reading) return;
#else
    if (session_.state() != SessionState::Reading) return;
#endif
    auto result = link_.receive(packet, now
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
                                , editActive()
#endif
                                );
    if (result == AssembleResult::Complete) {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      if (auto* se = synthEdit(); se && se->active()) {
        const bool hadPartial = se->partial();
        if (rxWhileSending_) se->observe(link_.frame(), generation);
        else se->onFrame(link_.frame(), generation, now);
        rxWhileSending_ = false;
        if (hadPartial && se->state() == DeviceState::Unknown) setFailed(true);
      } else if (auto* de = drumEdit(); de && de->active()) {
        recordDrumNotification(link_.frame(), false, true);
        const bool hadPartial = de->partial();
        if (rxWhileSending_) de->observe(link_.frame(), generation);
        else de->onFrame(link_.frame(), generation, now);
        rxWhileSending_ = false;
        if (hadPartial && de->state() == DeviceState::Unknown) setFailed(true);
      } else
#endif
      session_.onFrame(link_.frame(), generation, now);
      devicePlaying_.store(session_.devicePlaying(), std::memory_order_release);
      progress_.store(session_.progress(), std::memory_order_relaxed);
    } else if (result != AssembleResult::None) {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      if (editActive()) {
        if (editPartial()) setFailed(true);
        rxWhileSending_ = false;
        failActiveEdit();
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
  // cardputerPlaying: the Cardputer's own transport (or an external Start) plays now.
  // A seqlock miss (missed) is absorbed for 20 ms, the same window as before.
  void serviceStopped(uint32_t now, uint32_t generation, bool connected,
                      bool enabled, bool idle, bool missed, bool stopped,
                      bool cardputerPlaying, Sink send) {
    if (missed && connected && enabled) {
      if (generation != generation_) resetConnection(generation);
      if (!waitingForClock_) clockMissSince_ = now;
      waitingForClock_ = true;
      if (now - clockMissSince_ < 20) return;
    } else {
      waitingForClock_ = false;
    }
    service(now,generation,connected,enabled && !missed && stopped,idle,send,
            cardputerPlaying && !missed);
  }
  template <class Sink>
  void service(uint32_t now, uint32_t generation, bool connected, bool permitted, bool idle,
               Sink send, bool cardputerPlaying = false) {
    usbConnected_.store(connected, std::memory_order_release);
    usbGen_.store(generation, std::memory_order_release);
    if (!connected || generation != generation_) resetConnection(generation);
    if (permitted) {
      notPermittedArmed_ = false;
    } else {
      if (!notPermittedArmed_) {
        notPermittedArmed_ = true;
        notPermittedSince_ = now;
      }
      // Only a real loss clears the SEQTRAK notice: the Cardputer's own transport
      // playing (its notice wins at once), or !permitted outlasting the debounce.
      // A one-tick timeline miss keeps STOP SEQTRAK and the stop watch.
      if (cardputerPlaying ||
          static_cast<uint32_t>(now - notPermittedSince_) >= kNotPermittedDebounceMs) {
        devicePlaying_.store(false, std::memory_order_release);
      }
      invalidate();
    }
    if (quiet_ && now - lastRx_ >= Session::kTimeoutMs) quiet_ = false;
    if (readTerminate_ && connected && permitted && !failed_ && !link_.busy()
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        && !editActive()
#endif
        ) {
      // A queued ordinary message makes idle false, but partial() blocks
      // that same message until this read frame is terminated. Prioritize
      // EOX or the dispatcher can never drain the queue.
      if (send(Packet{{0x05, 0xf7, 0x00, 0x00}})) {
        readTerminate_ = false;
        quiet_ = true;
        lastRx_ = now;
      }
    }
    const auto cmd = command_.load(std::memory_order_acquire);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    // A write owns the reply path now. The probe reply, if it still comes, is
    // handled by the edit or ignored; the link itself is left untouched.
    if (cmd == kApply || cmd == kDrumApply) probeWaiting_ = false;
    if (cmd == kApply) {
      const auto* base = published_;
      published_ = nullptr;
      state_.store(SessionState::Reading, std::memory_order_release);
      auto& se = tx_.emplace<DeviceEdit>(session_);
      if (!active_ || !connected || !permitted || readTerminate_ || !base ||
          base->usbGeneration != generation || base->revision != editRevision_ ||
          !se.start(*base, editIndex_, editField_, editDelta_, now, editOrigin_, editInsert_,
                    editGateStepTicks_)) {
        tx_.emplace<std::monostate>();
        if (active_ && base && base->usbGeneration == generation) published_ = base;
        state_.store(published_ ? SessionState::Ready : SessionState::Stale, std::memory_order_release);
        editResult_.store(2, std::memory_order_release);
      }
      auto expected = cmd;
      command_.compare_exchange_strong(expected, 0, std::memory_order_release);
    } else if (cmd == kDrumApply) {
      const auto* base = published_;
      published_ = nullptr;
      editIsDrum_ = true;
      editPart_ = drumEditReq_.lane;
      editProject_ = drumEditReq_.project;
      editSlot_ = drumEditReq_.slot;
      drumContext_ = true;
      drumLane_ = drumEditReq_.lane;
      drumProject_ = drumEditReq_.project;
      state_.store(SessionState::Reading, std::memory_order_release);
      auto& de = tx_.emplace<DrumStepEdit>();
      const bool genOk = drumEditReq_.usbGeneration == 0 || drumEditReq_.usbGeneration == generation;
      if (!connected || !permitted || failed_ || readTerminate_ || link_.busy() ||
          session_.state() == SessionState::Reading || !genOk ||
          !de.start(drumEditReq_, now)) {
        tx_.emplace<std::monostate>();
        if (active_ && base && base->usbGeneration == generation) published_ = base;
        state_.store(published_ ? SessionState::Ready : SessionState::Stale, std::memory_order_release);
        editResult_.store(2, std::memory_order_release);
      } else {
        if (session_.snapshot(session_.published())) {
          session_.release(session_.published());
        }
        sessionActive_ = false;
        active_ = true;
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
      // A stop seen before a read command belongs to the state that command replaces.
      stopSeen_.store(false, std::memory_order_release);
      updates_.reset();
      refresh_.store(false);
      if (active_) lastRx_ = now;
      invalidate();
      // Keep a read command pending until the abandoned SysEx frame is closed.
      // Continue through the dispatcher so ReadLink can send its EOX.
      const bool deferRead = cmd != kClose && connected && permitted &&
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
                             !failed_ &&
#endif
                             (link_.busy() || readTerminate_);
      if (!deferRead) {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      resetInactiveEdit();
#endif
      if (session_.snapshot(session_.published())) {
        session_.release(session_.published());
        published_ = nullptr;
      }
      progress_.store(0, std::memory_order_relaxed);
      lastRequest_.store(0, std::memory_order_relaxed);
      auto initial = SessionState::Idle;
      if (cmd == kClose) {
        drumContext_ = false;
        drumLane_ = kDrumLanes;
        drumProject_ = 0xff;
        devicePlaying_.store(false, std::memory_order_release);
      } else {
        initial = SessionState::TransportError;
        const bool isDrum = cmd >= kDrumRead;
        drumContext_ = isDrum;
        drumLane_ = isDrum ? static_cast<uint8_t>(cmd - kDrumRead) : kDrumLanes;
        if (connected && permitted && !failed_ && !readTerminate_ && !link_.busy()) {
          auto config = capabilities_;
          config.drums = isDrum;
          config.localPart = isDrum ? cmd - kDrumRead : cmd == kSamplerRead ? 3 : cmd - 1;
          active_ = session_.beginPull(config, generation, now);
          sessionActive_ = active_;
          initial = session_.state();
        }
      }
      state_.store(initial, std::memory_order_release);
      auto expected = cmd;
      // A concurrent Close must survive this acknowledgement.
      command_.compare_exchange_strong(expected, 0, std::memory_order_release);
      }
    }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (auto* se = synthEdit(); active_ && !published_ && !link_.busy() && se && se->active()) {
      if (se->state() == DeviceState::Sending) {
        Packet packet{};
        const bool hadPartial = se->partial();
        if (!link_.receiving() && (idle || hadPartial) && se->nextPacket(now, packet) && send(packet))
          se->acceptPacket(now);
        else
          (void)se->poll(now);
        if (hadPartial && !se->active() && se->state() != DeviceState::Verified)
          setFailed(true);
      } else {
        const auto q = se->poll(now);
        if (q.send && !link_.enqueue(q.frame, now)) se->fail();
      }
    } else if (auto* de = drumEdit(); active_ && !published_ && !link_.busy() && de && de->active()) {
      if (de->state() == DeviceState::Sending) {
        Packet packet{};
        const bool hadPartial = de->partial();
        if (!link_.receiving() && (idle || hadPartial) && de->nextPacket(now, packet) && send(packet))
          de->acceptPacket(now);
        else
          (void)de->poll(now);
        if (hadPartial && !de->active() && de->outcome() != DrumEditOutcome::Verified)
          setFailed(true);
      } else {
        const auto q = de->poll(now);
        if (q.send && !link_.enqueueDrumProbe(q.frame, now)) de->fail();
      }
    }
    if (auto* se = synthEdit(); active_ && !published_ && se && !se->active() &&
        se->state() != DeviceState::Idle) {
      const bool ok = se->state() == DeviceState::Verified;
      published_ = ok ? session_.snapshot(session_.published()) : nullptr;
      state_.store(ok && published_ ? SessionState::Ready : SessionState::Stale,
                   std::memory_order_release);
      editResult_.store(ok && published_ ? 1 : se->state() == DeviceState::Unknown ? 3 : 2, std::memory_order_release);
      // The terminal outcome is now published. Do not reuse it for the next edit.
      tx_.emplace<std::monostate>();
      if (!ok) { active_ = false; quiet_ = true; lastRx_ = now; }
    } else if (auto* de = drumEdit(); active_ && !published_ && de && !de->active() &&
               de->state() != DeviceState::Idle) {
      const auto outcome = de->outcome();
      // 5: the hit was written, the micro timing was not applied (state known).
      const uint8_t code = outcome == DrumEditOutcome::Verified ? 1
          : outcome == DrumEditOutcome::Unknown ? 3
          : outcome == DrumEditOutcome::Locked ? 4
          : outcome == DrumEditOutcome::HitWrittenTimingNotApplied ? 5 : 2;
      drumLockReadFailed_.store(de->lockReadFailed(), std::memory_order_release);
      drumEditReadback_ = de->readback();
      editResult_.store(code, std::memory_order_release);
      tx_.emplace<std::monostate>();
      if (outcome == DrumEditOutcome::Unknown) {
        active_ = false;
        quiet_ = true;
        lastRx_ = now;
        state_.store(SessionState::Stale, std::memory_order_release);
      } else {
        state_.store(SessionState::Ready, std::memory_order_release);
      }
    }
#endif
    if (active_ && !published_ && !link_.busy() && !quiet_ && !readTerminate_ &&
        sessionActive_
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        && editIdle()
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
        sessionActive_ = false;
        published_ = session_.snapshot(session_.published());
        if (published_ && published_->isDrum()) {
          drumProject_ = published_->project;
        }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        // Only a fresh read of the affected project, part and pattern resolves UNKNOWN.
        if (published_ && editUnknown()) {
          const bool partMatch = editIsDrum_
              ? (published_->isDrum() && published_->globalPart == editPart_)
              : (!published_->isDrum() && published_->localPart == editPart_);
          if (published_->project == editProject_ && partMatch &&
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
        sessionActive_ = false;
        active_ = false;
        // An incomplete response belongs to the abandoned request. Do not
        // leave the receive assembler locking the next transfer indefinitely.
        link_.reset();
        updates_.reset();
        quiet_ = true;
        lastRx_ = now;
      }
      state_.store(state, std::memory_order_release);
    }
    serviceStatusProbe(now, idle, connected && permitted);
    const bool readPartial = link_.partial();
    if (link_.busy() && !link_.service(now, [&](const Packet& p) {
          return (idle || link_.partial()) && send(p);
        })) {
      if (readPartial) readTerminate_ = true;
      invalidate();
      state_.store(SessionState::TransportError, std::memory_order_release);
    }
  }

 private:
  void setFailed(bool v) {
    failed_ = v;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    wireLocked_.store(v, std::memory_order_release);
#endif
  }
  void recordDrumNotification(const Frame& f, bool ready, bool duringDrumEdit) {
    const auto& b = f.bytes;
    if (f.size < 10 || b[1] != 0x43 || b[2] != 0x10 || b[3] != 0x7f ||
        b[4] != 0x1c || b[5] != 0x0c) {
      return;
    }
    const Address a{b[6], b[7], b[8]};
    const uint8_t drumGrp = static_cast<uint8_t>(b[7] & 0xf0);
    const uint8_t hitLane = static_cast<uint8_t>(b[7] & 0x0f);
    const bool anyDrumHit =
        b[6] == 0x70 && hitLane < kDrumLanes &&
        (drumGrp == 0x00 || drumGrp == 0x10 || drumGrp == 0x20);
    const bool anyDrumType =
        b[6] == 0x01 && b[8] == 0x3c && b[7] >= 0x10 &&
        b[7] < 0x10 + kDrumLanes;
    const bool anyDrumSlotOrSteps =
        b[6] == 0x30 && b[7] >= 0x50 && b[7] < 0x50 + kDrumLanes &&
        (b[8] == 0x0f || (b[8] >= 0x16 && b[8] <= 0x20 && (b[8] & 1) == 0));

#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (duringDrumEdit) {
      const auto* de = drumEdit();
      if (!de) return;
      const auto& req = de->request();
      if (anyDrumHit) {
        bool ownEcho = false;
        if (hitLane == req.lane && b[9] == req.step) {
          if (req.op == DrumEditOp::Add && drumGrp == 0x00 && f.size == 15) {
            ownEcho = (b[10] == req.note && b[11] == req.velocity);
          } else if (req.op == DrumEditOp::Delete && drumGrp == 0x20 && f.size == 11) {
            ownEcho = true;
          } else if (drumGrp == 0x10) {
            ownEcho = de->isOwnTimingEcho(f);
          }
        }
        if (!ownEcho) {
          drumDirtyMask_.fetch_or(static_cast<uint8_t>(1u << hitLane),
                                  std::memory_order_release);
        }
      } else if (anyDrumType) {
        const uint8_t lane = static_cast<uint8_t>(b[7] - 0x10);
        if (lane != req.lane) {
          drumDirtyMask_.fetch_or(static_cast<uint8_t>(1u << lane),
                                  std::memory_order_release);
        }
      } else if (anyDrumSlotOrSteps) {
        const uint8_t lane = static_cast<uint8_t>(b[7] - 0x50);
        if (lane != req.lane) {
          drumDirtyMask_.fetch_or(static_cast<uint8_t>(1u << lane),
                                  std::memory_order_release);
        }
      } else if (a == projectAddress()) {
        const auto pv = decodeReply(f, a);
        if (pv.kind == ReplyKind::Value && pv.data[0] != req.project) {
          drumDirtyMask_.fetch_or(0x7fu, std::memory_order_release);
        }
      }
      return;
    }
#else
    (void)duringDrumEdit;
#endif

    if (anyDrumHit) {
      drumDirtyMask_.fetch_or(static_cast<uint8_t>(1u << hitLane),
                              std::memory_order_release);
      if (!ready && drumLane_ == hitLane &&
          session_.state() == SessionState::Reading) {
        invalidate();
        return;
      }
    } else if (anyDrumType) {
      const uint8_t lane = static_cast<uint8_t>(b[7] - 0x10);
      if (!ready && lane != drumLane_) {
        drumDirtyMask_.fetch_or(static_cast<uint8_t>(1u << lane),
                                std::memory_order_release);
      } else if (ready) {
        const auto tv = decodeReply(f, a);
        if (tv.kind == ReplyKind::Value && tv.data[0] != 1u) {
          drumDirtyMask_.fetch_or(static_cast<uint8_t>(1u << lane),
                                  std::memory_order_release);
        }
      }
    } else if (anyDrumSlotOrSteps) {
      const uint8_t lane = static_cast<uint8_t>(b[7] - 0x50);
      if (!ready && lane != drumLane_) {
        drumDirtyMask_.fetch_or(static_cast<uint8_t>(1u << lane),
                                std::memory_order_release);
      } else if (ready && published_) {
        const auto sv = decodeReply(f, a);
        const unsigned exp = (a.low == 0x0f) ? published_->slot : published_->steps;
        const unsigned got = (sv.kind == ReplyKind::Value)
            ? (sv.size == 2 ? sv.data[0] * 128u + sv.data[1] : sv.data[0])
            : exp;
        if (sv.kind == ReplyKind::Value &&
            (lane != drumLane_ || !published_->isDrum() || got != exp)) {
          drumDirtyMask_.fetch_or(static_cast<uint8_t>(1u << lane),
                                  std::memory_order_release);
        }
      }
    } else if (drumContext_ && a == projectAddress()) {
      const uint8_t expectedProj = (ready && published_) ? published_->project : drumProject_;
      if (expectedProj < 8) {
        const auto pv = decodeReply(f, a);
        if (pv.kind == ReplyKind::Value && pv.data[0] != expectedProj) {
          drumDirtyMask_.fetch_or(0x7fu, std::memory_order_release);
        }
      }
    }

    const bool changedHit = drumLane_ < kDrumLanes && anyDrumHit &&
                            hitLane == drumLane_ && b[7] < 0x30;
    if (ready && published_) {
      Address slot{}, steps{};
      slotAddress(published_->globalPart, slot);
      stepsAddress(published_->globalPart, published_->slot, steps);
      const bool event =
          b[6] >= 0x72 && b[6] <= 0x74 && (b[7] >> 4) == published_->localPart;
      const bool type =
          published_->isDrum() && a == drumTypeAddress(drumLane_);
      if (event || changedHit) {
        refresh_.store(true);
      } else if (type || a == slot || a == steps || a == projectAddress() ||
                 a == modeAddress()) {
        const auto expected =
            type ? 1
                 : a == slot ? published_->slot
                             : a == steps ? published_->steps
                                          : a == projectAddress()
                                                ? published_->project
                                                : published_->mode;
        const auto value = decodeReply(f, a);
        if (value.kind == ReplyKind::Value &&
            (value.size == 2 ? value.data[0] * 128 + value.data[1]
                             : value.data[0]) != expected) {
          refresh_.store(true);
        }
      }
    }
  }
  // A single status read, about once a second, only while the UI watches for a
  // stop. Every other transfer (read, write, edit, pending command) owns the link.
  void serviceStatusProbe(uint32_t now, bool idle, bool online) {
    const bool watch = watch_.load(std::memory_order_acquire);
    if (watch && !watching_) {
      probeBackoff_ = kProbeBackoffMinMs;
      probeAt_ = now;
      probeLost_.store(false, std::memory_order_release);
    }
    watching_ = watch;
    if (probeWaiting_) {
      if (static_cast<uint32_t>(now - probeSent_) >= Session::kTimeoutMs) {
        probeWaiting_ = false;
        // Only this probe can own the link here. A probe still sending needs its
        // EOX; an idle link only drops the partial reply.
        if (link_.busy()) link_.cancel();
        else link_.reset();
        probeFailed(now);
      }
      return;
    }
    if (!watch || !online || !idle || active_ || sessionActive_ || quiet_ || readTerminate_ ||
        link_.busy() || command_.load(std::memory_order_acquire) ||
        session_.state() == SessionState::Reading ||
        !devicePlaying_.load(std::memory_order_acquire)) {
      return;
    }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (failed_ || !editIdle()) return;
#endif
    if (static_cast<int32_t>(now - probeAt_) < 0) return;
    Frame request{};
    if (!encodeRead(statusAddress(), request) || !link_.enqueue(request, now)) return;
    probeWaiting_ = true;
    probeSent_ = now;
  }
  void receiveProbe(const Packet& packet, uint32_t now) {
    const auto result = link_.receive(packet, now);
    // Foreign SysEx (parameter notifications and the like) is not the answer
    // and not a failure: keep waiting until the answer or the timeout.
    if (result != AssembleResult::Complete) return;
    const Reply r = decodeReply(link_.frame(), statusAddress());
    if (r.kind == ReplyKind::Foreign || r.kind == ReplyKind::Note ||
        r.kind == ReplyKind::End || r.kind == ReplyKind::Hit || r.kind == ReplyKind::Rest) {
      return;
    }
    probeWaiting_ = false;
    if (r.kind != ReplyKind::Value) {
      probeFailed(now);
      return;
    }
    const uint16_t value =
        r.size == 2 ? static_cast<uint16_t>(r.data[0] * 128U + r.data[1]) : r.data[0];
    probeLost_.store(false, std::memory_order_release);
    probeBackoff_ = kProbeBackoffMinMs;
    probeAt_ = now + kProbeBackoffMinMs;
    if (value == 0) {
      devicePlaying_.store(false, std::memory_order_release);
      stopSeen_.store(true, std::memory_order_release);
    }
  }
  void probeFailed(uint32_t now) {
    probeLost_.store(true, std::memory_order_release);
    probeBackoff_ = probeBackoff_ * 2 > kProbeBackoffMaxMs ? kProbeBackoffMaxMs : probeBackoff_ * 2;
    probeAt_ = now + probeBackoff_;
  }
  void resetConnection(uint32_t generation) {
    invalidate();
    stopSeen_.store(false, std::memory_order_release);
    devicePlaying_.store(false, std::memory_order_release);
    link_.reset();
    updates_.reset();
    generation_ = generation;
    readTerminate_ = quiet_ = waitingForClock_ = false;
    drumProject_ = 0xff;
    setFailed(false);
  }
  static constexpr uint8_t kClose = 4, kSamplerRead = 8, kDrumRead = 0x10;
  static constexpr uint32_t kProbeBackoffMinMs = 1000, kProbeBackoffMaxMs = 8000;
  // Longer than the 20 ms seqlock window (a writer mid-update, a block or two), short
  // enough that a real loss hides the notice within a fraction of a second.
  static constexpr uint32_t kNotPermittedDebounceMs = 250;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  DeviceEdit* synthEdit() { return std::get_if<DeviceEdit>(&tx_); }
  const DeviceEdit* synthEdit() const { return std::get_if<DeviceEdit>(&tx_); }
  DrumStepEdit* drumEdit() { return std::get_if<DrumStepEdit>(&tx_); }
  const DrumStepEdit* drumEdit() const { return std::get_if<DrumStepEdit>(&tx_); }
  bool editActive() const {
    if (const auto* se = synthEdit()) return se->active();
    if (const auto* de = drumEdit()) return de->active();
    return false;
  }
  bool editPartial() const {
    if (const auto* se = synthEdit()) return se->partial();
    if (const auto* de = drumEdit()) return de->partial();
    return false;
  }
  bool editIdle() const {
    if (const auto* se = synthEdit()) return se->state() == DeviceState::Idle;
    if (const auto* de = drumEdit()) return de->state() == DeviceState::Idle;
    return true;
  }
  void failActiveEdit() {
    if (auto* se = synthEdit()) se->fail();
    else if (auto* de = drumEdit()) de->fail();
  }
  void resetInactiveEdit() {
    if (!editActive()) tx_.emplace<std::monostate>();
  }
  static constexpr uint8_t kApply = 5, kCancel = 6, kDrumApply = 7;
  std::atomic<uint8_t> editResult_{0};
  std::atomic<bool> drumLockReadFailed_{false};
  std::array<uint8_t, 8> drumEditReadback_{};
  uint32_t editRevision_{};
  uint32_t editPermissions_{};
  uint8_t editIndex_{}, editPart_{}, editProject_{}, editSlot_{};
  DeviceField editField_{DeviceField::Gate};
  InsertDefaults editInsert_{};
  uint16_t editGateStepTicks_{120};
  DrumEditRequest drumEditReq_{};
  int editDelta_{}, editOrigin_{};
  bool rxWhileSending_{}, editIsDrum_{};
#endif
  std::atomic<uint8_t> command_{0};
  std::atomic<uint16_t> progress_{0};
  std::atomic<uint32_t> lastRequest_{0};
  std::atomic<uint8_t> drumDirtyMask_{0};
  std::atomic<SessionState> state_{SessionState::Idle};
  const Snapshot* published_{};
  Session session_;
  ReadLink link_;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  std::variant<std::monostate, DeviceEdit, DrumStepEdit> tx_{};
#endif
  uint8_t drumLane_{kDrumLanes}, drumProject_{0xff};
  Assembler updates_{0};
  std::atomic<bool> refresh_{false};
  std::atomic<bool> devicePlaying_{false}, watch_{false}, stopSeen_{false}, probeLost_{false};
  uint32_t probeSent_{}, probeAt_{}, probeBackoff_{kProbeBackoffMinMs};
  std::atomic<bool> usbConnected_{false};
  std::atomic<uint32_t> usbGen_{0};
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  std::atomic<bool> wireLocked_{false};
#endif
  PullConfig capabilities_;
  uint32_t generation_{};
  uint32_t lastRx_{};
  uint32_t clockMissSince_{};
  bool active_{}, failed_{}, quiet_{}, waitingForClock_{}, drumContext_{}, readTerminate_{}, sessionActive_{};
  std::atomic<bool> probeWaiting_{false};
  bool notPermittedArmed_{};
  uint32_t notPermittedSince_{};
  bool watching_{};
};

static_assert(sizeof(Reader) < 3072, "reserve at least 1 KiB for UI state");
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
// One dispatcher and one pair of snapshots for synth editing and drum reads.
inline Reader& deviceReader() {
  static Reader instance({true, true, true, true, 0, false, true}
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
                         , 0xfffffffu
#endif
                         );
  return instance;
}
#endif
}  // namespace seqtrak
