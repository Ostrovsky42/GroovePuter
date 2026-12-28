#include "src/midi/seqtrak/reader.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <vector>

using namespace seqtrak;

namespace {

struct Peer {
  struct LaneData {
    uint8_t type{1};
    uint8_t slot{0};
    std::array<uint16_t, 6> steps{16, 16, 16, 16, 16, 16};
    std::array<std::array<std::array<uint8_t, 6>, 128>, 6> raw{};
    std::array<std::array<bool, 128>, 6> hasHit{};
    std::array<std::array<std::vector<uint8_t>, 128>, 6> paramLock{};
    std::array<std::array<int, 128>, 6> condLock{};  // -1 = empty reply
    LaneData() {
      for (auto& s : condLock) s.fill(-1);
    }
  };

  uint8_t status{0};
  uint8_t project{3};
  uint8_t mode{1};
  std::array<LaneData, kDrumLanes> lanes{};
  uint32_t generation{1};
  bool dropMidWrite{false};
  bool verifyFailOnTarget{false};
  bool corruptWitnessAfterWrite{false};
  bool timeoutOnVerifyStep{false};
  bool projectFlipBeforeWrite{false};
  bool condLockUnsupported{false};  // every cond-lock reply carries 2 payload bytes
  uint8_t silentProbeGroup{0};      // 0x40 step, 0x50 param lock, 0x60 cond lock: never answered
  unsigned txWrites{0};
  // Micro timing (70 10|lane, 12 bytes): ignored or stored wrong by the device, and
  // USB lost after the Add's verify reads (the timing write never reaches it).
  bool timingIgnored{false};
  bool timingWrong{false};
  // 1 witness, 2 project, 3 slot, 4 note, 5 velocity: changed by the timing write.
  unsigned disturbOnTiming{0};
  bool cutTiming{false};        // refuse the timing frame after its third packet
  bool silentAfterTiming{false};  // no reply to any read once the timing write landed
  bool stopAfterVerify{false};  // refuse every packet after the Add's verify reads
  bool replugAfterVerify{false};  // USB generation changes after the Add's verify reads
  unsigned timingWrites{0};
  bool addAccepted{false};
  bool usbLost{false};
  unsigned readsAfterAdd{0};
  std::vector<Frame> receivedFrames;

  Assembler rxAsm{0};
  std::vector<Packet> txToHost;

  void enqueueReply(const Frame& f) {
    for (std::size_t pos = 0; pos < f.size;) {
      const std::size_t rem = f.size - pos;
      const std::size_t cnt = rem > 3 ? 3 : rem;
      Packet p{};
      p.bytes[0] = static_cast<uint8_t>(rem > 3 ? 4 : 4 + cnt);
      for (std::size_t i = 0; i < cnt; ++i) p.bytes[i + 1] = f.bytes[pos++];
      txToHost.push_back(p);
    }
  }

  void pushNotify(const std::vector<uint8_t>& body) {
    Frame f{};
    f.bytes[0] = 0xf0;
    f.bytes[1] = 0x43;
    f.bytes[2] = 0x10;
    f.bytes[3] = 0x7f;
    f.bytes[4] = 0x1c;
    f.bytes[5] = 0x0c;
    f.size = 6;
    for (uint8_t b : body) f.bytes[f.size++] = b;
    f.bytes[f.size++] = 0xf7;
    enqueueReply(f);
  }

  bool acceptPacket(const Packet& p, unsigned& pktCounter) {
    if (usbLost) return false;  // the cable is gone: nothing more reaches the device
    // Timing frame cut half way: the device has the first packets, never the rest.
    if (cutTiming && rxAsm.inProgress() && rxAsm.frame().size >= 9 &&
        rxAsm.frame().bytes[6] == 0x70 && (rxAsm.frame().bytes[7] & 0xf0) == 0x10) {
      return false;
    }
    if (dropMidWrite && pktCounter >= 1 && (p.bytes[0] & 0x0f) == 4 &&
        receivedFrames.empty()) {
      // Wait for actual write TX (after preflight reads finish) before dropping mid-write.
    }
    const auto res = rxAsm.consume(p);
    if (res != AssembleResult::Complete) {
      if (dropMidWrite && rxAsm.inProgress()) {
        // Inspect accumulated write header bytes when packet 2 arrives.
        const auto& partial = rxAsm.frame();
        if (partial.size >= 8 && partial.bytes[2] == 0x10 &&
            partial.bytes[6] == 0x70 &&
            ((partial.bytes[7] & 0xf0) == 0x00 ||
             (partial.bytes[7] & 0xf0) == 0x20)) {
          if (partial.size >= 9) return false;
        }
      }
      return true;
    }
    const Frame f = rxAsm.frame();
    receivedFrames.push_back(f);
    // Assert forbidden opcodes are NEVER emitted on the wire.
    // The one allowed 70 (10|lane) form: 12 bytes, al 00, mt 0..119. Any other 1p is forbidden.
    if (f.bytes[6] == 0x70 && (f.bytes[7] & 0xf0) == 0x10 &&
        !(f.size == 12 && f.bytes[8] == 0x00 && f.bytes[10] <= 119)) {
      assert(false && "70 1p forbidden");
    }
    if (f.bytes[6] == 0x30 && f.bytes[7] == 0x00 && f.bytes[8] >= 0x70 &&
        f.bytes[8] <= 0x73) {
      assert(false && "30 00 70..73 forbidden");
    }

    if (f.bytes[2] == 0x30) {
      if (silentProbeGroup != 0 && f.bytes[6] == 0x70 &&
          static_cast<uint8_t>(f.bytes[7] & 0xf0) == silentProbeGroup) {
        return true;  // Probe is consumed and never answered.
      }
      if (timeoutOnVerifyStep && txWrites > 0 && f.bytes[6] == 0x70 &&
          (f.bytes[7] & 0xf0) == 0x40) {
        return true;  // Silent -> verify timeout!
      }
      Frame r{};
      r.bytes = {0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c,
                 f.bytes[6], f.bytes[7], f.bytes[8]};
      if (addAccepted && (stopAfterVerify || replugAfterVerify) && ++readsAfterAdd == 8) {
        if (stopAfterVerify) usbLost = true;
        if (replugAfterVerify) ++generation;
      }
      if (timingWrites > 0 && silentAfterTiming) return true;  // read times out
      r.size = 9;
      const Address a{f.bytes[6], f.bytes[7], f.bytes[8]};
      if (a == statusAddress()) {
        r.bytes[r.size++] = status;
      } else if (a == projectAddress()) {
        r.bytes[r.size++] = project;
      } else if (a == modeAddress()) {
        r.bytes[r.size++] = mode;
      } else if (a.high == 0x01 && a.low == 0x3c && a.middle >= 0x10 &&
                 a.middle < 0x10 + kDrumLanes) {
        r.bytes[r.size++] = lanes[a.middle - 0x10].type;
      } else if (a.high == 0x30 && a.middle >= 0x50 &&
                 a.middle < 0x50 + kDrumLanes) {
        const uint8_t lane = static_cast<uint8_t>(a.middle - 0x50);
        if (a.low == 0x0f) {
          r.bytes[r.size++] = lanes[lane].slot;
        } else {
          const uint8_t s = static_cast<uint8_t>((a.low - 0x16) / 2);
          const uint16_t len = lanes[lane].steps[s];
          r.bytes[r.size++] = static_cast<uint8_t>(len / 128u);
          r.bytes[r.size++] = static_cast<uint8_t>(len % 128u);
        }
      } else if (a.high == 0x70) {
        const uint8_t grp = static_cast<uint8_t>(a.middle & 0xf0);
        const uint8_t lane = static_cast<uint8_t>(a.middle & 0x0f);
        const auto& L = lanes[lane];
        const uint8_t s = L.slot;
        const uint8_t step = a.low;
        if (grp == 0x40) {
          if (L.hasHit[s][step]) {
            for (uint8_t b : L.raw[s][step]) r.bytes[r.size++] = b;
          }
        } else if (grp == 0x50) {
          for (uint8_t b : L.paramLock[s][step]) r.bytes[r.size++] = b;
        } else if (grp == 0x60) {
          if (condLockUnsupported) {
            r.bytes[r.size++] = 0x01;
            r.bytes[r.size++] = 0x02;
          } else if (L.condLock[s][step] >= 0) {
            r.bytes[r.size++] = static_cast<uint8_t>(L.condLock[s][step]);
          }
        }
      }
      r.bytes[r.size++] = 0xf7;
      enqueueReply(r);
      return true;
    }

    // Write frame: 70 (00|lane) Add or 70 (20|lane) Delete.
    assert(f.bytes[2] == 0x10 && f.bytes[6] == 0x70);
    ++txWrites;
    const uint8_t grp = static_cast<uint8_t>(f.bytes[7] & 0xf0);
    const uint8_t lane = static_cast<uint8_t>(f.bytes[7] & 0x0f);
    const uint8_t step = f.bytes[9];
    auto& L = lanes[lane];
    const uint8_t s = L.slot;
    if (projectFlipBeforeWrite) {
      project = static_cast<uint8_t>((project + 1) % 8);
    }
    if (!verifyFailOnTarget) {
      if (grp == 0x00) {
        assert(f.size == 15);
        L.hasHit[s][step] = true;
        L.raw[s][step] = {f.bytes[10], f.bytes[11], kDrumDefaultRetrigger,
                          kDrumDefaultMicrotiming, f.bytes[12], f.bytes[13]};
      } else if (grp == 0x20) {
        assert(f.size == 11);
        L.hasHit[s][step] = false;
        L.raw[s][step] = {};
      } else if (grp == 0x10) {
        assert(f.size == 12);
        ++timingWrites;
        if (!timingIgnored && L.hasHit[s][step]) {
          L.raw[s][step][3] = timingWrong
              ? static_cast<uint8_t>((f.bytes[10] + 1) % 120)
              : f.bytes[10];
        }
        if (L.hasHit[s][step]) {
          if (disturbOnTiming == 4) L.raw[s][step][0] = static_cast<uint8_t>(L.raw[s][step][0] + 1);
          if (disturbOnTiming == 5) L.raw[s][step][1] = static_cast<uint8_t>(L.raw[s][step][1] % 127 + 1);
        }
        if (disturbOnTiming == 1) {
          const uint8_t w = static_cast<uint8_t>((step + 1) % L.steps[s]);
          L.hasHit[s][w] = !L.hasHit[s][w];
          if (L.hasHit[s][w]) L.raw[s][w] = {60, 100, kDrumDefaultRetrigger, kDrumDefaultMicrotiming, 0x00, 0x78};
        }
        if (disturbOnTiming == 2) project = static_cast<uint8_t>((project + 1) % 8);
        if (disturbOnTiming == 3) L.slot = static_cast<uint8_t>((L.slot + 1) % 6);
      }
      if (grp == 0x00 && f.size == 15) {
        addAccepted = true;
        readsAfterAdd = 0;
      }
    }
    if (corruptWitnessAfterWrite) {
      const uint8_t w = static_cast<uint8_t>((step + 1) % L.steps[s]);
      L.hasHit[s][w] = !L.hasHit[s][w];
      if (L.hasHit[s][w]) {
        L.raw[s][w] = {60, 100, kDrumDefaultRetrigger, kDrumDefaultMicrotiming, 0x00, 0x78};
      }
    }
    // Echo write back (realistic device echo before verify reads).
    enqueueReply(f);
    (void)pktCounter;
    return true;
  }

  void run(Reader& r, uint32_t& now, unsigned maxTicks = 5000) {
    unsigned pktCounter = 0;
    for (unsigned i = 0; i < maxTicks; ++i) {
      r.service(now, generation, true, true, true, [&](const Packet& p) {
        return acceptPacket(p, ++pktCounter);
      });
      auto q = std::move(txToHost);
      txToHost.clear();
      for (const auto& p : q) r.receive(p, now, generation);
      now += 2;
      if (r.editFinished() && !r.sysexTransferActive()) break;
    }
  }

  void pullLane(Reader& r, uint8_t lane, uint32_t& now) {
    assert(r.requestDrum(lane));
    unsigned pktCounter = 0;
    for (unsigned i = 0; i < 4000; ++i) {
      r.service(now, generation, true, true, true, [&](const Packet& p) {
        return acceptPacket(p, ++pktCounter);
      });
      auto q = std::move(txToHost);
      txToHost.clear();
      for (const auto& p : q) r.receive(p, now, generation);
      now += 2;
      if (r.drumView() && r.drumView()->globalPart == lane) return;
      if (r.status() != SessionState::Reading && !r.drumView()) break;
    }
    assert(r.drumView() && r.drumView()->globalPart == lane);
  }
};

void testRealHardwareTraceBytes() {
  // Exact bytes from hardware capture /tmp/seqtrak-studio-20261214-1632.jsonl (134.456s - 134.528s):
  // TX F0 43 10 7F 1C 0C 70 00 00 02 3C 64 00 78 F7
  // RX F0 43 10 7F 1C 0C 70 40 02 3C 64 00 3C 00 78 F7
  Frame tx{};
  assert(encodeDrumAdd(0, 2, 60, 100, 120, tx));
  assert(tx.size == 15);
  assert((tx.bytes == std::array<uint8_t, kMaxFrame>{
      0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c, 0x70, 0x00, 0x00, 0x02, 0x3c, 0x64, 0x00, 0x78, 0xf7}));

  Frame rx{};
  rx.bytes = {0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c, 0x70, 0x40, 0x02,
              0x3c, 0x64, 0x00, 0x3c, 0x00, 0x78, 0xf7};
  rx.size = 16;
  const Reply rep = decodeReply(rx, drumStepAddress(0, 2));
  assert(rep.kind == ReplyKind::Hit && rep.size == 6);
  const DrumStepRecord rec = decodeDrumStepData(rep.data);
  assert(rec.note == 60 && rec.velocity == 100 && rec.retrigger == 0 &&
         rec.microtiming == 60 && rec.gate == 120);
  assert(DrumStepEdit::isDefaultStandardHit(rep.data));

  // Verify non-default retrigger, microtiming, or gate is NOT misclassified as default.
  auto custom = rep.data;
  custom[2] = 1;
  assert(!DrumStepEdit::isDefaultStandardHit(custom));
  custom = rep.data;
  custom[3] = 0x60;  // 96 != center 60 (0x3C)
  assert(!DrumStepEdit::isDefaultStandardHit(custom));
  custom = rep.data;
  custom[4] = 1;
  assert(!DrumStepEdit::isDefaultStandardHit(custom));

  // Verify Delete 11-byte frame uses CIN 6 in the final USB-MIDI packet.
  Frame del{};
  assert(encodeDrumDelete(2, 7, del) && del.size == 11);
  assert((del.bytes == std::array<uint8_t, kMaxFrame>{
      0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c, 0x70, 0x22, 0x00, 0x07, 0xf7}));
  PacketList delPkts{};
  assert(packetizeDrumWrite(del, 0, delPkts) && delPkts.size == 4);
  assert((delPkts.packets[3].bytes == std::array<uint8_t, 4>{0x06, 0x07, 0xf7, 0x00}));

  // Full DrumStepEdit transaction against a peer returning the exact trace bytes.
  {
    Peer peer;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 500;
    peer.pullLane(reader, 0, now);
    assert(reader.applyDrumEdit({1, 3, 0, 0, 16, 2, DrumEditOp::Add, 60, 100, 120, false}));
    peer.run(reader, now);
    assert(reader.editFinished() && reader.editSucceeded());
    assert(!reader.editUnknown());
    assert((peer.lanes[0].raw[0][2] == std::array<uint8_t, 6>{0x3c, 0x64, 0x00, 0x3c, 0x00, 0x78}));

    // Delete that same hit cleanly (exercises CIN 6 frame + target/lock/witness checks).
    assert(reader.applyDrumEdit({1, 3, 0, 0, 16, 2, DrumEditOp::Delete, 60, 100, 120, false}));
    peer.run(reader, now);
    assert(reader.editFinished() && reader.editSucceeded() && !peer.lanes[0].hasHit[0][2]);
  }
}

void testCodecEncodingAndRejection() {
  Frame f{};
  PacketList pl{};
  // Add step 127 on PERC2 (lane 6): exact 15B frame.
  assert(encodeDrumAdd(6, 127, 60, 100, 120, f));
  assert(f.size == 15);
  assert((f.bytes == std::array<uint8_t, kMaxFrame>{
      0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c, 0x70, 0x06, 0x00, 127, 60, 100, 0x00, 0x78, 0xf7}));
  assert(packetizeDrumWrite(f, 0, pl) && pl.size == 5);
  assert(pl.packets[4].bytes[0] == 7);

  // Delete step 0 on KICK (lane 0): exact 11B frame.
  assert(encodeDrumDelete(0, 0, f));
  assert(f.size == 11);
  assert((f.bytes == std::array<uint8_t, kMaxFrame>{
      0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c, 0x70, 0x20, 0x00, 0x00, 0xf7}));
  assert(packetizeDrumWrite(f, 0, pl) && pl.size == 4);
  assert(pl.packets[3].bytes[0] == 6 && pl.packets[3].bytes[1] == 0 &&
         pl.packets[3].bytes[2] == 0xf7);

  // Explicitly forbid unverified 70 (10|lane) edit-attr & 30 00 70..73.
  Frame forbidden = f;
  forbidden.bytes[7] = 0x10;
  assert(!packetizeDrumWrite(forbidden, 0, pl));
  Frame lockWrite{};
  lockWrite.bytes = {0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c, 0x30, 0x00, 0x70, 0x01, 0xf7};
  lockWrite.size = 11;
  assert(!packetizeDrumWrite(lockWrite, 0, pl));

  // The one allowed 70 (10|lane) form: micro timing, exact 12 bytes (official app,
  // hardware confirmation pending). Every other 10|lane form stays refused.
  assert(encodeDrumMicroTiming(2, 9, 59, f));
  assert(f.size == 12);
  assert((f.bytes == std::array<uint8_t, kMaxFrame>{
      0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c, 0x70, 0x12, 0x00, 0x09, 59, 0xf7}));
  assert(packetizeDrumWrite(f, 0, pl) && pl.size == 4);
  // Last packet: CIN 7 (three bytes), then step 09, micro timing 59, F7.
  assert(pl.packets[3].bytes[0] == 7 && pl.packets[3].bytes[1] == 9 &&
         pl.packets[3].bytes[2] == 59 && pl.packets[3].bytes[3] == 0xf7);
  for (uint8_t mt : {uint8_t(0), uint8_t(60), uint8_t(61), uint8_t(119)}) {
    assert(encodeDrumMicroTiming(0, 127, mt, f) && packetizeDrumWrite(f, 0, pl));
  }
  assert(!encodeDrumMicroTiming(0, 0, 120, f));
  assert(!encodeDrumMicroTiming(7, 0, 60, f));
  assert(!encodeDrumMicroTiming(0, 128, 60, f));
  Frame micro{};
  assert(encodeDrumMicroTiming(0, 3, 60, micro));
  Frame bad = micro;
  bad.bytes[10] = 120;  // mt above 119 on the wire
  assert(!packetizeDrumWrite(bad, 0, pl));
  bad = micro;
  bad.bytes[8] = 0x01;  // al other than 00 (velocity/retrigger/lock forms)
  assert(!packetizeDrumWrite(bad, 0, pl));
  bad = micro;
  bad.bytes[7] = 0x30;  // 30|lane is not the 10|lane form
  assert(!packetizeDrumWrite(bad, 0, pl));
  bad = micro;
  bad.bytes[9] = 128;  // step out of range
  assert(!packetizeDrumWrite(bad, 0, pl));
  bad = micro;
  bad.bytes[7] = 0x17;  // lane 7 does not exist
  assert(!packetizeDrumWrite(bad, 0, pl));
  assert(!encodeDrumAdd(7, 0, 60, 100, 120, f));
  assert(!encodeDrumAdd(0, 128, 60, 100, 120, f));
  assert(!encodeDrumAdd(0, 0, 60, 0, 120, f));
  assert(!encodeDrumDelete(7, 0, f));
}


// Add with micro timing: exact bytes, round trip, and the three ways the timing
// stage can fail after the hit is verified. Neutral timing never sends 70 10|p.
// Writes of 70 (grp|lane) with the given frame size that reached the device.
unsigned countWrites(const Peer& peer, uint8_t grp, uint8_t size) {
  unsigned n = 0;
  for (const auto& f : peer.receivedFrames) {
    if (f.bytes[6] == 0x70 && (f.bytes[7] & 0xf0) == grp && f.size == size) ++n;
  }
  return n;
}

void testMicroTimingStage() {
  // (a) Exact bytes and round trip; velocity 1 and 127, non-default gate, edge timings.
  struct Case { uint8_t mt; uint8_t vel; uint16_t gate; };
  for (Case c : {Case{0, 1, 120}, Case{59, 127, 250}, Case{61, 100, 120}, Case{119, 64, 120}}) {
    Peer peer;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 1000;
    peer.pullLane(reader, 0, now);
    peer.receivedFrames.clear();
    assert(reader.applyDrumEdit({1, 3, 0, 0, 16, 5, DrumEditOp::Add, 60, c.vel, c.gate, false, true, c.mt}));
    peer.run(reader, now);
    assert(reader.editFinished() && reader.editSucceeded());
    assert(peer.lanes[0].hasHit[0][5]);
    const auto& raw = peer.lanes[0].raw[0][5];
    assert(raw[1] == c.vel && raw[3] == c.mt);
    assert(raw[4] * 128 + raw[5] == c.gate);
    assert(countWrites(peer, 0x10, 12) == 1);
    // The 12-byte frame is exactly the pinned form.
    for (const auto& f : peer.receivedFrames) {
      if (f.size == 12) {
        assert((f.bytes == std::array<uint8_t, kMaxFrame>{
            0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c, 0x70, 0x10, 0x00, 0x05, c.mt, 0xf7}));
      }
    }
  }

  // (b) Neutral timing (60): the Add alone, and no 70 10|p frame is ever sent.
  {
    Peer peer;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 1000;
    peer.pullLane(reader, 0, now);
    peer.receivedFrames.clear();
    assert(reader.applyDrumEdit({1, 3, 0, 0, 16, 6, DrumEditOp::Add, 60, 100, 120, false, true, 60}));
    peer.run(reader, now);
    assert(reader.editSucceeded());
    assert(countWrites(peer, 0x10, 12) == 0 && peer.timingWrites == 0);
    assert(peer.lanes[0].raw[0][6][3] == 60);
  }

  // Failures after the hit is verified. Code 5 (hit written, timing not applied) only
  // when the target differs in micro timing alone, or no timing packet was accepted
  // and nothing conflicted. Everything else after the Add is Unknown (3). In every
  // case nothing more is sent after the failure (no retry, no delete).
  struct Mode {
    const char* name;
    void (*setup)(Peer&);
    uint8_t expectCode;
    bool timingReachedDevice;
  };
  const Mode modes[] = {
      {"target timing ignored", [](Peer& p) { p.timingIgnored = true; }, 5, true},
      {"target timing wrong", [](Peer& p) { p.timingWrong = true; }, 5, true},
      {"USB replug after verify", [](Peer& p) { p.replugAfterVerify = true; }, 3, false},
      {"wrong note on timing", [](Peer& p) { p.disturbOnTiming = 4; }, 3, true},
      {"wrong velocity on timing", [](Peer& p) { p.disturbOnTiming = 5; }, 3, true},
      {"witness changed", [](Peer& p) { p.disturbOnTiming = 1; }, 3, true},
      {"slot changed", [](Peer& p) { p.disturbOnTiming = 3; }, 3, true},
      {"project changed", [](Peer& p) { p.disturbOnTiming = 2; }, 3, true},
      {"partial SysEx", [](Peer& p) { p.cutTiming = true; }, 3, false},
      {"read timeout after timing", [](Peer& p) { p.silentAfterTiming = true; }, 3, true},
      {"failure before first packet", [](Peer& p) { p.stopAfterVerify = true; }, 5, false},
  };
  for (const Mode& m : modes) {
    Peer peer;
    m.setup(peer);
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 1000;
    peer.pullLane(reader, 0, now);
    peer.receivedFrames.clear();
    assert(reader.applyDrumEdit({1, 3, 0, 0, 16, 7, DrumEditOp::Add, 60, 100, 120, false, true, 90}));
    peer.run(reader, now, 8000);
    assert(reader.editFinished());
    assert(reader.editOutcomeCode() == m.expectCode);
    assert(!reader.editSucceeded());
    assert(peer.lanes[0].hasHit[0][7]);      // the hit itself was written and verified
    assert(countWrites(peer, 0x00, 15) == 1);  // one Add
    assert(countWrites(peer, 0x10, 12) == (m.timingReachedDevice ? 1u : 0u));
    assert(peer.timingWrites == (m.timingReachedDevice ? 1u : 0u));
    assert(countWrites(peer, 0x20, 11) == 0);  // nothing more sent
    if (std::strcmp(m.name, "target timing ignored") == 0) {
      assert(peer.lanes[0].raw[0][7][3] == kDrumDefaultMicrotiming);
    }
  }
}


// REPLACE (Delete of a non-default hit, exact bytes, no force). A hit with another
// velocity and micro timing is replaced; every mismatch or lock sends nothing.
void testReplaceExpected() {
  const std::array<uint8_t, 8> other{60, 80, 0, 90, 0, 120, 0, 0};
  {
    Peer peer;
    peer.lanes[0].hasHit[0][3] = true;
    peer.lanes[0].raw[0][3] = {60, 80, 0, 90, 0, 120};
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 1000;
    peer.pullLane(reader, 0, now);
    peer.receivedFrames.clear();
    assert(reader.applyDrumEdit({1, 3, 0, 0, 16, 3, DrumEditOp::Delete, 60, 100, 120, false,
                                 false, 60, true, other}));
    peer.run(reader, now);
    assert(reader.editSucceeded());
    assert(!peer.lanes[0].hasHit[0][3]);
    assert(countWrites(peer, 0x20, 11) == 1);
    // Then the Add of the copied hit (velocity and timing), as its own edit.
    assert(reader.applyDrumEdit({1, 3, 0, 0, 16, 3, DrumEditOp::Add, 62, 127, 250, false, true, 10}));
    peer.run(reader, now);
    assert(reader.editSucceeded());
    assert(peer.lanes[0].hasHit[0][3] && peer.lanes[0].raw[0][3][1] == 127);
    assert(peer.lanes[0].raw[0][3][3] == 10);
  }

  struct Refusal {
    const char* name;
    void (*setup)(Peer&);
    std::array<uint8_t, 8> expected;
    uint8_t code;  // 2 Refused, 4 Locked
  };
  const Refusal refusals[] = {
      {"param lock", [](Peer& p) {
         p.lanes[0].hasHit[0][3] = true; p.lanes[0].raw[0][3] = {60, 80, 0, 90, 0, 120};
         p.lanes[0].paramLock[0][3] = {0x02, 0x10}; }, other, 4},
      {"cond lock", [](Peer& p) {
         p.lanes[0].hasHit[0][3] = true; p.lanes[0].raw[0][3] = {60, 80, 0, 90, 0, 120};
         p.lanes[0].condLock[0][3] = 2; }, other, 4},
      {"unreadable lock", [](Peer& p) {
         p.lanes[0].hasHit[0][3] = true; p.lanes[0].raw[0][3] = {60, 80, 0, 90, 0, 120};
         p.silentProbeGroup = 0x50; }, other, 2},
      {"custom retrigger", [](Peer& p) {
         p.lanes[0].hasHit[0][3] = true; p.lanes[0].raw[0][3] = {60, 80, 2, 90, 0, 120}; },
         std::array<uint8_t, 8>{60, 80, 2, 90, 0, 120, 0, 0}, 4},
      {"changed bytes", [](Peer& p) {
         p.lanes[0].hasHit[0][3] = true; p.lanes[0].raw[0][3] = {60, 81, 0, 90, 0, 120}; }, other, 2},
  };
  for (const Refusal& rf : refusals) {
    Peer peer;
    rf.setup(peer);
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 1000;
    peer.pullLane(reader, 0, now);
    peer.receivedFrames.clear();
    assert(reader.applyDrumEdit({1, 3, 0, 0, 16, 3, DrumEditOp::Delete, 60, 100, 120, false,
                                 false, 60, true, rf.expected}));
    peer.run(reader, now);
    assert(reader.editFinished() && !reader.editSucceeded());
    assert(reader.editOutcomeCode() == rf.code);
    assert(peer.lanes[0].hasHit[0][3]);       // the hit stays
    assert(countWrites(peer, 0x20, 11) == 0);  // nothing sent: no Delete
    assert(countWrites(peer, 0x00, 15) == 0 && countWrites(peer, 0x10, 12) == 0);
    (void)rf.name;
  }
}

void testHappyBoundariesAndMixedLengths() {
  Peer peer;
  // Mixed slots/lengths: lane 0 slot 0 len 16; lane 3 slot 2 len 1; lane 6 slot 1 len 128.
  peer.lanes[3].slot = 2;
  peer.lanes[3].steps[2] = 1;
  peer.lanes[6].slot = 1;
  peer.lanes[6].steps[1] = 128;
  // Neighbor witness hits must survive bit-for-bit (including non-default retrig/micro).
  peer.lanes[0].hasHit[0][1] = true;
  peer.lanes[0].raw[0][1] = {62, 110, 2, 58, 0, 90};

  Reader reader({true, true, true, true, 0}, 0x3ffffu);
  uint32_t now = 1000;
  peer.pullLane(reader, 0, now);

  // Boundaries 0 and 15 on lane 0 (empty target steps).
  for (uint8_t step : {uint8_t(0), uint8_t(15)}) {
    assert(reader.applyDrumEdit({1, 3, 0, 0, 16, step, DrumEditOp::Add, 60, 100, 120, false}));
    peer.run(reader, now);
    assert(reader.editFinished() && reader.editSucceeded());
    assert(peer.lanes[0].hasHit[0][step]);
  }
  // Witness step 1 preserved untouched.
  assert(peer.lanes[0].hasHit[0][1]);
  assert((peer.lanes[0].raw[0][1] == std::array<uint8_t, 6>{62, 110, 2, 58, 0, 90}));

  // 1-step track (steps == 1, no neighbor witness).
  assert(reader.applyDrumEdit({1, 3, 3, 2, 1, 0, DrumEditOp::Add, 60, 100, 120, false}));
  peer.run(reader, now);
  assert(reader.editFinished() && reader.editSucceeded());
  assert(peer.lanes[3].hasHit[2][0]);

  // Boundaries 16 and 127 on 128-step lane 6, then delete step 127.
  for (uint8_t step : {uint8_t(16), uint8_t(127)}) {
    assert(reader.applyDrumEdit({1, 3, 6, 1, 128, step, DrumEditOp::Add, 60, 100, 120, false}));
    peer.run(reader, now);
    assert(reader.editFinished() && reader.editSucceeded());
    assert(peer.lanes[6].hasHit[1][step]);
  }
  assert(reader.applyDrumEdit({1, 3, 6, 1, 128, 127, DrumEditOp::Delete, 60, 100, 120, false}));
  peer.run(reader, now);
  assert(reader.editFinished() && reader.editSucceeded());
  assert(!peer.lanes[6].hasHit[1][127]);
  assert(peer.lanes[6].hasHit[1][16]);
}

void testPreflightRefusalsAndLocks() {
  Peer peer;
  Reader reader({true, true, true, true, 0}, 0x3ffffu);
  uint32_t now = 2000;
  peer.pullLane(reader, 0, now);

  auto expectRefusedZeroWrites = [&](const DrumEditRequest& req, uint8_t expectedCode = 2) {
    const unsigned writesBefore = peer.txWrites;
    assert(reader.applyDrumEdit(req));
    peer.run(reader, now);
    assert(reader.editFinished() && !reader.editSucceeded());
    assert(reader.editOutcomeCode() == expectedCode);
    assert(peer.txWrites == writesBefore);
  };

  // Wrong USB generation.
  expectRefusedZeroWrites({99, 3, 0, 0, 16, 0, DrumEditOp::Add});
  // Playing (status == 1).
  peer.status = 1;
  expectRefusedZeroWrites({1, 3, 0, 0, 16, 0, DrumEditOp::Add});
  peer.status = 0;
  // Project changed on device.
  expectRefusedZeroWrites({1, 2, 0, 0, 16, 0, DrumEditOp::Add});
  // Wrong track type (!= 1).
  peer.lanes[0].type = 0;
  expectRefusedZeroWrites({1, 3, 0, 0, 16, 0, DrumEditOp::Add});
  peer.lanes[0].type = 1;
  // Slot mismatch.
  expectRefusedZeroWrites({1, 3, 0, 1, 16, 0, DrumEditOp::Add});
  // Duplicate Add on existing hit & Delete on empty step.
  peer.lanes[0].hasHit[0][4] = true;
  peer.lanes[0].raw[0][4] = {60, 100, 0, 60, 0, 120};
  expectRefusedZeroWrites({1, 3, 0, 0, 16, 4, DrumEditOp::Add});
  expectRefusedZeroWrites({1, 3, 0, 0, 16, 5, DrumEditOp::Delete});

  // Delete custom velocity/micro/note/retrig -> Locked (4).
  peer.lanes[0].raw[0][4] = {60, 115, 0, 60, 0, 120};
  expectRefusedZeroWrites({1, 3, 0, 0, 16, 4, DrumEditOp::Delete}, 4);
  // Reset raw to default, attach param lock -> Locked (4).
  peer.lanes[0].raw[0][4] = {60, 100, 0, 60, 0, 120};
  peer.lanes[0].paramLock[0][4] = {0x01, 0x20};
  expectRefusedZeroWrites({1, 3, 0, 0, 16, 4, DrumEditOp::Delete}, 4);
  // Clear param lock, attach cond lock != 0 -> Locked (4).
  peer.lanes[0].paramLock[0][4].clear();
  peer.lanes[0].condLock[0][4] = 3;
  expectRefusedZeroWrites({1, 3, 0, 0, 16, 4, DrumEditOp::Delete}, 4);

  // Add on an empty step carrying an unseen param lock or cond lock -> Locked (4), zero writes.
  peer.lanes[0].paramLock[0][5] = {0x02, 0x10};
  expectRefusedZeroWrites({1, 3, 0, 0, 16, 5, DrumEditOp::Add}, 4);
  peer.lanes[0].paramLock[0][5].clear();
  peer.lanes[0].condLock[0][5] = 2;
  expectRefusedZeroWrites({1, 3, 0, 0, 16, 5, DrumEditOp::Add}, 4);
  peer.lanes[0].condLock[0][5] = -1;
  assert(!reader.drumLockReadFailed());

  // An unreadable cond-lock reply (2 payload bytes) is not a lock: Refused, zero writes,
  // and the dedicated lock-read-failure flag is set. Empty Add and default-hit Delete.
  peer.condLockUnsupported = true;
  expectRefusedZeroWrites({1, 3, 0, 0, 16, 5, DrumEditOp::Add}, 2);
  assert(reader.drumLockReadFailed());
  expectRefusedZeroWrites({1, 3, 0, 0, 16, 4, DrumEditOp::Delete}, 2);
  assert(reader.drumLockReadFailed());
  peer.condLockUnsupported = false;
  // A later ordinary refusal (duplicate Add on a default hit) starts with the flag cleared.
  expectRefusedZeroWrites({1, 3, 0, 0, 16, 4, DrumEditOp::Add}, 2);
  assert(!reader.drumLockReadFailed());

  // A second Enter confirms exactly the hit read when the lock was reported.
  // An external edit can arrive without a notification between those keys.
  DrumEditRequest confirmed{1, 3, 0, 0, 16, 4, DrumEditOp::Delete, 60, 100, 120, true};
  expectRefusedZeroWrites({1, 3, 0, 0, 16, 4, DrumEditOp::Delete}, 4);
  confirmed.expectedRaw = reader.drumEditReadback();
  peer.lanes[0].raw[0][4][1] = 121;
  expectRefusedZeroWrites(confirmed);
  assert(peer.lanes[0].hasHit[0][4]);
  peer.lanes[0].raw[0][4][1] = 100;
  assert(reader.applyDrumEdit(confirmed));
  peer.run(reader, now);
  assert(reader.editFinished() && reader.editSucceeded());
  assert(!peer.lanes[0].hasHit[0][4]);
}

void testSilentLockProbesAndCancel() {
  Peer peer;
  Reader reader({true, true, true, true, 0}, 0x3ffffu);
  uint32_t now = 9000;
  peer.pullLane(reader, 0, now);

  // Silence on a lock probe is an unreadable lock: Refused (2), flag set, zero writes.
  // Silence on an ordinary probe (step read) is a plain Refused: flag clear.
  auto expectSilent = [&](uint8_t group, bool lockFlag) {
    const unsigned writesBefore = peer.txWrites;
    peer.silentProbeGroup = group;
    assert(reader.applyDrumEdit({1, 3, 0, 0, 16, 5, DrumEditOp::Add, 60, 100, 120, false}));
    peer.run(reader, now);
    peer.silentProbeGroup = 0;
    assert(reader.editFinished() && !reader.editSucceeded());
    assert(reader.editOutcomeCode() == 2);
    assert(reader.drumLockReadFailed() == lockFlag);
    assert(peer.txWrites == writesBefore);
  };
  expectSilent(0x60, true);   // cond-lock probe never answered
  expectSilent(0x50, true);   // param-lock probe never answered
  expectSilent(0x40, false);  // ordinary step-read probe never answered

  // A user cancel while a cond-lock probe is outstanding is a plain Refused, not a lock read failure.
  peer.silentProbeGroup = 0x60;
  const unsigned writesBeforeCancel = peer.txWrites;
  assert(reader.applyDrumEdit({1, 3, 0, 0, 16, 5, DrumEditOp::Add, 60, 100, 120, false}));
  unsigned pktCounter = 0;
  for (int i = 0; i < 40; ++i) {  // 80 ms: well under the 750 ms reply timeout
    reader.service(now, 1, true, true, true, [&](const Packet& p) {
      return peer.acceptPacket(p, ++pktCounter);
    });
    auto q = std::move(peer.txToHost);
    peer.txToHost.clear();
    for (const auto& p : q) reader.receive(p, now, 1);
    now += 2;
  }
  reader.cancelEdit();
  peer.run(reader, now);
  peer.silentProbeGroup = 0;
  assert(reader.editFinished() && !reader.editSucceeded());
  assert(reader.editOutcomeCode() == 2);
  assert(!reader.drumLockReadFailed());
  assert(peer.txWrites == writesBeforeCancel);
}

void testDrumDisconnects() {
  unsigned cuts = 0;
  for (const auto op : {DrumEditOp::Add, DrumEditOp::Delete}) {
    for (unsigned cut = 1; ; ++cut) {
      Reader reader({true, true, true, true, 0}, 0x3ffffu);
      Peer peer;
      auto& lane = peer.lanes[0];
      const std::array<uint8_t, 6> neighbor{60, 91, 0, 60, 0, 120};
      lane.hasHit[0][5] = true;
      lane.raw[0][5] = neighbor;
      if (op == DrumEditOp::Delete) {
        lane.hasHit[0][4] = true;
        lane.raw[0][4] = {60, 100, 0, 60, 0, 120};
      }
      uint32_t now = 0;
      peer.pullLane(reader, 0, now);
      const DrumEditRequest request{1, 3, 0, 0, 16, 4, op};
      assert(reader.applyDrumEdit(request));
      unsigned sent = 0;
      bool started = false;
      while (now < 3000 && !reader.editFinished()) {
        reader.service(++now, 1, true, true, true, [&](const Packet& p) {
          if (p.bytes[1] == 0xf0 && p.bytes[3] == 0x10) started = true;
          return peer.acceptPacket(p, ++sent);
        });
        // An edit already being checked or verified must keep ownership.
        if (sent && !reader.editFinished()) assert(!reader.applyDrumEdit(request));
        if (sent == cut) break;
        for (const auto& p : peer.txToHost) reader.receive(p, now, 1);
        peer.txToHost.clear();
      }
      if (sent < cut) {
        assert(reader.editSucceeded() && peer.txWrites == 1);
        break;
      }
      ++cuts;
      reader.service(++now, 1, false, false, true, [](Packet) { assert(false); return false; });
      assert(!reader.editSucceeded() && reader.editFinished() && reader.editUnknown() == started);
      const auto writes = peer.txWrites;
      peer.rxAsm.reset();
      const auto late = std::move(peer.txToHost);
      peer.txToHost.clear();
      ++peer.generation;
      reader.service(++now, 2, true, true, true, [](Packet) { assert(false); return false; });
      for (const auto& p : late) reader.receive(p, now, 1);
      if (started) assert(!reader.applyDrumEdit(request));
      peer.pullLane(reader, 0, now);
      assert(!reader.editUnknown() && !reader.editSucceeded());
      assert(reader.drumView()->usbGeneration == 2 && reader.drumView()->hit(4) == lane.hasHit[0][4]);
      assert(peer.txWrites == writes && writes <= 1 && lane.hasHit[0][5] && lane.raw[0][5] == neighbor);
      if (op == DrumEditOp::Add && writes) {
        auto duplicate = request;
        duplicate.usbGeneration = 2;
        assert(reader.applyDrumEdit(duplicate));
        peer.run(reader, now);
        assert(!reader.editSucceeded() && peer.txWrites == 1);
      }
    }
  }
  std::printf("SEQTRAK disconnected after %u drum TX packet boundaries PASS\n", cuts);
}

void testUnknownLocksAndResolution() {
  // 1) Verify mismatch on target step -> Unknown + lock + resolved by fresh pull of (project, lane, slot).
  {
    Peer peer;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 3000;
    peer.pullLane(reader, 2, now);
    peer.verifyFailOnTarget = true;
    assert(reader.applyDrumEdit({1, 3, 2, 0, 16, 8, DrumEditOp::Add}));
    peer.run(reader, now);
    assert(reader.editFinished() && reader.editUnknown() && reader.unknownIsDrum());
    assert(!reader.request(0));
    assert(!reader.requestDrum(0));
    assert(!reader.applyDrumEdit({1, 3, 2, 0, 16, 9, DrumEditOp::Add}));
    // Fresh pull of affected lane 2 clears Unknown lock.
    peer.verifyFailOnTarget = false;
    peer.pullLane(reader, 2, now);
    assert(!reader.editUnknown());
    assert(reader.applyDrumEdit({1, 3, 2, 0, 16, 9, DrumEditOp::Add}));
    peer.run(reader, now);
    assert(reader.editFinished() && reader.editSucceeded());
  }

  // 2) Witness corruption -> Unknown.
  {
    Peer peer;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 4000;
    peer.pullLane(reader, 1, now);
    peer.corruptWitnessAfterWrite = true;
    assert(reader.applyDrumEdit({1, 3, 1, 0, 16, 2, DrumEditOp::Add}));
    peer.run(reader, now);
    assert(reader.editFinished() && reader.editUnknown());
  }

  // 3) Context change during TX -> Unknown.
  {
    Peer peer;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 5000;
    peer.pullLane(reader, 1, now);
    peer.projectFlipBeforeWrite = true;
    assert(reader.applyDrumEdit({1, 3, 1, 0, 16, 2, DrumEditOp::Add}));
    peer.run(reader, now);
    assert(reader.editFinished() && reader.editUnknown());
  }

  // 4) Partial TX drop -> Unknown & failed state until USB generation change resets connection.
  {
    Peer peer;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 6000;
    peer.pullLane(reader, 0, now);
    peer.dropMidWrite = true;
    assert(reader.applyDrumEdit({1, 3, 0, 0, 16, 2, DrumEditOp::Add}));
    peer.run(reader, now);
    assert(reader.editFinished() && reader.editUnknown());
    peer.dropMidWrite = false;
    peer.generation = 2;
    peer.rxAsm.reset();
    peer.pullLane(reader, 0, now);
    assert(!reader.editUnknown());
  }

  // 5) Timeout on verify read -> Unknown.
  {
    Peer peer;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 7000;
    peer.pullLane(reader, 0, now);
    peer.timeoutOnVerifyStep = true;
    assert(reader.applyDrumEdit({1, 3, 0, 0, 16, 2, DrumEditOp::Add}));
    peer.run(reader, now, 10000);
    assert(reader.editFinished() && reader.editUnknown());
  }
}

void testInactiveLaneNotifications() {
  Peer peer;
  Reader reader({true, true, true, true, 0}, 0x3ffffu);
  uint32_t now = 8000;
  // Start reading lane 0, deliver notification for INACTIVE lane 4 mid-scan!
  assert(reader.requestDrum(0));
  for (int i = 0; i < 3; ++i) {
    reader.service(now, 1, true, true, true, [&](const Packet& p) {
      unsigned dummy = 0;
      return peer.acceptPacket(p, dummy);
    });
    if (i == 1) {
      peer.pushNotify({0x70, 0x04, 0x00, 0x03, 60, 100, 0x00, 0x78});
      peer.pushNotify({0x30, 0x55, 0x0f, 0x02});
    }
    auto q = std::move(peer.txToHost);
    peer.txToHost.clear();
    for (const auto& p : q) reader.receive(p, now, 1);
    now += 2;
  }
  const uint8_t mask = reader.takeDrumDirtyMask();
  assert((mask & (1u << 4)) != 0);
  assert((mask & (1u << 5)) != 0);
  assert(reader.status() == SessionState::Reading);  // Lane 0 scan survived!

  // Finish lane 0 pull, then deliver project change -> sets all 7 bits (0x7f).
  for (int i = 0; i < 4000 && !reader.drumView(); ++i) {
    reader.service(now, 1, true, true, true, [&](const Packet& p) {
      unsigned dummy = 0;
      return peer.acceptPacket(p, dummy);
    });
    auto q = std::move(peer.txToHost);
    peer.txToHost.clear();
    for (const auto& p : q) reader.receive(p, now, 1);
    now += 2;
  }
  assert(reader.drumView() && reader.drumView()->globalPart == 0);
  (void)reader.takeDrumDirtyMask();
  peer.pushNotify({0x01, 0x10, 0x15, 0x05});
  for (const auto& p : peer.txToHost) reader.receive(p, now, 1);
  peer.txToHost.clear();
  assert(reader.takeDrumDirtyMask() == 0x7fu);
}

}  // namespace

void testBusyUsbReadRecoveryAndDuringWriteNotify() {
  // 1) Busy USB buffer mid-READ (50ms TX timeout) terminates with 05 F7 00 00,
  // does NOT permanently lock the wire (!wireLocked()), and recovers without replug.
  {
    Peer peer;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 9000;
    peer.pullLane(reader, 0, now);

    assert(reader.requestDrum(1));
    unsigned acceptCount = 0;
    bool usbBusy = false;
    bool sawTerminator = false;
    for (int i = 0; i < 60; ++i) {
      reader.service(now, 1, true, true, true, [&](const Packet& p) {
        if (usbBusy) return false;
        ++acceptCount;
        if (acceptCount == 1) {
          usbBusy = true;  // Sent first packet of read request, now USB buffer stalls > 50ms.
        }
        unsigned dummy = 0;
        return peer.acceptPacket(p, dummy);
      });
      now += 2;
      if (reader.status() == SessionState::TransportError) break;
    }
    assert(reader.status() == SessionState::TransportError);
    assert(reader.partial());
    assert(!reader.wireLocked());  // Must NOT hard-lock on a read stall!

    // Unblock USB buffer and inspect terminating 0xF7 packet.
    usbBusy = false;
    peer.rxAsm.reset();
    for (int i = 0; i < 400; ++i) {
      reader.service(now, 1, true, true, true, [&](const Packet& p) {
        if (p.bytes[0] == 5 && p.bytes[1] == 0xf7) sawTerminator = true;
        unsigned dummy = 0;
        return peer.acceptPacket(p, dummy);
      });
      now += 5;
      if (sawTerminator && !reader.partial()) break;
    }
    assert(sawTerminator && !reader.partial() && !reader.wireLocked());

    // Subsequent read on SAME USB generation (1) succeeds after quiet window!
    peer.txToHost.clear();
    peer.rxAsm.reset();
    peer.pullLane(reader, 1, now);
    assert(reader.drumView() && reader.drumView()->globalPart == 1);
  }

  // 2) Notifications on other drum lanes (e.g. lane 3 hit, lane 4 slot) arriving
  // DURING an active DrumStepEdit write on lane 0 are still captured in drumDirtyMask_.
  {
    Peer peer;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 15000;
    peer.pullLane(reader, 0, now);
    (void)reader.takeDrumDirtyMask();

    assert(reader.applyDrumEdit({1, 3, 0, 0, 16, 4, DrumEditOp::Add, 60, 100, 120, false}));
    bool injected = false;
    unsigned pktCounter = 0;
    for (int i = 0; i < 2000; ++i) {
      reader.service(now, 1, true, true, true, [&](const Packet& p) {
        return peer.acceptPacket(p, ++pktCounter);
      });
      if (!injected && peer.txWrites == 1) {
        injected = true;
        peer.pushNotify({0x70, 0x03, 0x00, 0x06, 60, 100, 0x00, 0x78});
        peer.pushNotify({0x30, 0x54, 0x0f, 0x01});
      }
      auto q = std::move(peer.txToHost);
      peer.txToHost.clear();
      for (const auto& p : q) reader.receive(p, now, 1);
      now += 2;
      if (reader.editFinished() && !reader.sysexTransferActive()) break;
    }
    assert(injected && reader.editFinished() && reader.editSucceeded());
    const uint8_t mask = reader.takeDrumDirtyMask();
    assert((mask & (1u << 3)) != 0);
    assert((mask & (1u << 4)) != 0);
  }
}

// Alt+E hit timing (DrumEditOp::Timing): an existing hit, the pinned 70 10|lane frame
// only, then a readback. Code 5 when only the micro timing reads back different; code 3
// when note, velocity, retrigger or gate changed; code 4 on a lock; nothing sent if the
// link is gone before the write.
void testHitTimingEdit() {
  auto timingReq = [](uint8_t mt, bool replace = true) {
    DrumEditRequest r{};
    r.usbGeneration = 1;
    r.project = 3;
    r.lane = 0;
    r.slot = 0;
    r.steps = 16;
    r.step = 4;
    r.op = DrumEditOp::Timing;
    r.note = 60;
    r.velocity = 100;
    r.gate = 120;
    r.microtiming = mt;
    r.replaceExpected = replace;
    r.expectedRaw = {60, 100, 0, 60, 0, 120, 0, 0};
    return r;
  };
  auto hitPeer = [](Peer& p) {
    p.lanes[0].hasHit[0][4] = true;
    p.lanes[0].raw[0][4] = {60, 100, 0, 60, 0, 120};
  };

  // Frame: F0 43 10 7F 1C 0C 70 (10|lane) 00 step mt F7; success reads the readback back.
  for (uint8_t mt : {uint8_t(0), uint8_t(90), uint8_t(119)}) {
    Peer peer;
    hitPeer(peer);
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 1000;
    peer.pullLane(reader, 0, now);
    peer.receivedFrames.clear();
    assert(reader.applyDrumEdit(timingReq(mt)));
    peer.run(reader, now);
    assert(reader.editFinished() && reader.editSucceeded() && reader.editOutcomeCode() == 1);
    assert(peer.lanes[0].hasHit[0][4] && peer.lanes[0].raw[0][4][3] == mt);
    assert(countWrites(peer, 0x10, 12) == 1);
    assert(countWrites(peer, 0x00, 15) == 0 && countWrites(peer, 0x20, 11) == 0);
    assert(reader.drumEditReadback()[0] == 60 && reader.drumEditReadback()[3] == mt);
    bool framed = false;
    for (const auto& f : peer.receivedFrames) {
      if (f.size == 12 && f.bytes[6] == 0x70 && f.bytes[7] == 0x10) {
        framed = true;
        assert(f.bytes[0] == 0xf0 && f.bytes[1] == 0x43 && f.bytes[2] == 0x10);
        assert(f.bytes[8] == 0x00 && f.bytes[9] == 4 && f.bytes[10] == mt && f.bytes[11] == 0xf7);
      }
    }
    assert(framed);
  }

  // Micro timing ignored by the device: code 5, and the hit stays on the device.
  {
    Peer peer;
    hitPeer(peer);
    peer.timingIgnored = true;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 1000;
    peer.pullLane(reader, 0, now);
    assert(reader.applyDrumEdit(timingReq(90)));
    peer.run(reader, now);
    assert(reader.editFinished() && reader.editOutcomeCode() == 5);
    assert(peer.lanes[0].hasHit[0][4] && peer.lanes[0].raw[0][4][3] == 60);
    assert(countWrites(peer, 0x10, 12) == 1);
  }

  // Note or velocity changed by the write: code 3 (CHECK DEVICE), nothing more is sent.
  for (unsigned disturb : {4u, 5u}) {
    Peer peer;
    hitPeer(peer);
    peer.disturbOnTiming = disturb;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 1000;
    peer.pullLane(reader, 0, now);
    assert(reader.applyDrumEdit(timingReq(90)));
    peer.run(reader, now);
    assert(reader.editFinished() && reader.editOutcomeCode() == 3);
    assert(countWrites(peer, 0x00, 15) == 0 && countWrites(peer, 0x20, 11) == 0);
  }

  // Locks on the target: code 4, nothing sent (param lock and cond lock).
  for (int kind : {0, 1}) {
    Peer peer;
    hitPeer(peer);
    if (kind == 0) {
      peer.lanes[0].paramLock[0][4] = {0x01, 0x20};
    } else {
      peer.lanes[0].condLock[0][4] = 1;
    }
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 1000;
    peer.pullLane(reader, 0, now);
    peer.receivedFrames.clear();
    assert(reader.applyDrumEdit(timingReq(90)));
    peer.run(reader, now);
    assert(reader.editFinished() && reader.editOutcomeCode() == 4);
    assert(countWrites(peer, 0x10, 12) == 0 && countWrites(peer, 0x00, 15) == 0 &&
           countWrites(peer, 0x20, 11) == 0);
  }

  // Link gone before the write: refused, nothing sent.
  {
    Peer peer;
    hitPeer(peer);
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 1000;
    peer.pullLane(reader, 0, now);
    peer.receivedFrames.clear();
    assert(reader.applyDrumEdit(timingReq(90)));
    reader.service(now, peer.generation, false, true, true, [](const Packet&) { return false; });
    assert(reader.editFinished() && reader.editOutcomeCode() == 2);
    assert(countWrites(peer, 0x10, 12) == 0 && peer.receivedFrames.empty());
  }

  // Start refusals: no replace, or a value outside 0..119. The boundary 119 starts.
  {
    Frame f{};
    assert(!encodeDrumMicroTiming(0, 4, 120, f));
    assert(encodeDrumMicroTiming(0, 4, 119, f));
    DrumStepEdit de;
    assert(!de.start(timingReq(90, false), 0));
    assert(!de.start(timingReq(120), 0));
    assert(de.start(timingReq(119), 0));
  }
  std::puts("hit timing edit (Timing op) PASS");
}

int main() {
  testRealHardwareTraceBytes();
  testCodecEncodingAndRejection();
  testHappyBoundariesAndMixedLengths();
  testPreflightRefusalsAndLocks();
  testUnknownLocksAndResolution();
  testDrumDisconnects();
  testSilentLockProbesAndCancel();
  testInactiveLaneNotifications();
  testBusyUsbReadRecoveryAndDuringWriteNotify();
  if (kBenchWrites) {
    testMicroTimingStage();
    testReplaceExpected();
    testHitTimingEdit();
  } else {
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    DrumEditRequest req{1, 3, 0, 0, 16, 4, DrumEditOp::Timing};
    req.replaceExpected = true;
    assert(!reader.applyDrumEdit(req));
    req.op = DrumEditOp::Delete;
    assert(!reader.applyDrumEdit(req));
    req.op = DrumEditOp::Add;
    req.replaceExpected = false;
    req.withTiming = true;
    assert(!reader.applyDrumEdit(req));
  }
  std::printf("sizeof(DrumStepEdit)=%zu sizeof(Reader)=%zu\n",
              sizeof(DrumStepEdit), sizeof(Reader));
  std::puts("SEQTRAK drum edit protocol PASS");
  return 0;
}
