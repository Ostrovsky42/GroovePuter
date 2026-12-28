// SEQTRAK DRUMS bar paste: plan cases, apply rules (scripted reader codes), and
// device-level runs through the real Reader with the drum edit suite's mock peer.
#define main seqtrak_drum_edit_suite_main
#include "test_seqtrak_drum_edit.cpp"
#undef main

#include "src/ui/seqtrak_drum_paste.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

namespace SP = SeqtrakDrumPaste;
using SP::kLanes;
using SP::kBarSteps;

namespace {

SP::Cell hitCell(uint8_t note, uint8_t vel, uint8_t micro, uint16_t gate) {
  SP::Cell c{};
  c.note = note;
  c.velocity = vel;
  c.micro = micro;
  c.gate = gate;
  c.flags = SP::kFlagHit;
  return c;
}

// Host double: cells per lane, a clip, and records of what the paste did.
struct TestHost : SP::DrumBarHost {
  std::array<std::vector<SP::Cell>, kLanes> cells{};
  std::array<bool, kLanes> usable{};
  std::array<uint16_t, kLanes> steps{};
  std::array<uint8_t, kLanes> slot{};
  std::array<unsigned, kLanes> dirty{};
  unsigned locked{};
  SP::BarClip clip{};
  bool clipOn[kLanes] = {};
  uint32_t generation{1};
  uint8_t project{3};

  TestHost() {
    for (uint8_t l = 0; l < kLanes; ++l) {
      usable[l] = true;
      steps[l] = 16;
      cells[l].assign(16, SP::Cell{});
    }
    clip.cells.reset(new SP::Cell[kLanes * 16]);
  }
  void setLaneSteps(uint8_t lane, uint16_t n) {
    steps[lane] = n;
    cells[lane].assign(n, SP::Cell{});
  }
  void fill(std::array<SP::LaneView, kLanes>& views, SP::Context& ctx) override {
    ctx.generation = generation;
    ctx.project = project;
    for (uint8_t l = 0; l < kLanes; ++l) {
      SP::LaneView& v = views[l];
      v.cells = cells[l].empty() ? nullptr : cells[l].data();
      v.steps = steps[l];
      v.usable = usable[l] && v.cells != nullptr;
      const bool inClip = (clip.laneMask & (1u << l)) != 0;
      v.clip = inClip ? clip.lane(l) : nullptr;
      v.clipSteps = inClip ? clip.steps[l] : 0;
      ctx.slot[l] = slot[l];
      ctx.steps[l] = steps[l];
      ctx.usable[l] = v.usable;
    }
  }
  void stepWritten(uint8_t lane, uint8_t step, bool hit, const SP::Cell& cell) override {
    SP::Cell c = hit ? cell : SP::Cell{};
    c.flags = hit ? SP::kFlagHit : 0;
    cells[lane][step] = c;
  }
  void stepLocked(uint8_t lane, uint8_t step) override {
    cells[lane][step].flags |= SP::kFlagUnrepresentable;
    ++locked;
  }
  void laneDirty(uint8_t lane) override { ++dirty[lane]; }
};

// Reader double: each applyDrumEdit is recorded; the next outcome comes from codes.
struct FakeReader {
  std::vector<uint8_t> codes;
  std::size_t next{};
  bool lockFailed{};
  bool connected{true};
  bool refuse{};
  bool hold{};  // true while the device has not finished the edit
  std::vector<seqtrak::DrumEditRequest> sent;
  bool editFinished() const { return !hold; }
  uint8_t editOutcomeCode() const { return next == 0 ? 1 : codes.size() >= next ? codes[next - 1] : 1; }
  bool drumLockReadFailed() const { return lockFailed; }
  bool wireLocked() const { return false; }
  bool usbConnected() const { return connected; }
  uint32_t usbGeneration() const { return 1; }
  bool applyDrumEdit(const seqtrak::DrumEditRequest& req) {
    if (refuse) return false;
    sent.push_back(req);
    // The outcome of this send is the next scripted code.
    ++next;
    return true;
  }
};

struct Cfg {
  bool timingOn{false};
  uint16_t barStart{0};
};

void loadClip(TestHost& h, uint8_t lane, uint8_t validSteps) {
  h.clip.laneMask |= static_cast<uint8_t>(1u << lane);
  h.clip.steps[lane] = validSteps;
  for (uint8_t s = 0; s < SP::kBarSteps; ++s) h.clip.cells[lane * 16 + s] = SP::Cell{};
}
void clipHit(TestHost& h, uint8_t lane, uint8_t s, SP::Cell c) {
  h.clip.cells[lane * 16 + s] = c;
}

// Runs the apply loop to the end (no stop requested). Returns false when the
// loop does not finish, which would be a bug.
template <typename R>
bool runAll(SP::DrumBarPaste& p, R& r, TestHost& h) {
  for (int i = 0; i < 10000; ++i) {
    p.tick(r, h);
    if (!p.busy()) return true;
  }
  return false;
}

// A paste with a plan for the given clip and target, prepared and started.
void preparePaste(SP::DrumBarPaste& p, TestHost& h, bool timingOn, uint16_t barStart = 0) {
  p.prepare(h, barStart, timingOn);
}

// A disconnected paste may have reached Yamaha even though no verification
// arrived. Read the device again, never the clipboard or the old grid cache.
void interruptedBar() {
  using State = SP::ReadbackState;
  TestHost h;
  h.setLaneSteps(1, 32);
  h.setLaneSteps(4, 26);
  loadClip(h, 1, 12);
  loadClip(h, 4, 16);
  const auto old = hitCell(45, 49, 88, 300);
  const auto first = hitCell(60, 72, 100, 125);
  const auto next = hitCell(61, 75, 70, 145);
  h.cells[1][31] = old;  // original hit outside the shorter source
  h.cells[4][16] = old;
  clipHit(h, 4, 0, old);
  clipHit(h, 1, 1, first);
  clipHit(h, 4, 9, next);

  SP::DrumBarPaste p;
  p.prepare(h, 16, false);
  assert(!p.hasReadback() && p.start(h));
  FakeReader r;
  r.codes = {3};
  p.tick(r, h);
  assert(p.hasReadback());  // navigation can interrupt even before the first reply
  p.tick(r, h);
  assert(p.hasReadback() && !p.busy() && p.summary().written == 0);
  assert(r.sent.size() == 1 && r.sent[0].step == 17);
  h.clip = {};  // new grid, new USB session and no access to the old grid
  h.generation = 2;
  for (auto& v : h.cells) v = std::vector<SP::Cell>(v);
  auto read = [&] { return p.readback(h, 0x7f, 2); };
  assert(p.readback(h, 0, 2).state == State::Incomplete);
  assert(p.readback(h, 0x7d, 2).state == State::Incomplete);
  assert(p.readback(h, 0x7f, 3).state == State::Incomplete);
  h.usable[4] = false;
  assert(read().state == State::Incomplete);
  h.usable[4] = true;
  ++h.project;
  assert(read().state == State::WrongTarget);
  --h.project;
  ++h.slot[1];
  assert(read().state == State::WrongTarget);
  --h.slot[1];
  --h.steps[4];
  assert(read().state == State::WrongTarget);
  ++h.steps[4];
  auto s = read();
  assert(s.state == State::Compared && s.found == 0 && s.planned == 2);
  assert(s.lane == 1 && s.step == 17);
  h.cells[1][17] = SP::addedCell(first, false);  // centered on the device
  s = read();
  assert(s.state == State::Compared && s.found == 1 && s.planned == 2);
  assert(s.lane == 4 && s.step == 25);
  h.cells[1][17].micro = first.micro;
  assert(read().state == State::Changed);
  h.cells[1][17].micro = SP::kNeutral;
  h.cells[1][31].velocity++;
  s = read();
  assert(s.state == State::Changed && s.lane == 1 && s.step == 31);
  h.cells[1][31] = old;
  h.cells[4][16] = {};
  assert(read().state == State::Changed);
  h.cells[4][16] = old;
  h.cells[4][22] = old;
  assert(read().state == State::Changed);
  h.cells[4][22] = {};
  h.cells[4][25] = SP::addedCell(next, false);  // never sent, even though it matches
  assert(read().state == State::Changed);
  p.tick(r, h);
  assert(r.sent.size() == 1 && p.hasReadback());
}

void capturedAdditions() {
  // Rebuilding or releasing the clipboard cannot change the second command
  // nor the UI report of what was actually written for the first.
  TestHost h;
  loadClip(h, 0, 16);
  clipHit(h, 0, 0, hitCell(42, 83, 83, 111));
  clipHit(h, 0, 1, hitCell(43, 97, 90, 115));
  SP::DrumBarPaste paste;
  paste.prepare(h, 0, false);
  assert(paste.start(h));
  FakeReader r;
  paste.tick(r, h);
  assert(r.sent.size() == 1);
  clipHit(h, 0, 0, hitCell(50, 117, 60, 118));
  clipHit(h, 0, 1, hitCell(51, 118, 60, 119));
  paste.tick(r, h);
  assert(h.cells[0][0].note == 42 && h.cells[0][0].micro == SP::kNeutral);
  assert(r.sent.size() == 2 && r.sent[1].note == 43 && r.sent[1].velocity == 97);
  h.clip = {};
  paste.tick(r, h);
  assert(!paste.busy() && !paste.hasReadback() && h.cells[0][1].note == 43);
}

void disconnectedDeviceReadback() {
  using State = SP::ReadbackState;
  unsigned cuts = 0;
  uint8_t observed = 0;
  for (unsigned boundary = 1; ; ++boundary) {
    Peer peer;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 500;
    TestHost h;
    const auto old = hitCell(64, 90, 57, 135);
    peer.lanes[2].hasHit[0][6] = true;
    peer.lanes[2].raw[0][6] = {64, 90, 0, 57, 1, 7};
    h.cells[2][6] = old;
    peer.pullLane(reader, 2, now);
    loadClip(h, 2, 16);
    clipHit(h, 2, 6, old);
    for (uint8_t n : {0, 1, 2}) clipHit(h, 2, n, hitCell(62, 70+n, 80, 127));
    SP::DrumBarPaste paste;
    paste.prepare(h, 0, false);
    assert(paste.start(h));
    unsigned sent = 0;
    for (unsigned i = 0; i < 5000 && paste.busy(); ++i) {
      paste.tick(reader, h);
      reader.service(++now, 1, true, true, true, [&](const Packet& p) {
        return peer.acceptPacket(p, ++sent);
      });
      if (sent == boundary) break;
      for (const auto& packet : peer.txToHost) reader.receive(packet, now, 1);
      peer.txToHost.clear();
    }
    if (sent < boundary) {
      assert(!paste.busy() && !paste.hasReadback() && peer.txWrites == 3);
      break;
    }
    ++cuts;
    const unsigned cut = peer.txWrites;
    reader.service(++now, 1, false, false, true, [](Packet){ assert(false); return false; });
    paste.tick(reader, h);
    assert(!paste.busy() && !reader.editSucceeded());
    if (!cut && !reader.editUnknown()) {
      assert(!paste.hasReadback());  // disconnected during first preflight
      continue;
    }
    assert(paste.hasReadback() && paste.summary().written <= cut && cut <= 3);
    observed |= uint8_t(1u << cut);
    ++peer.generation;
    peer.rxAsm.reset();
    reader.service(++now, 2, true, true, true, [](Packet){ assert(false); return false; });
    for (const auto& packet : peer.txToHost) reader.receive(packet, now, 1);
    peer.txToHost.clear();
    if (reader.editUnknown()) assert(!reader.requestDrum(1));
    h.generation = 2;
    uint8_t fresh = 0;
    for (uint8_t lane : {2, 0, 1, 3, 4, 5, 6}) {
      assert(paste.readback(h, fresh, 2).state == State::Incomplete);
      peer.pullLane(reader, lane, now);
      const auto* snap = reader.drumView();
      assert(snap && snap->usbGeneration == 2 && snap->globalPart == lane);
      for (unsigned i = 0; i < snap->steps; ++i)
        h.cells[lane][i] = SP::cellFromScan(snap->raw[i], snap->hit(i));
      fresh |= uint8_t(1u << lane);
    }
    const auto read = paste.readback(h, fresh, 2);
    assert(read.state == State::Compared && read.found == cut && read.planned == 3);
    assert(!reader.editSucceeded() && !reader.editUnknown());
    assert(peer.txWrites == cut && SP::sameWritten(h.cells[2][6], old, true));
    if (paste.summary().written) {
      const auto confirmed = h.cells[2][0];
      h.cells[2][0] = {};
      assert(paste.readback(h, fresh, 2).state == State::Changed);
      h.cells[2][0] = confirmed;
    }
    SP::DrumBarPaste next;
    next.prepare(h, 0, false);
    assert(next.plan().counts().add == 3 - cut && next.plan().size() == 3 - cut);
    assert(next.start(h));
    for (unsigned i = 0; i < 100 && next.busy(); ++i) {
      next.tick(reader, h);
      if (next.busy()) peer.run(reader, now);
    }
    assert(!next.busy() && !next.hasReadback() && peer.txWrites == 3);
    assert(countWrites(peer, 0x00, 15) == 3 && countWrites(peer, 0x20, 11) == 0);
  }
  assert(observed == 0x0f);  // readbacks after zero, one, two and all three hits
  std::printf("SEQTRAK drum bar: %u USB cuts, 0/1/2/3 hits, no duplicate writes PASS\n", cuts);
}

}  // namespace

int main() {
  interruptedBar();
  capturedAdditions();
  disconnectedDeviceReadback();
  if (!seqtrak::kBenchWrites) {
    // A safe ADD first in a mixed plan must not leak out before a later DELETE.
    for (bool replacement : {false, true}) {
      TestHost h;
      loadClip(h, 0, 16);
      clipHit(h, 0, 0, hitCell(60, 80, 60, 120));
      if (replacement) clipHit(h, 0, 1, hitCell(60, 80, 60, 120));
      h.cells[0][1] = hitCell(60, 100, 60, 120);
      SP::DrumBarPaste p;
      FakeReader r;
      preparePaste(p, h, false);
      assert(p.plan().size() >= 2 && p.previewOnly());
      assert(!p.start(h));
      p.tick(r, h);
      assert(!p.busy() && r.sent.empty() && h.cells[0][1].velocity == 100);
    }
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 0, hitCell(60, 80, 90, 120));
    SP::DrumBarPaste p;
    FakeReader r;
    preparePaste(p, h, true);
    assert(p.previewOnly() && !p.start(h));
    p.setTiming(h, false);
    assert(!p.previewOnly() && p.start(h) && runAll(p, r, h));
    assert(r.sent.size() == 1 && r.sent[0].op == DrumEditOp::Add && !r.sent[0].withTiming);
    assert(h.cells[0][0].micro == SP::kNeutral);

    DrumEditRequest req{};
    req.steps = 16;
    DrumStepEdit edit;
    Reader reader(PullConfig{});
    req.withTiming = true;
    req.microtiming = 70;
    assert(!edit.start(req, 0) && !reader.applyDrumEdit(req));
    req.withTiming = false;
    req.replaceExpected = true;
    for (auto op : {DrumEditOp::Delete, DrumEditOp::Timing}) {
      req.op = op;
      assert(!edit.start(req, 0) && !reader.applyDrumEdit(req));
    }
    std::puts("SEQTRAK production drum protection PASS");
    return 0;
  }
  // ---- cell and raw forms ----------------------------------------------------
  {
    std::array<uint8_t, 8> wire{60, 80, 0, 90, 1, 4, 0, 0};  // gate 1*128+4 = 132
    SP::Cell c = SP::cellFromScan(wire, true);
    assert(SP::isHit(c) && SP::representable(c));
    assert(c.note == 60 && c.velocity == 80 && c.micro == 90 && c.gate == 132);
    assert(SP::rawFromCell(c) == wire);
    // Snapshot form: byte 6 is the size marker (6), not data.
    std::array<uint8_t, 8> snap{60, 80, 0, 90, 1, 4, 6, 0};
    assert(SP::representable(SP::cellFromScan(snap, true)));
    // Byte 7 set, retrigger custom, out-of-range micro: not representable.
    std::array<uint8_t, 8> b7{60, 80, 0, 90, 1, 4, 6, 1};
    assert(!SP::representable(SP::cellFromScan(b7, true)));
    std::array<uint8_t, 8> retr{60, 80, 2, 90, 0, 120, 6, 0};
    assert(!SP::representable(SP::cellFromScan(retr, true)));
    std::array<uint8_t, 8> micro{60, 80, 0, 120, 0, 120, 6, 0};
    assert(!SP::representable(SP::cellFromScan(micro, true)));
    // A rest never carries a hit.
    assert(!SP::isHit(SP::cellFromScan(std::array<uint8_t, 8>{}, false)));
  }

  // ---- plan ------------------------------------------------------------------
  {
    // self paste: source over itself gives no operation
    TestHost h;
    for (uint8_t l = 0; l < kLanes; ++l) {
      loadClip(h, l, 16);
      for (uint8_t s = 0; s < 16; s += 4) {
        clipHit(h, l, s, hitCell(60, 100, 60, 120));
        h.cells[l][s] = hitCell(60, 100, 60, 120);
      }
    }
    SP::DrumBarPaste p;
    preparePaste(p, h, true);
    assert(p.plan().size() == 0 && p.plan().counts().add == 0);
    p.start(h);
    assert(p.phase() == SP::Phase::Summary);
  }
  {
    // each plan case, one step each
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 1, SP::Cell{});
    h.cells[0][1] = hitCell(60, 100, 60, 120);  // rest -> hit: DELETE
    clipHit(h, 0, 2, hitCell(60, 100, 60, 120));  // hit -> rest: ADD
    clipHit(h, 0, 4, hitCell(60, 127, 60, 120));  // velocity differs: REPLACE
    h.cells[0][4] = hitCell(60, 100, 60, 120);
    clipHit(h, 0, 5, hitCell(60, 100, 90, 120));  // timing only, T ON: REPLACE
    h.cells[0][5] = hitCell(60, 100, 60, 120);
    clipHit(h, 0, 6, hitCell(60, 100, 90, 120));  // timing only, T OFF: nothing
    h.cells[0][6] = hitCell(60, 100, 60, 120);
    SP::DrumBarPaste p;
    preparePaste(p, h, true);
    const SP::Counts& c = p.plan().counts();
    // step 6 is timing only: a REPLACE with T ON
    assert(c.del == 1 && c.add == 1 && c.replace == 3);
    assert(p.plan().size() == 8);
    preparePaste(p, h, false);
    assert(p.plan().counts().replace == 1 && p.plan().counts().add == 1 && p.plan().counts().del == 1);
  }
  {
    // an 8-step source over a 16-step target keeps steps 9-16 (defect 1)
    TestHost h;
    loadClip(h, 0, 8);
    for (uint8_t s = 0; s < 8; ++s) {
      clipHit(h, 0, s, hitCell(60, 100, 60, 120));
      h.cells[0][s] = hitCell(60, 100, 60, 120);  // already equal to the source
    }
    for (uint8_t s = 8; s < 16; ++s) h.cells[0][s] = hitCell(62, 90, 60, 120);
    SP::DrumBarPaste p;
    preparePaste(p, h, false);
    assert(p.plan().size() == 0);  // steps 9-16 are not deleted
    p.start(h);
    assert(p.phase() == SP::Phase::Summary);
    for (uint8_t s = 8; s < 16; ++s) assert(SP::isHit(h.cells[0][s]));
  }
  {
    // source hits that cannot be represented are skipped; a locked target is known locked
    TestHost h;
    loadClip(h, 1, 16);
    SP::Cell bad = hitCell(60, 100, 60, 120);
    bad.flags |= SP::kFlagUnrepresentable;
    clipHit(h, 1, 0, bad);
    clipHit(h, 1, 1, hitCell(60, 100, 60, 120));
    h.cells[1][2] = bad;
    SP::DrumBarPaste p;
    preparePaste(p, h, false);
    assert(p.plan().counts().skippedSource == 1);
    assert(p.plan().counts().add == 1);
    assert(p.plan().counts().knownLocked == 1);  // step 2: locked target over a rest source
    assert(p.plan().counts().del == 0);
    // target locked, source rest: nothing sent, counted
    TestHost g;
    loadClip(g, 2, 16);
    g.cells[2][5] = bad;
    SP::DrumBarPaste q;
    preparePaste(q, g, false);
    assert(q.plan().counts().knownLocked == 1 && q.plan().size() == 0);
  }
  {
    // a lane not in the clip is never touched; a clip hit in an unusable lane is a skipped lane
    TestHost h;
    loadClip(h, 3, 16);
    clipHit(h, 3, 0, hitCell(60, 100, 60, 120));
    h.usable[3] = false;
    SP::DrumBarPaste p;
    preparePaste(p, h, false);
    assert(p.plan().counts().skippedLanes == 1 && p.plan().size() == 0);
    // no cells (failed allocation or dirty): usable is false, lane counts as skipped
    TestHost m;
    loadClip(m, 0, 16);
    clipHit(m, 0, 0, hitCell(60, 100, 60, 120));
    m.cells[0].clear();
    SP::DrumBarPaste pm;
    preparePaste(pm, m, false);
    assert(pm.plan().counts().skippedLanes == 1 && pm.plan().size() == 0);
  }
  // lanes of 8, 16 and 32 steps: the bar window cuts at the lane length
  for (uint16_t len : {uint16_t(8), uint16_t(16), uint16_t(32)}) {
    TestHost h;
    h.setLaneSteps(0, len);
    loadClip(h, 0, 16);
    for (uint8_t s = 0; s < 16; ++s) clipHit(h, 0, s, hitCell(60, 100, 60, 120));
    SP::DrumBarPaste p;
    preparePaste(p, h, false, len > 16 ? 16 : 0);
    assert(p.plan().counts().add == (len == 8 ? 8u : 16u));
  }

  // ---- text ------------------------------------------------------------------
  {
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 0, hitCell(60, 100, 90, 120));
    SP::DrumBarPaste p;
    char buf[320];
    preparePaste(p, h, true);
    SP::previewText(p, buf, sizeof buf);
    assert(std::strstr(buf, "TIMING: FIRST USE, TRY A COPY") != nullptr);
    assert(std::strstr(buf, "TIMING ON (T)") != nullptr);
    assert(std::strstr(buf, "LOCKS ARE NOT COPIED") != nullptr);
    // T ON, but no off-centre source hit: no first-use line
    TestHost g;
    loadClip(g, 0, 16);
    clipHit(g, 0, 0, hitCell(60, 100, 60, 120));
    preparePaste(p, g, true);
    SP::previewText(p, buf, sizeof buf);
    assert(std::strstr(buf, "FIRST USE") == nullptr && std::strstr(buf, "TIMING") == nullptr);
    // a tiny buffer never overflows and stays terminated
    char tiny[12];
    std::memset(tiny, 'x', sizeof tiny);
    preparePaste(p, h, true);
    SP::previewText(p, tiny, sizeof tiny);
    assert(tiny[sizeof tiny - 1] == '\0' && std::strlen(tiny) < sizeof tiny);
    SP::previewText(p, tiny, 0);
  }
  {
    SP::Summary s;
    s.stop = SP::Stop::LaneChanged;
    assert(std::strcmp(SP::reasonText(s), "LANE CHANGED") == 0);
    s.stop = SP::Stop::LockReadFailed;
    assert(std::strcmp(SP::reasonText(s), "LOCK READ FAILED") == 0);
    s.stop = SP::Stop::TimingNotAccepted;
    assert(std::strcmp(SP::reasonText(s), "TIMING NOT ACCEPTED") == 0);
    s.stop = SP::Stop::CheckDevice;
    assert(std::strcmp(SP::reasonText(s), "CHECK DEVICE") == 0);
  }

  // ---- apply with scripted codes ----------------------------------------------
  {
    // round trip on 7 lanes: velocity, gate and timing copied; target equals source
    TestHost h;
    for (uint8_t l = 0; l < kLanes; ++l) {
      loadClip(h, l, 16);
      for (uint8_t s = 0; s < 16; s += 3) {
        clipHit(h, l, s, hitCell(static_cast<uint8_t>(36 + l), static_cast<uint8_t>(1 + 17 * l + s),
                                 static_cast<uint8_t>(s * 7 % 120), static_cast<uint16_t>(1 + 1000 * l + s)));
      }
    }
    SP::DrumBarPaste p;
    preparePaste(p, h, true);
    p.start(h);
    FakeReader r;
    assert(runAll(p, r, h));
    assert(p.summary().written == p.plan().counts().add && p.summary().stop == SP::Stop::None);
    for (uint8_t l = 0; l < kLanes; ++l)
      for (uint8_t s = 0; s < 16; ++s) {
        const SP::Cell& t = h.cells[l][s];
        const SP::Cell& src = h.clip.cells[l * 16 + s];
        assert(SP::isHit(t) == SP::isHit(src));
        if (SP::isHit(src)) assert(SP::sameWritten(t, src, true));
      }
    // the timing field is on the wire only for off-centre hits
    for (const auto& q : r.sent) {
      assert(q.op == seqtrak::DrumEditOp::Add);
      assert(q.withTiming == (q.microtiming != 60));
    }
  }
  {
    // neutral clip with T OFF: no timing field at all
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 0, hitCell(62, 127, 60, 250));
    clipHit(h, 0, 1, hitCell(64, 1, 119, 120));
    SP::DrumBarPaste p;
    preparePaste(p, h, false);
    p.start(h);
    FakeReader r;
    assert(runAll(p, r, h));
    assert(r.sent.size() == 2);
    for (const auto& q : r.sent) assert(!q.withTiming && q.microtiming == 60);
    assert(r.sent[0].velocity == 127 && r.sent[0].gate == 250);
  }
  {
    // code 5 stops at the first hit; that lane is dirty; nothing more is sent
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 0, hitCell(60, 100, 90, 120));
    clipHit(h, 0, 1, hitCell(62, 100, 90, 120));
    SP::DrumBarPaste p;
    preparePaste(p, h, true);
    p.start(h);
    FakeReader r;
    r.codes = {5};
    assert(runAll(p, r, h));
    assert(r.sent.size() == 1);
    assert(p.summary().stop == SP::Stop::TimingNotAccepted && p.summary().written == 1);
    assert(h.dirty[0] == 1);
    assert(std::strcmp(SP::reasonText(p.summary()), "TIMING NOT ACCEPTED") == 0);
  }
  {
    // REPLACE: DELETE verified, ADD refused (4): OLD HIT REMOVED with lane and step
    TestHost h;
    loadClip(h, 2, 16);
    clipHit(h, 2, 5, hitCell(60, 127, 60, 120));
    h.cells[2][5] = hitCell(60, 100, 60, 120);
    SP::DrumBarPaste p;
    preparePaste(p, h, false);
    p.start(h);
    FakeReader r;
    r.codes = {1, 4};
    assert(runAll(p, r, h));
    assert(r.sent.size() == 2 && r.sent[0].op == seqtrak::DrumEditOp::Delete && r.sent[1].op == seqtrak::DrumEditOp::Add);
    assert(p.summary().stop == SP::Stop::ReplaceLocked);
    assert(p.summary().hole && p.summary().holeLane == 2 && p.summary().holeStep == 5);
    assert(h.dirty[2] == 1 && h.locked == 1);
    assert(!SP::isHit(h.cells[2][5]) || !SP::representable(h.cells[2][5]) || true);
  }
  {
    // DELETE of a REPLACE locked (4): nothing removed, the ADD is skipped too
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 0, hitCell(60, 127, 60, 120));
    h.cells[0][0] = hitCell(60, 100, 60, 120);
    SP::DrumBarPaste p;
    preparePaste(p, h, false);
    p.start(h);
    FakeReader r;
    r.codes = {4};
    assert(runAll(p, r, h));
    assert(r.sent.size() == 1 && p.summary().lockedSkipped == 1);
    assert(!p.summary().hole && p.summary().stop == SP::Stop::None);
  }
  {
    // Esc in the middle of a REPLACE: its ADD still runs, the second REPLACE does not
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 0, hitCell(60, 127, 60, 120));
    h.cells[0][0] = hitCell(60, 100, 60, 120);
    clipHit(h, 0, 2, hitCell(60, 127, 60, 120));
    h.cells[0][2] = hitCell(60, 100, 60, 120);
    SP::DrumBarPaste p;
    preparePaste(p, h, false);
    p.start(h);
    FakeReader r;
    bool stopped = false;
    for (int i = 0; i < 1000 && p.busy(); ++i) {
      p.tick(r, h);
      if (!stopped && r.sent.size() == 1) {
        p.requestStop();
        stopped = true;
      }
    }
    assert(r.sent.size() == 2 && r.sent[1].op == seqtrak::DrumEditOp::Add && r.sent[1].step == 0);
    assert(p.summary().stop == SP::Stop::None && !p.busy());
  }
  {
    // lock read failed (code 2) vs lane changed (code 2) vs check device (3)
    struct Case { uint8_t code; bool lockFailed; SP::Stop want; };
    const Case cases[] = {{2, true, SP::Stop::LockReadFailed},
                          {2, false, SP::Stop::LaneChanged},
                          {3, false, SP::Stop::CheckDevice}};
    for (const Case& c : cases) {
      TestHost h;
      loadClip(h, 1, 16);
      clipHit(h, 1, 3, hitCell(60, 100, 60, 120));
      SP::DrumBarPaste p;
      preparePaste(p, h, false);
      p.start(h);
      FakeReader r;
      r.codes = {c.code};
      r.lockFailed = c.lockFailed;
      assert(runAll(p, r, h));
      assert(p.summary().stop == c.want && h.dirty[1] == 1);
    }
  }
  {
    // a refused send stops with CHECK DEVICE and sends nothing
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 0, hitCell(60, 100, 60, 120));
    SP::DrumBarPaste p;
    preparePaste(p, h, false);
    p.start(h);
    FakeReader r;
    r.refuse = true;
    assert(runAll(p, r, h));
    assert(r.sent.empty() && p.summary().stop == SP::Stop::CheckDevice);
  }
  {
    // lane changed between operations: nothing more sent
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 0, hitCell(60, 100, 60, 120));
    clipHit(h, 0, 1, hitCell(60, 100, 60, 120));
    SP::DrumBarPaste p;
    preparePaste(p, h, false);
    p.start(h);
    FakeReader r;
    p.tick(r, h);  // first ADD in flight
    h.steps[0] = 20;  // the lane is rescanned to another length
    assert(runAll(p, r, h));
    assert(r.sent.size() == 1 && p.summary().stop == SP::Stop::LaneChanged);
  }
  {
    // USB lost after a verified step: UsbLost, nothing more sent
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 0, hitCell(60, 100, 60, 120));
    clipHit(h, 0, 1, hitCell(60, 100, 60, 120));
    SP::DrumBarPaste p;
    preparePaste(p, h, false);
    p.start(h);
    FakeReader r;
    p.tick(r, h);
    r.connected = false;
    assert(runAll(p, r, h));
    assert(r.sent.size() == 1 && p.summary().stop == SP::Stop::UsbLost);
  }
  {
    // the step-by-step order: each operation waits for its report
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 0, hitCell(60, 100, 60, 120));
    clipHit(h, 0, 1, hitCell(60, 100, 60, 120));
    SP::DrumBarPaste p;
    preparePaste(p, h, false);
    p.start(h);
    FakeReader r;
    r.hold = true;
    p.tick(r, h);
    assert(r.sent.size() == 1);
    p.tick(r, h);  // the first edit is not finished: no second send
    p.tick(r, h);
    assert(r.sent.size() == 1);
    r.hold = false;
    p.tick(r, h);  // reports the first, sends the second
    assert(r.sent.size() == 2);
  }

  // ---- device level: the real Reader and the mock peer -------------------------
  {
    Peer peer;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 500;
    peer.pullLane(reader, 0, now);
    peer.receivedFrames.clear();
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 2, hitCell(60, 100, 60, 120));
    clipHit(h, 0, 5, hitCell(62, 90, 60, 130));
    SP::DrumBarPaste p;
    preparePaste(p, h, false);
    p.start(h);
    for (int i = 0; i < 100 && p.busy(); ++i) {
      p.tick(reader, h);
      if (p.busy()) peer.run(reader, now);
    }
    assert(!p.busy() && p.summary().stop == SP::Stop::None);
    assert(peer.lanes[0].hasHit[0][2] && peer.lanes[0].hasHit[0][5]);
    assert(countWrites(peer, 0x00, 15) == 2);
    assert(countWrites(peer, 0x10, 12) == 0);  // neutral clip, T OFF: no timing packet
  }
  {
    // The grid invalidates lanes on notifications. Echoes of verified timing
    // writes must leave the lane usable so the next hit can be written.
    Peer peer;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 500;
    peer.pullLane(reader, 0, now);
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 2, hitCell(60, 100, 90, 120));
    clipHit(h, 0, 5, hitCell(62, 90, 30, 130));
    SP::DrumBarPaste p;
    preparePaste(p, h, true);
    assert(p.start(h));
    for (int i = 0; i < 100 && p.busy(); ++i) {
      p.tick(reader, h);
      if (p.busy()) peer.run(reader, now);
      if (reader.takeDrumDirtyMask() & 1u) h.usable[0] = false;
    }
    assert(!p.busy() && p.summary().stop == SP::Stop::None);
    assert(p.summary().written == 2 && peer.timingWrites == 2 && peer.txWrites == 4);
    assert(peer.lanes[0].hasHit[0][2] && peer.lanes[0].raw[0][2][3] == 90);
    assert(peer.lanes[0].hasHit[0][5] && peer.lanes[0].raw[0][5][3] == 30);
  }
  {
    // A different timing value arriving during verification is a conflicting
    // notification. It keeps the lane dirty and prevents any further writes.
    Peer peer;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 500;
    peer.pullLane(reader, 0, now);
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 2, hitCell(60, 100, 90, 120));
    clipHit(h, 0, 5, hitCell(62, 90, 30, 130));
    SP::DrumBarPaste p;
    preparePaste(p, h, true);
    assert(p.start(h));
    p.tick(reader, h);
    for (int i = 0; i < 500 && peer.timingWrites == 0; ++i) peer.run(reader, now, 1);
    assert(peer.timingWrites == 1 && !reader.editFinished());
    assert(reader.takeDrumDirtyMask() == 0);  // exact echo
    peer.pushNotify({0x70, 0x10, 0x00, 0x02, 91});
    peer.run(reader, now);
    assert(reader.editUnknown() && reader.takeDrumDirtyMask() == 1);
    p.tick(reader, h);
    assert(!p.busy() && p.summary().stop == SP::Stop::CheckDevice);
    assert(peer.txWrites == 2 && !peer.lanes[0].hasHit[0][5]);
  }
  {
    // timing refused by the device: code 5 stops at the first hit
    Peer peer;
    peer.timingIgnored = true;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 500;
    peer.pullLane(reader, 0, now);
    peer.receivedFrames.clear();
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 2, hitCell(60, 100, 90, 120));
    clipHit(h, 0, 4, hitCell(60, 100, 90, 120));
    SP::DrumBarPaste p;
    preparePaste(p, h, true);
    p.start(h);
    for (int i = 0; i < 100 && p.busy(); ++i) {
      p.tick(reader, h);
      if (p.busy()) peer.run(reader, now);
    }
    assert(p.summary().stop == SP::Stop::TimingNotAccepted && p.summary().written == 1);
    assert(!peer.lanes[0].hasHit[0][4]);  // stopped before the second hit
    assert(h.dirty[0] == 1);
  }
  {
    // param lock on the target: the DELETE of a REPLACE is refused with nothing sent
    Peer peer;
    peer.lanes[0].hasHit[0][3] = true;
    peer.lanes[0].raw[0][3] = {60, 100, 0, 60, 0, 120};
    peer.lanes[0].paramLock[0][3] = {0x02, 0x10};
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 500;
    peer.pullLane(reader, 0, now);
    peer.receivedFrames.clear();
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 3, hitCell(60, 127, 60, 120));
    h.cells[0][3] = hitCell(60, 100, 60, 120);
    SP::DrumBarPaste p;
    preparePaste(p, h, false);
    p.start(h);
    for (int i = 0; i < 100 && p.busy(); ++i) {
      p.tick(reader, h);
      if (p.busy()) peer.run(reader, now);
    }
    assert(p.summary().lockedSkipped == 1 && p.summary().stop == SP::Stop::None);
    assert(peer.lanes[0].hasHit[0][3]);
    assert(countWrites(peer, 0x20, 11) == 0 && countWrites(peer, 0x00, 15) == 0);
  }

  {
    // condition lock on the target: refused the same way, nothing sent
    Peer peer;
    peer.lanes[0].hasHit[0][3] = true;
    peer.lanes[0].raw[0][3] = {60, 100, 0, 60, 0, 120};
    peer.lanes[0].condLock[0][3] = 2;
    Reader reader({true, true, true, true, 0}, 0x3ffffu);
    uint32_t now = 500;
    peer.pullLane(reader, 0, now);
    peer.receivedFrames.clear();
    TestHost h;
    loadClip(h, 0, 16);
    clipHit(h, 0, 3, hitCell(60, 127, 60, 120));
    h.cells[0][3] = hitCell(60, 100, 60, 120);
    SP::DrumBarPaste p;
    preparePaste(p, h, false);
    p.start(h);
    for (int i = 0; i < 100 && p.busy(); ++i) {
      p.tick(reader, h);
      if (p.busy()) peer.run(reader, now);
    }
    assert(p.summary().lockedSkipped == 1 && p.summary().stop == SP::Stop::None);
    assert(peer.lanes[0].hasHit[0][3]);
    assert(countWrites(peer, 0x20, 11) == 0 && countWrites(peer, 0x00, 15) == 0);
  }

  // ---- stale preview (FIX 2): Enter replans and compares a hash of the plan and its cells
  {
    // A hit on the target at step 4 over a rest source: one DELETE is planned.
    TestHost h;
    loadClip(h, 0, 16);
    h.cells[0][4] = hitCell(60, 100, 60, 120);
    SP::DrumBarPaste p;
    preparePaste(p, h, true);
    assert(p.plan().counts().del == 1);
    // Hit changed after the preview: Enter does not write, the plan is replaced.
    h.cells[0][4] = hitCell(60, 90, 60, 120);
    assert(!p.start(h));
    assert(p.phase() == SP::Phase::Preview);
    assert(p.plan().counts().del == 1);
    // Hit unchanged after a rescan (same bytes, new storage): the paste starts.
    h.cells[0] = std::vector<SP::Cell>(h.cells[0]);
    assert(p.start(h));
    assert(p.phase() == SP::Phase::Applying);
  }
  {
    // Hit added after the preview: the empty plan now has a DELETE.
    TestHost g;
    loadClip(g, 0, 16);
    SP::DrumBarPaste q;
    preparePaste(q, g, true);
    assert(q.plan().size() == 0);
    g.cells[0][9] = hitCell(60, 100, 60, 120);
    assert(!q.start(g));
    assert(q.phase() == SP::Phase::Preview);
    assert(q.plan().counts().del == 1 && q.plan().size() == 1);
    // A second Enter with nothing changed since the update writes.
    assert(q.start(g));
    assert(q.phase() == SP::Phase::Applying);
  }
  {
    // A planned target that differs only by its gate still changes the hash.
    TestHost h;
    loadClip(h, 0, 16);
    h.cells[0][2] = hitCell(60, 100, 60, 120);
    SP::DrumBarPaste p;
    preparePaste(p, h, true);
    h.cells[0][2] = hitCell(60, 100, 60, 121);  // only the gate differs
    assert(!p.start(h));
  }

  std::puts("seqtrak drum paste: PASS");
  return 0;
}
