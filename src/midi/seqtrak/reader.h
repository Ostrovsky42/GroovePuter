#pragma once
#include <atomic>
#include "read_link.h"
#include "session.h"

namespace seqtrak {

// One UI consumer and one dispatcher. Publishing a new command gives the
// previous snapshot back to the dispatcher. Only the UI may post commands.
class Reader {
 public:
  explicit Reader(PullConfig capabilities) : capabilities_(capabilities) {}
  bool request(uint8_t part) {
    if (part > 2 || command_.load(std::memory_order_acquire)) return false;
    command_.store(part + 1, std::memory_order_release);
    return true;
  }
  void close() { command_.store(kClose, std::memory_order_release); }
  SessionState status() const {
    if (command_.load(std::memory_order_acquire)) return SessionState::Reading;
    return state_.load(std::memory_order_acquire);
  }
  uint16_t progress() const { return progress_.load(std::memory_order_relaxed); }
  const Snapshot* view() const { return status() == SessionState::Ready ? published_ : nullptr; }

  // Everything below runs on the dispatcher. Invalidation hides but never
  // mutates a published buffer until the UI relinquishes it.
  bool engaged() const {
    return active_ || link_.busy() || command_.load(std::memory_order_acquire);
  }
  bool partial() const { return link_.partial(); }
  const ReadLink::Diagnostics& diagnostics() const { return link_.diagnostics(); }
  void invalidate() {
    if (!active_) return;
    active_ = false;
    if (session_.state() == SessionState::Reading) quiet_ = true;
    session_.cancel();
    link_.cancel();
    state_.store(SessionState::Stale, std::memory_order_release);
  }
  void receive(const Packet& packet, uint32_t now, uint32_t generation) {
    if ((packet.bytes[0] >> 4) != 0) return;
    lastRx_ = now;
    if (quiet_ || !active_ || session_.state() != SessionState::Reading || link_.busy()) return;
    auto result = link_.receive(packet, now);
    if (result == AssembleResult::Complete) {
      session_.onFrame(link_.frame(), generation, now);
      progress_.store(session_.progress(), std::memory_order_relaxed);
    } else if (result != AssembleResult::None) {
      session_.transportFailed();
    }
  }
  template <class Sink>
  void service(uint32_t now, uint32_t generation, bool connected, bool permitted, bool idle,
               Sink send) {
    if (!connected || generation != generation_) {
      invalidate();
      link_.reset();
      generation_ = generation;
      failed_ = quiet_ = false;
    }
    if (!permitted) invalidate();
    if (quiet_ && now - lastRx_ >= Session::kTimeoutMs) quiet_ = false;
    const auto cmd = command_.load(std::memory_order_acquire);
    if (cmd) {
      if (active_) lastRx_ = now;
      invalidate();
      if (session_.snapshot(session_.published())) {
        session_.release(session_.published());
        published_ = nullptr;
      }
      progress_.store(0, std::memory_order_relaxed);
      auto initial = SessionState::Idle;
      if (cmd != kClose) {
        initial = SessionState::TransportError;
        if (connected && permitted && !failed_ && !link_.busy()) {
          auto config = capabilities_;
          config.localPart = cmd - 1;
          active_ = session_.beginPull(config, generation, now);
          initial = session_.state();
        }
      }
      state_.store(initial, std::memory_order_release);
      auto expected = cmd;
      // A concurrent Close must survive this acknowledgement.
      command_.compare_exchange_strong(expected, 0, std::memory_order_release);
    }
    if (active_ && !published_ && !link_.busy() && !quiet_) {
      if (idle || session_.waiting()) {
        const auto next = session_.poll(now);
        if (next.send && !link_.enqueue(next.frame, now)) session_.transportFailed();
      }
      const auto state = session_.state();
      if (state == SessionState::Ready) {
        published_ = session_.snapshot(session_.published());
      } else if (state != SessionState::Reading) {
        active_ = false;
        quiet_ = true;
        lastRx_ = now;
      }
      state_.store(state, std::memory_order_release);
    }
    if (link_.busy() && !link_.service(now, [&](const Packet& p) {
          return (idle || link_.partial()) && send(p);
        })) {
      failed_ = true;
      invalidate();
      state_.store(SessionState::TransportError, std::memory_order_release);
    }
  }

 private:
  static constexpr uint8_t kClose = 4;
  std::atomic<uint8_t> command_{0};
  std::atomic<uint16_t> progress_{0};
  std::atomic<SessionState> state_{SessionState::Idle};
  const Snapshot* published_{};
  Session session_;
  ReadLink link_;
  PullConfig capabilities_;
  uint32_t generation_{};
  uint32_t lastRx_{};
  bool active_{}, failed_{}, quiet_{};
};

static_assert(sizeof(Reader) < 3072, "reserve at least 1 KiB for UI state");
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
// Deliberate bench opt-in. No edit transport is registered in firmware.
inline Reader& deviceReader() {
  static Reader instance({true, false, false, true, 0});
  return instance;
}
#endif
}  // namespace seqtrak
