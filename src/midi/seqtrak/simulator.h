#pragma once

#if defined(ARDUINO) || !defined(SEQTRAK_EDIT_SIMULATOR)
#error "SEQTRAK simulator is available only to opted-in desktop builds"
#endif

#include "reader.h"
#include "edit.h"

namespace seqtrak {

// Synthetic device with separate memory. Reads use the same wire format as USB.
// The fake accepts only replacement of an existing note on the selected part.
struct SimulatedDevice {
  using Note = std::array<uint8_t, 8>;
  std::array<std::array<Note, 128>, 4> notes{};
  uint8_t count[4]{5, 5, 5, 5};
  uint8_t slot{1}, mode{1}, steps{16}, playing{};
  uint32_t generation{1}, changes{};
  uint64_t project{1};
  SimulatedDevice() {
    for (unsigned p = 0; p < 4; ++p) {
      for (unsigned i = 0; i < 5; ++i) {
        unsigned time = 60 + (i < 3 ? 0 : (i - 2) * 480);
        notes[p][i] = {uint8_t(time / 128),
                       uint8_t(time % 128),
                       0,
                       uint8_t(60 + (i % 3) * 4 + p),
                       uint8_t(96 + i),
                       64,
                       0,
                       120};
      }
    }
  }
  Frame reply(const Frame& request) const {
    Frame f = request;
    f.bytes[2] = 0x10;
    f.size = 9;
    const Address a{f.bytes[6], f.bytes[7], f.bytes[8]};
    if (!validReadAddress(a)) return {};
    if (a == statusAddress())
      f.bytes[f.size++] = playing;
    else if (a == projectAddress())
      f.bytes[f.size++] = static_cast<uint8_t>(project);
    else if (a == modeAddress())
      f.bytes[f.size++] = mode;
    else if (a.high == 0x75) {
      unsigned p = a.middle >> 4;
      if (a.low < count[p])
        for (auto b : notes[p][a.low]) f.bytes[f.size++] = b;
    } else if (a.low == 0x0f)
      f.bytes[f.size++] = slot;
    else {
      f.bytes[f.size++] = steps / 128;
      f.bytes[f.size++] = steps % 128;
    }
    f.bytes[f.size++] = 0xf7;
    return f;
  }
  EditContext context(uint8_t part) const {
    return {true, !playing, true, true,  project, generation, uint8_t(7 + part),
            part, slot,     mode, steps, 1,       16383,      60};
  }
  SnapshotHandle pull(Session& session, uint8_t part) const {
    if (!session.beginPull({true, true, true, true, part, false, part == 3}, generation, 0)) return {};
    for (unsigned ms = 0; ms < 1000 && session.state() == SessionState::Reading; ms += 2) {
      const auto q = session.poll(ms);
      if (q.send) session.onFrame(reply(q.frame), generation, ms);
    }
    return session.state() == SessionState::Ready ? session.published() : SnapshotHandle{};
  }
  bool apply(EditSimulator& edit, uint8_t part, uint8_t index) {
    if (part >= 4 || index >= count[part] || playing ||
        !edit.authorizeSend(context(part), notes[part][index], 0))
      return false;
    Assembler rx(0);
    Packet packet{};
    for (unsigned i = 0; i < 6; ++i) {
      if (!edit.nextPacket(i, packet)) return false;
      const auto result = rx.consume(packet);
      if (result != (i == 5 ? AssembleResult::Complete : AssembleResult::None) ||
          !edit.acceptPacket())
        return false;
    }
    const auto& f = rx.frame();
    if (f.size != 18 || f.bytes[6] != 0x73 || f.bytes[7] != part * 16 || f.bytes[8] != index)
      return false;
    for (unsigned j = 0; j < 8; ++j) notes[part][index][j] = f.bytes[9 + j];
    ++changes;
    return true;
  }
};

}  // namespace seqtrak
