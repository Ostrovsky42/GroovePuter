#pragma once

#include "codec.h"

namespace seqtrak {

// Dispatcher-owned. Only the four packets of a whitelisted Parameter Request
// can enter this queue. USB real-time events never pass through the assembler.
class ReadLink {
 public:
  struct Trace {
    uint32_t atMs{};
    Address address{};
    uint8_t length{};
    bool incoming{};
  };
  struct Diagnostics {
    uint32_t sent{}, received{}, rejected{}, invalid{};
    Trace last[8]{};
  };

  bool enqueue(const Frame& request, uint32_t now) {
    if (busy() || !packetizeRead(request, 0, packets_)) return false;
    started_ = now;
    next_ = 0;
    return true;
  }
  bool enqueueDrumProbe(const Frame& request, uint32_t now) {
    if (busy() ||
        (!packetizeRead(request, 0, packets_) &&
         !packetizeDrumLockRead(request, 0, packets_))) {
      return false;
    }
    started_ = now;
    next_ = 0;
    return true;
  }
  bool busy() const { return next_ < packets_.size; }
  bool partial() const { return busy() && next_ != 0; }
  bool receiving() const { return rx_.inProgress(); }
  // A cancelled prefix must be terminated before ordinary MIDI resumes.
  // If it was already nine bytes long this can finish a read, never a write.
  void cancel() {
    rx_.reset();
    if (partial())
      next_ = packets_.size - 1;
    else
      reset();
  }
  void reset() {
    rx_.reset();
    packets_.size = next_ = 0;
  }
  template <class Sink>
  bool service(uint32_t now, Sink send) {
    if (!busy()) return true;
    if (now - started_ >= 50u) {
      ++diag_.invalid;
      reset();
      return false;
    }
    if (!send(packets_.packets[next_])) {
      ++diag_.rejected;
      return true;
    }
    if (++next_ == packets_.size) {
      const auto& p = packets_.packets[2].bytes;
      trace(now, {p[1], p[2], p[3]}, 10, false);
      ++diag_.sent;
    }
    return true;
  }
  AssembleResult receive(const Packet& packet, uint32_t now, bool rejectNested = false) {
    rx_.setRejectNested(rejectNested);
    auto result = rx_.consume(packet);
    if (result == AssembleResult::Complete) {
      const auto& f = rx_.frame();
      trace(now, {f.bytes[6], f.bytes[7], f.bytes[8]}, static_cast<uint8_t>(f.size), true);
      ++diag_.received;
    } else if (result != AssembleResult::None) {
      ++diag_.invalid;
    }
    return result;
  }
  const Frame& frame() const { return rx_.frame(); }
  const Diagnostics& diagnostics() const { return diag_; }

 private:
  void trace(uint32_t now, Address addr, uint8_t length, bool incoming) {
    diag_.last[(diag_.sent + diag_.received) % 8] = {now, addr, length, incoming};
  }
  Diagnostics diag_{};
  PacketList packets_{};
  Assembler rx_{0};
  std::size_t next_{};
  uint32_t started_{};
};

}  // namespace seqtrak
