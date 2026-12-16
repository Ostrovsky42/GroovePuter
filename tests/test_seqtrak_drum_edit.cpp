#include "src/midi/seqtrak/reader.h"
#include <array>
#include <cassert>
#include <cstdint>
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
    if (f.bytes[6] == 0x70 && (f.bytes[7] & 0xf0) == 0x10) assert(false && "70 1p forbidden");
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
  assert(!encodeDrumAdd(7, 0, 60, 100, 120, f));
  assert(!encodeDrumAdd(0, 128, 60, 100, 120, f));
  assert(!encodeDrumAdd(0, 0, 60, 0, 120, f));
  assert(!encodeDrumDelete(7, 0, f));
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

  // Forced Delete succeeds on locked step!
  assert(reader.applyDrumEdit({1, 3, 0, 0, 16, 4, DrumEditOp::Delete, 60, 100, 120, true}));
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

int main() {
  testRealHardwareTraceBytes();
  testCodecEncodingAndRejection();
  testHappyBoundariesAndMixedLengths();
  testPreflightRefusalsAndLocks();
  testUnknownLocksAndResolution();
  testSilentLockProbesAndCancel();
  testInactiveLaneNotifications();
  testBusyUsbReadRecoveryAndDuringWriteNotify();
  std::printf("sizeof(DrumStepEdit)=%zu sizeof(Reader)=%zu\n",
              sizeof(DrumStepEdit), sizeof(Reader));
  std::puts("SEQTRAK drum edit protocol PASS");
  return 0;
}
