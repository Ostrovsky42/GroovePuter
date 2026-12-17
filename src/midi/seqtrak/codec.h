#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace seqtrak {
constexpr std::size_t kMaxFrame = 32;
struct Address {
  uint8_t high{}, middle{}, low{};
};
struct Frame {
  std::array<uint8_t, kMaxFrame> bytes{};
  std::size_t size{};
};
struct Packet {
  std::array<uint8_t, 4> bytes{};
};
struct PacketList {
  std::array<Packet, 11> packets{};
  std::size_t size{};
};

enum class ReplyKind { Note, End, Value, Foreign, Error, Unsupported, Hit, Rest };
struct Reply {
  ReplyKind kind{ReplyKind::Error};
  std::array<uint8_t, 8> data{};
  std::size_t size{};
};
struct DrumStepRecord {
  uint8_t note{};
  uint8_t velocity{};
  uint8_t retrigger{};
  uint8_t microtiming{};
  uint16_t gate{};
};
constexpr uint8_t kDrumDefaultNote = 60;
constexpr uint8_t kDrumDefaultVelocity = 100;
constexpr uint8_t kDrumDefaultRetrigger = 0;
constexpr uint8_t kDrumDefaultMicrotiming = 60;  // 0x3C decimal 60 (center)
constexpr uint16_t kDrumDefaultGate = 120;       // 0x00 0x78
inline DrumStepRecord decodeDrumStepData(const std::array<uint8_t, 8>& raw) {
  return {raw[0], raw[1], raw[2], raw[3],
          static_cast<uint16_t>(uint16_t(raw[4]) * 128u + raw[5])};
}

constexpr Address projectAddress() { return {0x01, 0x10, 0x15}; }
constexpr Address statusAddress() { return {0x01, 0x10, 0x20}; }
constexpr Address modeAddress() { return {0x30, 0x40, 0x79}; }
constexpr unsigned kDrumLanes = 7;
constexpr Address drumTypeAddress(uint8_t lane) {
  if (lane >= kDrumLanes) return {};
  return {0x01, static_cast<uint8_t>(0x10 | lane), 0x3c};
}
constexpr Address drumStepAddress(uint8_t lane, uint8_t step) {
  if (lane >= kDrumLanes || step >= 128) return {};
  return {0x70, static_cast<uint8_t>(0x40 | lane), step};
}
constexpr Address drumParamLockAddress(uint8_t lane, uint8_t step) {
  if (lane >= kDrumLanes || step >= 128) return {};
  return {0x70, static_cast<uint8_t>(0x50 | lane), step};
}
constexpr Address drumCondLockAddress(uint8_t lane, uint8_t step) {
  if (lane >= kDrumLanes || step >= 128) return {};
  return {0x70, static_cast<uint8_t>(0x60 | lane), step};
}
inline bool slotAddress(unsigned part, Address& out) {
  if (part > 10) return false;
  out = {0x30, static_cast<uint8_t>(0x50 + part), 0x0f};
  return true;
}
inline bool stepsAddress(unsigned part, unsigned slot, Address& out) {
  if (part > 10 || slot > 5) return false;
  out = {0x30, static_cast<uint8_t>(0x50 + part), static_cast<uint8_t>(0x16 + 2 * slot)};
  return true;
}
inline bool eventAddress(unsigned part, unsigned index, Address& out) {
  if (part > 3 || index > 127) return false;
  out = {0x75, static_cast<uint8_t>(part << 4), static_cast<uint8_t>(index)};
  return true;
}
constexpr bool operator==(Address a, Address b) {
  return a.high == b.high && a.middle == b.middle && a.low == b.low;
}
inline bool validReadAddress(Address a) {
  if (a == statusAddress() || a == projectAddress() || a == modeAddress()) return true;
  if (a.high == 0x70) return a.middle >= 0x40 && a.middle < 0x40 + kDrumLanes && a.low < 128;
  if (a.high == 0x01) return a.middle >= 0x10 && a.middle < 0x10 + kDrumLanes && a.low == 0x3c;
  if (a.high == 0x75) return (a.middle == 0 || a.middle == 0x10 || a.middle == 0x20 || a.middle == 0x30) && a.low < 128;
  if (a.high != 0x30 || a.middle < 0x50 || a.middle > 0x5a) return false;
  return a.low == 0x0f || (a.low >= 0x16 && a.low <= 0x20 && (a.low & 1U) == 0);
}
inline bool validDrumLockReadAddress(Address a) {
  if (a.high != 0x70 || a.low >= 128) return false;
  const uint8_t grp = static_cast<uint8_t>(a.middle & 0xf0);
  const uint8_t lane = static_cast<uint8_t>(a.middle & 0x0f);
  return (grp == 0x50 || grp == 0x60) && lane < kDrumLanes;
}
inline bool encodeDrumLockRead(Address address, Frame& out) {
  out = {};
  if (!validDrumLockReadAddress(address)) return false;
  out.bytes = {0xf0, 0x43, 0x30, 0x7f, 0x1c, 0x0c, address.high, address.middle, address.low, 0xf7};
  out.size = 10;
  return true;
}
inline bool encodeRead(Address address, Frame& out) {
  out = {};
  if (!validReadAddress(address)) return false;
  out.bytes = {0xf0, 0x43, 0x30, 0x7f, 0x1c, 0x0c, address.high, address.middle, address.low, 0xf7};
  out.size = 10;
  return true;
}
inline Reply decodeReply(const Frame& frame, Address expected) {
  Reply result{};
  if ((!validReadAddress(expected) && !validDrumLockReadAddress(expected)) ||
      frame.size < 10 || frame.size > kMaxFrame ||
      frame.bytes[0] != 0xf0 || frame.bytes[frame.size - 1] != 0xf7)
    return result;
  constexpr std::array<uint8_t, 5> prefix{0x43, 0x10, 0x7f, 0x1c, 0x0c};
  for (std::size_t i = 0; i < prefix.size(); ++i)
    if (frame.bytes[i + 1] != prefix[i]) {
      result.kind = ReplyKind::Foreign;
      return result;
    }
  if (!(Address{frame.bytes[6], frame.bytes[7], frame.bytes[8]} == expected)) {
    result.kind = ReplyKind::Foreign;
    return result;
  }
  const std::size_t n = frame.size - 10;
  for (std::size_t i = 0; i < n; ++i)
    if (frame.bytes[9 + i] > 0x7f) {
      result.kind = ReplyKind::Unsupported;
      return result;
    }
  if (expected.high == 0x70) {
    const uint8_t grp = static_cast<uint8_t>(expected.middle & 0xf0);
    if (grp == 0x40) {
      // A rest is an explicit reply with no payload. Silence is a timeout.
      if (n != 0 && n != 6) {
        result.kind = ReplyKind::Unsupported;
        return result;
      }
      result.kind = n ? ReplyKind::Hit : ReplyKind::Rest;
    } else if (grp == 0x50) {
      result.kind = n ? ReplyKind::Hit : ReplyKind::Rest;
    } else {
      if (n > 1) {
        result.kind = ReplyKind::Unsupported;
        return result;
      }
      result.kind = n ? ReplyKind::Value : ReplyKind::Rest;
    }
  } else if (expected.high == 0x75) {
    if (n == 0) {
      result.kind = ReplyKind::End;
      return result;
    }
    if (n != 8 || frame.bytes[11] != 0) {
      result.kind = ReplyKind::Unsupported;
      return result;
    }
    result.kind = ReplyKind::Note;
  } else {
    const bool steps = expected.high == 0x30 && expected.middle >= 0x50 && expected.low != 0x0f;
    if (n != (steps ? 2U : 1U)) {
      result.kind = ReplyKind::Unsupported;
      return result;
    }
    const unsigned value =
        steps ? (static_cast<unsigned>(frame.bytes[9]) * 128U + frame.bytes[10]) : frame.bytes[9];
    if ((steps && (value < 1 || value > 128)) || (expected == modeAddress() && value > 1) ||
        (expected.low == 0x0f && value > 5) || (expected == statusAddress() && value > 1) || (expected == projectAddress() && value > 7)) {
      result.kind = ReplyKind::Unsupported;
      return result;
    }
    result.kind = ReplyKind::Value;
  }
  result.size = n < result.data.size() ? n : result.data.size();
  for (std::size_t i = 0; i < result.size; ++i) result.data[i] = frame.bytes[9 + i];
  return result;
}
// Pinned community commands from docs/04-sequencer-editing.md (7bcc3d287966):
// Add step: 70 (00|lane) 00 step note vel gateH gateL (15 bytes).
// Delete step: 70 (20|lane) 00 step (11 bytes).
// Micro timing (one form only, from the official app, HARDWARE CONFIRMATION
// PENDING): F0 43 10 7F 1C 0C 70 (10|lane) 00 step mt F7 (12 bytes), mt 0..119.
// Every other 70 (10|p) form (velocity 01, retrigger 03, cond lock 04) and
// 30 00 70..73 remain unverified and must NEVER be encoded.
inline bool encodeDrumAdd(uint8_t lane, uint8_t step, uint8_t note,
                          uint8_t velocity, uint16_t gate, Frame& out) {
  out = {};
  if (lane >= kDrumLanes || step >= 128 || note > 127 ||
      velocity < 1 || velocity > 127 || gate < 1 || gate > 16383) {
    return false;
  }
  out.bytes = {0xf0,
               0x43,
               0x10,
               0x7f,
               0x1c,
               0x0c,
               0x70,
               lane,
               0x00,
               step,
               note,
               velocity,
               static_cast<uint8_t>((gate >> 7) & 0x7f),
               static_cast<uint8_t>(gate & 0x7f),
               0xf7};
  out.size = 15;
  return true;
}
constexpr uint8_t kDrumMicrotimingMax = 119;
inline bool encodeDrumMicroTiming(uint8_t lane, uint8_t step, uint8_t microtiming,
                                  Frame& out) {
  out = {};
  if (lane >= kDrumLanes || step >= 128 || microtiming > kDrumMicrotimingMax) {
    return false;
  }
  out.bytes = {0xf0,
               0x43,
               0x10,
               0x7f,
               0x1c,
               0x0c,
               0x70,
               static_cast<uint8_t>(0x10 | lane),
               0x00,
               step,
               microtiming,
               0xf7};
  out.size = 12;
  return true;
}
inline bool encodeDrumDelete(uint8_t lane, uint8_t step, Frame& out) {
  out = {};
  if (lane >= kDrumLanes || step >= 128) return false;
  out.bytes = {0xf0,
               0x43,
               0x10,
               0x7f,
               0x1c,
               0x0c,
               0x70,
               static_cast<uint8_t>(0x20 | lane),
               0x00,
               step,
               0xf7};
  out.size = 11;
  return true;
}
inline bool packetizeFrameBytes(const Frame& frame, uint8_t cable, PacketList& out) {
  out = {};
  if (cable > 15 || frame.size == 0 || (frame.size + 2) / 3 > out.packets.size()) {
    return false;
  }
  std::size_t pos = 0;
  while (pos < frame.size) {
    const std::size_t remaining = frame.size - pos;
    const std::size_t count = remaining > 3 ? 3 : remaining;
    Packet& p = out.packets[out.size++];
    p.bytes[0] = static_cast<uint8_t>((cable << 4) | (remaining > 3 ? 4 : 4 + count));
    for (std::size_t i = 0; i < count; ++i) p.bytes[i + 1] = frame.bytes[pos++];
  }
  return true;
}
inline bool packetizeDrumWrite(const Frame& frame, uint8_t cable, PacketList& out) {
  out = {};
  if (cable > 15 || (frame.size != 11 && frame.size != 12 && frame.size != 15)) return false;
  if (frame.bytes[0] != 0xf0 || frame.bytes[frame.size - 1] != 0xf7) return false;
  if (frame.bytes[1] != 0x43 || frame.bytes[2] != 0x10 || frame.bytes[3] != 0x7f ||
      frame.bytes[4] != 0x1c || frame.bytes[5] != 0x0c || frame.bytes[6] != 0x70) {
    return false;
  }
  const uint8_t grp = static_cast<uint8_t>(frame.bytes[7] & 0xf0);
  const uint8_t lane = static_cast<uint8_t>(frame.bytes[7] & 0x0f);
  if (lane >= kDrumLanes || frame.bytes[8] != 0x00 || frame.bytes[9] >= 128) return false;
  if (frame.size == 15) {
    if (grp != 0x00) return false;
    for (std::size_t i = 10; i < 14; ++i) {
      if (frame.bytes[i] > 0x7f) return false;
    }
  } else if (frame.size == 11) {
    if (grp != 0x20) return false;
  } else {
    // The single allowed 70 (10|lane) form: al=00, mt 0..119, nothing else.
    if (grp != 0x10 || frame.bytes[10] > kDrumMicrotimingMax) return false;
  }
  return packetizeFrameBytes(frame, cable, out);
}
inline bool packetizeRead(const Frame& frame, uint8_t cable, PacketList& out) {
  out = {};
  if (cable > 15 || frame.size != 10) return false;
  Frame check{};
  if (!encodeRead({frame.bytes[6], frame.bytes[7], frame.bytes[8]}, check)) return false;
  for (std::size_t i = 0; i < frame.size; ++i)
    if (frame.bytes[i] != check.bytes[i]) return false;
  return packetizeFrameBytes(frame, cable, out);
}
inline bool packetizeDrumLockRead(const Frame& frame, uint8_t cable, PacketList& out) {
  out = {};
  if (cable > 15 || frame.size != 10) return false;
  Frame check{};
  if (!encodeDrumLockRead({frame.bytes[6], frame.bytes[7], frame.bytes[8]}, check)) return false;
  for (std::size_t i = 0; i < frame.size; ++i)
    if (frame.bytes[i] != check.bytes[i]) return false;
  return packetizeFrameBytes(frame, cable, out);
}
enum class AssembleResult { None, Complete, Overflow, Malformed };
class Assembler {
 public:
  explicit Assembler(uint8_t cable) : cable_(cable) {}
  void reset() {
    frame_ = {};
    active_ = false;
    dropping_ = false;
  }
  const Frame& frame() const { return frame_; }
  bool inProgress() const { return active_ || dropping_; }
  void setRejectNested(bool enabled) { rejectNested_ = enabled; }
  AssembleResult consume(const Packet& packet) {
    const uint8_t header = packet.bytes[0];
    if ((header >> 4) != cable_) return AssembleResult::None;
    const uint8_t cin = header & 0x0f;
    if (cin == 0x0f && packet.bytes[1] >= 0xf8) return AssembleResult::None;
    if (cin < 4 || cin > 7) return AssembleResult::None;
    const std::size_t count = cin == 4 ? 3 : cin - 4;
    if (!active_ && cin == 5 && packet.bytes[1] == 0xf7) return AssembleResult::None;
    AssembleResult result = AssembleResult::None;
    for (std::size_t i = 1; i <= count; ++i) {
      const uint8_t b = packet.bytes[i];
      // After overflow, even a nested F0 is untrusted until the old frame ends.
      if (dropping_) {
        if (b == 0xf7) {
          reset();
          return result;
        }
        continue;
      }
      if (b >= 0xf8) continue;
      if (b == 0xf0) {
        if (active_ && rejectNested_) {
          reset();
          return AssembleResult::Malformed;
        }
        frame_ = {};
        active_ = true;
        dropping_ = false;
      } else if (!active_) {
        reset();
        return AssembleResult::Malformed;
      } else if (b >= 0x80 && b != 0xf7) {
        reset();
        return AssembleResult::Malformed;
      }
      if (!dropping_) {
        if (frame_.size == kMaxFrame) {
          dropping_ = true;
          result = AssembleResult::Overflow;
        } else
          frame_.bytes[frame_.size++] = b;
      }
      if (b == 0xf7) {
        if (cin == 4 || i != count) {
          reset();
          return AssembleResult::Malformed;
        }
        if (dropping_) {
          reset();
          return result;
        }
        active_ = false;
        return AssembleResult::Complete;
      }
    }
    if (cin != 4) {
      reset();
      return AssembleResult::Malformed;
    }
    return result;
  }

 private:
  uint8_t cable_{};
  Frame frame_{};
  bool active_{};
  bool dropping_{};
  bool rejectNested_{};
};
}  // namespace seqtrak
