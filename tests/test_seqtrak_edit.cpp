#define SEQTRAK_EDIT_SIMULATOR
#include "../src/midi/seqtrak/edit.h"
#include <cassert>
#include <cstdio>
using namespace seqtrak;
using Note = std::array<uint8_t, 8>;
static Note original() { return {0, 60, 0, 60, 100, 64, 0, 121}; }
static SnapshotHandle pull(Session& s, Note note, uint32_t& now, unsigned count = 1) {
  assert(s.beginPull({true, true, true, true, 0}, 1, now));
  while (s.state() == SessionState::Reading) {
    auto q = s.poll(now);
    if (q.send) {
      Frame f{};
      f.bytes = q.frame.bytes;
      f.bytes[2] = 0x10;
      f.size = 9;
      if (q.frame.bytes[6] == 0x75) {
        if (q.frame.bytes[8] < count)
          for (auto b : note) f.bytes[f.size++] = b;
      } else if (q.frame.bytes[6] == 1)
        f.bytes[f.size++] = 0;
      else if (q.frame.bytes[7] == 0x40)
        f.bytes[f.size++] = 1;
      else if (q.frame.bytes[8] == 0x0f)
        f.bytes[f.size++] = 0;
      else {
        f.bytes[f.size++] = 0;
        f.bytes[f.size++] = 16;
      }
      f.bytes[f.size++] = 0xf7;
      s.onFrame(f, 1, now);
    }
    now += 2;
  }
  assert(s.state() == SessionState::Ready);
  return s.published();
}
static EditContext context() {
  return {true, true, true, true, 55, 1, 7, 0, 0, 1, 16, 1, 16383, 0};
}
static EditCapabilities caps() {
  EditCapabilities c{};
  for (auto& part : c.enabled)
    for (bool& field : part) field = true;
  return c;
}
static EventRef ref(const Session& s, SnapshotHandle h) {
  auto p = s.snapshot(h);
  assert(p);
  return {p->sessionId, p->revision, 0};
}
static void successful(EditField field, int delta) {
  Session s;
  uint32_t now = 0;
  auto base = pull(s, original(), now);
  EditSimulator e(s);
  assert(e.stage(base, ref(s, base), field, delta, caps(), context()));
  assert(e.state() == EditState::Draft);
  Note after = e.after();
  assert(e.confirm());
  auto check = pull(s, original(), now);
  assert(e.checkSnapshot(check, context()));
  assert(s.release(check));
  assert(e.authorizeSend(context(), original(), now));
  unsigned packets = 0;
  Packet p{}, again{};
  while (e.state() == EditState::Sending) {
    assert(e.nextPacket(now, p));
    assert(e.nextPacket(now, again));
    assert(p.bytes == again.bytes);
    if (!packets) assert((p.bytes == Packet{{4, 0xf0, 0x43, 0x10}}.bytes));
    assert(e.acceptPacket());
    ++packets;
  }
  assert(packets == 6 && e.state() == EditState::Verifying);
  assert(!e.acceptPacket());
  auto verify = pull(s, after, now);
  assert(e.verifySnapshot(verify, context()));
  assert(e.state() == EditState::Verified);
}
int main() {
  std::printf("sizeof(EditSimulator)=%zu\n", sizeof(EditSimulator));
  successful(EditField::Gate, 1);
  successful(EditField::Pitch, 1);
  successful(EditField::Velocity, -1);
  Session s;
  uint32_t now = 0;
  auto base = pull(s, original(), now);
  auto r = ref(s, base);
  auto c = context();
  auto cp = caps();
  EditSimulator e(s);
  cp.enabled[0][0] = false;
  assert(!e.stage(base, r, EditField::Gate, 1, cp, c));
  cp.enabled[0][0] = true;
  c.projectKnown = false;
  assert(!e.stage(base, r, EditField::Gate, 1, cp, c));
  c = context();
  c.originKnown = false;
  assert(!e.stage(base, r, EditField::Gate, 1, cp, c));
  c = context();
  assert(!e.stage(base, {r.sessionId, r.revision + 1, 0}, EditField::Gate, 1, cp, c));
  assert(!e.stage(base, r, EditField::Gate, -2, cp, c));
  assert(!e.stage(base, r, EditField::Velocity, -100, cp, c));
  assert(e.stage(base, r, EditField::Gate, 1, cp, c));
  assert(e.after()[6] == 1 && e.after()[7] == 113 && e.after()[5] == 64);
  assert(e.stage(base, r, EditField::Gate, 0, cp, c) && e.state() == EditState::Idle);
  assert(e.stage(base, r, EditField::Gate, 1, cp, c));
  assert(e.confirm());
  Note changed = original();
  changed[5]++;
  auto h = pull(s, changed, now);
  assert(!e.checkSnapshot(h, c) && e.state() == EditState::Stale);
  assert(s.release(h));
  assert(s.release(base));
  base = pull(s, original(), now);
  r = ref(s, base);
  EditSimulator late(s);
  assert(late.stage(base, r, EditField::Gate, 1, cp, c));
  assert(late.confirm());
  h = pull(s, original(), now);
  assert(late.checkSnapshot(h, c));
  assert(s.release(h));
  c.projectToken++;
  assert(!late.authorizeSend(c, original(), now) && late.state() == EditState::Stale);
  c = context();
  for (unsigned failAt = 0; failAt <= 6; ++failAt) {
    Session t;
    uint32_t clock = 0;
    auto b = pull(t, original(), clock);
    EditSimulator x(t);
    assert(x.stage(b, ref(t, b), EditField::Gate, 1, caps(), context()) && x.confirm());
    auto check = pull(t, original(), clock);
    assert(x.checkSnapshot(check, context()));
    assert(t.release(check));
    assert(x.authorizeSend(context(), original(), clock));
    Packet p{};
    for (unsigned i = 0; i < failAt; ++i) {
      assert(x.nextPacket(clock, p));
      assert(x.acceptPacket());
    }
    x.fail();
    assert(x.state() == (failAt == 0 ? EditState::Stale : EditState::Unknown));
    assert(!x.nextPacket(clock, p));
  }
  Session collision;
  uint32_t ct = 0;
  auto cb = pull(collision, original(), ct, 2);
  EditSimulator ce(collision);
  assert(!ce.stage(cb, ref(collision, cb), EditField::Gate, 1, caps(), context()));
  Session verifyBad;
  uint32_t vt = 0;
  auto vb = pull(verifyBad, original(), vt);
  EditSimulator ve(verifyBad);
  assert(ve.stage(vb, ref(verifyBad, vb), EditField::Gate, 1, caps(), context()) && ve.confirm());
  auto vh = pull(verifyBad, original(), vt);
  assert(ve.checkSnapshot(vh, context()));
  assert(verifyBad.release(vh));
  assert(ve.authorizeSend(context(), original(), vt));
  Packet vp{};
  while (ve.state() == EditState::Sending) {
    assert(ve.nextPacket(vt, vp));
    assert(ve.acceptPacket());
  }
  vh = pull(verifyBad, original(), vt);
  assert(!ve.verifySnapshot(vh, context()) && ve.state() == EditState::Unknown);
  Session x;
  uint32_t time = 0;
  auto b = pull(x, original(), time);
  EditSimulator timeout(x);
  assert(timeout.stage(b, ref(x, b), EditField::Pitch, 1, caps(), context()) && timeout.confirm());
  auto check = pull(x, original(), time);
  assert(timeout.checkSnapshot(check, context()));
  assert(x.release(check));
  assert(timeout.authorizeSend(context(), original(), time));
  Packet p{};
  assert(timeout.nextPacket(time, p));
  assert(timeout.acceptPacket());
  assert(!timeout.nextPacket(time + 750, p) && timeout.state() == EditState::Unknown);
}
