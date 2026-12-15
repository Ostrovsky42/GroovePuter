#include "../src/midi/seqtrak/session.h"
#include <cassert>
#include <cstdio>
using namespace seqtrak;
static Frame response(const Frame& request, unsigned count, bool end = false) {
  Frame f{};
  f.bytes = request.bytes;
  f.bytes[2] = 0x10;
  f.size = 9;
  if (request.bytes[6] == 0x75) {
    if (!end)
      for (uint8_t b : {uint8_t(0), uint8_t(60), uint8_t(0), uint8_t(60), uint8_t(100), uint8_t(64),
                        uint8_t(0), uint8_t(120)})
        f.bytes[f.size++] = b;
  } else if (request.bytes[6] == 1)
    f.bytes[f.size++] = 0;
  else if (request.bytes[7] == 0x40)
    f.bytes[f.size++] = 1;
  else if (request.bytes[8] == 0x0f)
    f.bytes[f.size++] = 2;
  else {
    f.bytes[f.size++] = 0;
    f.bytes[f.size++] = static_cast<uint8_t>(count);
  }
  f.bytes[f.size++] = 0xf7;
  return f;
}
static PullConfig config(unsigned part = 0) {
  return {true, true, true, true, static_cast<uint8_t>(part), false, true};
}
static uint32_t run(Session& s, uint32_t now, unsigned notes, uint32_t generation = 1) {
  while (s.state() == SessionState::Reading) {
    PollResult p = s.poll(now);
    if (p.send) {
      assert(p.frame.bytes[6] != 0x73);
      const bool end = p.frame.bytes[6] == 0x75 && p.frame.bytes[8] >= notes;
      s.onFrame(response(p.frame, 64, end), generation, now);
    }
    now += 2;
  }
  return now;
}
int main() {
  std::printf("sizeof(Session)=%zu sizeof(Snapshot)=%zu\n", sizeof(Session), sizeof(Snapshot));
  for (unsigned part = 0; part < 4; ++part)
    for (unsigned n : {0U, 1U, 16U, 127U, 128U}) {
      Session s;
      assert(s.beginPull(config(part), 1, 0));
      run(s, 0, n);
      if (n == 128) {
        assert(s.state() == SessionState::TooLarge);
        assert(!s.snapshot(s.published()));
      } else {
        assert(s.state() == SessionState::Ready);
        const Snapshot* snap = s.snapshot(s.published());
        assert(snap && snap->count == n && snap->localPart == part &&
               snap->globalPart == 7 + part && snap->steps == 64 && snap->slot == 2 &&
               snap->mode == 1);
        if (n) assert(snap->raw[0][5] == 64);
      }
    }
  Session s;
  PullConfig disabled{};
  assert(!s.beginPull(disabled, 1, 0));
  assert(s.state() == SessionState::Unsupported);
  assert(s.beginPull(config(), 1, 0));
  auto first = s.poll(0);
  assert(first.send);
  Frame foreign = response(first.frame, 64);
  foreign.bytes[8]++;
  s.onFrame(foreign, 1, 1);
  assert(!s.poll(749).send && s.state() == SessionState::Reading);
  assert(!s.poll(750).send && s.state() == SessionState::Timeout);
  assert(s.beginPull(config(), 1, 1000));
  auto p = s.poll(1000);
  assert(p.send);
  s.onFrame(response(p.frame, 64), 1, 1750);
  assert(s.state() == SessionState::Timeout);
  assert(s.beginPull(config(), 1, 2000));
  p = s.poll(2000);
  assert(p.send);
  s.onFrame(response(p.frame, 64), 2, 2001);
  assert(s.state() == SessionState::Stale);
  assert(s.beginPull(config(), 2, 3000));
  p = s.poll(3000);
  assert(p.send);
  s.cancel();
  s.onFrame(response(p.frame, 64), 2, 3001);
  assert(s.state() == SessionState::Cancelled && !s.snapshot(s.published()));
  assert(s.beginPull(config(), 2, 4000));
  p = s.poll(4000);
  assert(p.send);
  s.transportFailed();
  assert(s.state() == SessionState::TransportError);
  assert(s.beginPull(config(), 2, 5000));
  p = s.poll(5000);
  assert(p.send);
  Frame invalid = response(p.frame, 64);
  invalid.bytes[9] = 1;
  s.onFrame(invalid, 2, 5001);
  assert(s.state() == SessionState::Stale);
  assert(s.beginPull(config(), 2, 6000));
  p = s.poll(6000);
  assert(p.send);
  s.onFrame(response(p.frame, 64), 2, 6000);
  assert(!s.poll(6001).send);
  assert(s.poll(6002).send);
  s.cancel();
  assert(s.beginPull(config(), 2, 7000));
  uint32_t now = run(s, 7000, 1, 2);
  auto h1 = s.published();
  assert(s.snapshot(h1));
  assert(s.beginPull(config(), 2, now));
  now = run(s, now, 0, 2);
  auto h2 = s.published();
  assert(s.snapshot(h1) && s.snapshot(h2));
  assert(!s.beginPull(config(), 2, now));
  assert(s.state() == SessionState::Busy);
  assert(s.release(h1));
  assert(!s.release(h1));
  assert(s.beginPull(config(), 2, now));
  run(s, now, 0, 2);
  assert(!s.snapshot(h1));
  assert(s.snapshot(h2));
  Session stale;
  assert(stale.beginPull(config(), 1, 0));
  now = 0;
  unsigned slots = 0;
  while (stale.state() == SessionState::Reading) {
    auto q = stale.poll(now);
    if (q.send) {
      auto f = response(q.frame, 64, q.frame.bytes[6] == 0x75);
      if (q.frame.bytes[8] == 0x0f && ++slots == 2) f.bytes[9] = 3;
      stale.onFrame(f, 1, now);
    }
    now += 2;
  }
  assert(stale.state() == SessionState::Stale && !stale.snapshot(stale.published()));
  Session projectChange;
  assert(projectChange.beginPull(config(), 1, 0));
  now = 0;
  unsigned projectReads = 0;
  while (projectChange.state() == SessionState::Reading) {
    auto q = projectChange.poll(now);
    if (q.send) {
      auto f = response(q.frame, 64, q.frame.bytes[6] == 0x75);
      if (q.frame.bytes[6] == 1 && q.frame.bytes[8] == 0x15 && ++projectReads == 2)
        f.bytes[9] = 1;
      projectChange.onFrame(f, 1, now);
    }
    now += 2;
  }
  assert(projectChange.state() == SessionState::Stale);
  Session incompatible;
  assert(incompatible.beginPull(config(), 1, 0));
  now = 0;
  while (incompatible.state() == SessionState::Reading) {
    auto q = incompatible.poll(now);
    if (q.send) {
      auto f = response(q.frame, 64);
      if (q.frame.bytes[7] == 0x40) f.bytes[9] = 0;
      if (q.frame.bytes[8] == 0x0f) f.bytes[9] = 3;
      incompatible.onFrame(f, 1, now);
    }
    now += 2;
  }
  assert(incompatible.state() == SessionState::Unsupported && incompatible.progress() == 0);
  Session prog;
  assert(prog.beginPull(config(), 1, 0));
  now = 0;
  while (prog.progress() < 1) {
    auto q = prog.poll(now);
    if (q.send) prog.onFrame(response(q.frame, 64), 1, now);
    now += 2;
  }
  assert(prog.progress() == 1);
  prog.disconnect(1);
  assert(prog.state() == SessionState::Stale && prog.progress() == 0);
  Session wrap;
  assert(wrap.beginPull(config(), 1, 0xfffffffeU));
  p = wrap.poll(0xfffffffeU);
  assert(p.send);
  wrap.onFrame(response(p.frame, 64), 1, 0xfffffffeU);
  assert(!wrap.poll(0xffffffffU).send);
  assert(wrap.poll(0).send);
}
