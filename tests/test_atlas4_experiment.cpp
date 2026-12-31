// Synthetic control-flow probes only. No vendor material, audio or MIDI.
#include "../tools/atlas/draft_experiment.h"
#include "../src/atlas4/provider.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <utility>

using namespace Atlas4;
using namespace AtlasExperiment;

static Catalog synthetic() noexcept {
  static const Event marker{Part::Drums, Tone::Kick, 0, 1, -1, 60, 0, false};
  static const Entry table[]{ {0x4001, 1, &marker, 1} };
  return {DraftRevision, table, 1};
}

static Project fixture() {
  Project p{};
  p.slots[0] = {Part::A, 16, {
      {Part::A, Tone::None, 1, 3, 40, 100, -1, true},
      {Part::A, Tone::None, 9, 1, 40, 64, 3, false}}};
  p.slots[1].part = Part::Drums;
  p.slots[2] = {Part::Drums, 16, {
      {Part::Drums, Tone::Kick, 2, 1, -1, 105, -5, true},
      {Part::Drums, Tone::Snare, 6, 1, -1, 53, 1, false}}};
  p.slots[3].part = Part::B;
  p.slots[4].part = Part::A;
  p.slots[5] = {Part::DX, 16, {{Part::DX, Tone::None, 0, 1, 1, 32, 5, false}}, true};
  return p;
}

static void refuse(Project p, Request request, Error reason, Provider source = synthetic) {
  const auto before = p;
  Session session;
  session.enable(true);
  assert(session.prepare(p, request, source) == reason);
  assert(!session.preview(p) && session.accept(p, false) == Error::Empty);
  assert(!session.undo(p) && p == before);
}

static void checkCommit(Project& p, const Request& request, const Clip& expected) {
  const auto original = p;
  Project changed = p;
  changed.slots[request.dest] = expected;
  Session s;
  s.enable(true);
  assert(s.prepare(p, request, synthetic) == Error::Ok);
  assert(s.preview(p) && *s.preview(p) == expected && p == original);
  s.cancel();
  assert(!s.preview(p) && !s.undo(p) && p == original);
  assert(s.prepare(p, request, synthetic) == Error::Ok);
  assert(s.accept(p, false) == Error::Ok && p == changed);
  assert(s.undo(p) && p == original && !s.undo(p));
}

static void drumsUnderBass() {
  auto p = fixture();
  const auto original = p;
  Request r{Operation::Drums, 0, 1};
  Session s;
  assert(s.prepare(p, r, synthetic) == Error::Off && p == original);
  s.enable(true);
  assert(p == original && !s.preview(p) && !available());
  assert(s.prepare(p, r, synthetic) == Error::Ok);
  const Clip first{Part::Drums,16,{
      {Part::Drums,Tone::Kick,1,1,-1,85,-1,true},
      {Part::Drums,Tone::Kick,9,1,-1,63,3,false}}};
  assert(*s.preview(p) == first);
  assert(first.steps == 16 && first.events.size() == 2);
  assert(first.events[0].step == 1 && first.events[0].accent);
  assert(first.events[1].step == 9 && !first.events[1].accent);
  assert(s.prepare(p, r, synthetic) == Error::Ok);
  assert(*s.preview(p) == first && p == original);
  s.cancel();
  checkCommit(p, r, first);
  auto shortGate = p;
  shortGate.slots[0].events[0].length = 1;
  assert(s.prepare(shortGate, r, synthetic) == Error::Ok);
  assert(s.preview(shortGate)->events[0].velocity == 81);
  s.cancel();
  auto& bass = p.slots[0];
  bass.events[0].step = 4;
  bass.events[0].accent = false;
  bass.events[1].velocity = 115;
  bass.steps = 12;
  const auto edited = p;
  assert(s.prepare(p, r, synthetic) == Error::Ok);
  const auto second = *s.preview(p);
  assert(second.steps == 12 && second.events.size() == 2);
  assert(second.events[0].step == 4 && !second.events[0].accent);
  assert(second.events[1].step == 9 && second.events[1].accent && p == edited);
  assert(second.events[1].velocity > first.events[1].velocity);
  std::printf("SYNTHETIC same seed=%u: %u steps [1!,9] -> %u steps [4,9!], gap preserved\n",
              r.seed, first.steps, second.steps);
  r.seed++;
  assert(s.prepare(p, r, synthetic) == Error::Ok && *s.preview(p) != second);
  assert(s.accept(p, true) == Error::Queued && p == edited);
  assert(s.accept(p, true) == Error::Busy && p == edited);
  assert(s.prepare(p, r, synthetic) == Error::Busy && p == edited);
  assert(s.undo(p) && !s.preview(p) && s.boundary(p) == Error::Empty && p == edited);
  assert(s.prepare(p, r, synthetic) == Error::Ok);
  const auto third = *s.preview(p);
  assert(s.accept(p, true) == Error::Queued && p == edited);
  assert(s.boundary(p) == Error::Ok);
  auto expected = edited;
  expected.slots[1] = third;
  assert(p == expected && s.boundary(p) == Error::Empty);
  s.enable(false);
  assert(p == expected && s.undo(p) && p == edited && !s.undo(p));
  s.enable(true);
  assert(s.prepare(p, r, synthetic) == Error::Ok);
  assert(s.accept(p, false) == Error::Ok);
  Request other{Operation::Bass, 2, 4};
  assert(s.prepare(p, other, synthetic) == Error::Ok);
  s.cancel();
  assert(s.undo(p) && p == edited); // Audition must preserve previous Undo.
}

static void staleAndProhibited() {
  Request r{Operation::Drums, 0, 1};
  for (int i = 0; i < 9; ++i) {
    auto p = fixture();
    Session s;
    s.enable(true);
    assert(s.prepare(p, r, synthetic) == Error::Ok);
    if (i != 8) assert(s.accept(p, true) == Error::Queued);
    switch (i) {
      case 0: ++p.project; break;
      case 1: ++p.focus; break;
      case 2: ++p.slots[0].events[0].velocity; break;
      case 3: p.slots[1].locked = true; break;
      case 4: s.enable(false); s.enable(true); break;
      case 5: s.stop(); break;
      case 6: s.cancel(); break;
      case 7: ++p.revision; break;
      case 8: p.slots[1] = p.slots[2]; break;
    }
    const auto after = p;
    assert(!s.preview(p));
    assert(s.accept(p, false) == Error::Empty);
    assert(s.boundary(p) == Error::Empty && !s.undo(p) && p == after);
  }
  auto p = fixture();
  Session s;
  s.enable(true);
  assert(s.prepare(p, r, synthetic) == Error::Ok);
  assert(s.accept(p, true) == Error::Queued);
  ++p.slots[0].events[0].velocity;
  const auto edited = p;
  assert(s.boundary(p) == Error::Stale && p == edited);
  assert(s.prepare(p, r, synthetic) == Error::Ok);
  ++p.focus;
  assert(s.accept(p, false) == Error::Stale && !s.preview(p));
  refuse(p, r, Error::NoProvider, nullptr);
  refuse(p, r, Error::Catalog, []() noexcept {return Catalog{0, nullptr, 0};});
  refuse(p, {Operation::Drums,0,2}, Error::Occupied);
  refuse(p, {Operation::Drums,0,3}, Error::Target);
  refuse(p, {Operation::Drums,0,0}, Error::Target);
  refuse(p, {Operation::Drums,0,99}, Error::Target);
  refuse(p, {Operation::Drums,99,0}, Error::Target);
  p.slots[1].locked = true;
  refuse(p,r,Error::Protected);
  p.slots[1].locked = false;
  p.slots[1].referenced = true;
  refuse(p,r,Error::Protected);
  p.slots[1].referenced = false;
  p.slots[1].automation = true;
  refuse(p,r,Error::Occupied);
  p.slots[1].automation = false;
  r.capacity = 1;
  refuse(p,r,Error::Capacity);
  r.capacity = 128;
  p.slots[0].events.push_back({Part::A,Tone::None,9,1,41,90,0,false});
  refuse(p,r,Error::Input);  // Two markers would alias one stored drum voice.
  p.slots[0].events.clear();
  refuse(p,r,Error::Input);
}

static void bassUnderDrums() {
  auto p = fixture();
  Request r{Operation::Bass, 2, 4};
  Clip expected{Part::A,16,{{Part::A,Tone::None,2,1,36,105,-5,true}}};
  checkCommit(p,r,expected);
  p.slots[2].events.erase(p.slots[2].events.begin());
  refuse(p,r,Error::NoMatch);
}

static void harmony() {
  auto p = fixture();
  Request r{Operation::Harmony, 0, 3};
  r.key = 2;
  r.voices = 2;
  Clip expected{Part::B,16,{
      {Part::B,Tone::None,1,3,38,100,-1,true},
      {Part::B,Tone::None,1,3,45,100,-1,true},
      {Part::B,Tone::None,9,1,38,64,3,false},
      {Part::B,Tone::None,9,1,45,64,3,false}}};
  checkCommit(p,r,expected);
  p.slots[0].events[0].length = 10;
  refuse(p,r,Error::Polyphony);
  p.slots[0].events[0].length = 3;
  r.voices = 1;
  refuse(p,r,Error::Polyphony);
  r.voices = 2;
  r.key = 12;
  refuse(p,r,Error::Key);
}

static void continuation() {
  auto p = fixture();
  Request r{Operation::Continue, 0, 4};
  refuse(p,r,Error::Range);
  p.slots[0].steps = 64;
  p.slots[0].events[1].step = 63;
  ++p.slots[0].events[1].velocity;
  auto expected = p.slots[0];
  expected.events[1].accent = true;
  checkCommit(p,r,expected);
  std::swap(p.slots[0].events[0], p.slots[0].events[1]);
  std::swap(expected.events[0], expected.events[1]);
  checkCommit(p,r,expected);
  p.slots[4].referenced = true;
  refuse(p,r,Error::Protected);
}

static void variation() {
  auto p = fixture();
  Request r{Operation::Vary, 0, 4};
  r.begin = 3;
  r.end = 10;
  r.low = 40;
  r.high = 40;
  p.slots[0].events.push_back({Part::A,Tone::None,9,1,41,85,1,false});
  p.slots[0].events.push_back({Part::A,Tone::None,10,1,40,85,1,false});
  auto expected = p.slots[0];
  expected.events[1].accent = true;
  checkCommit(p,r,expected);  // Held-in, high and end-exclusive stay unchanged.
  r.end = 9;
  refuse(p,r,Error::NoMatch);
}

static void finalBar() {
  auto p = fixture();
  Request r{Operation::Fill, 2, 1};
  p.slots[2].referenced = true;
  p.slots[2].steps = 32;
  p.slots[2].events.push_back({Part::Drums,Tone::Hat2,31,1,-1,42,1,false});
  auto expected = p.slots[2];
  expected.referenced = false;
  expected.events[2].accent = true;
  checkCommit(p,r,expected); // The linked pattern remains untouched.
  p.slots[2].automation = true;
  refuse(p,r,Error::Input);
  r.dest = 2;
  refuse(p,r,Error::Target);
}

int main() {
  drumsUnderBass();
  staleAndProhibited();
  bassUnderDrums();
  harmony();
  continuation();
  variation();
  finalBar();
  const auto p = fixture();
  Session session;
  session.enable(true);
  for (auto op : {Operation::Drums, Operation::Bass, Operation::Harmony,
                  Operation::Continue, Operation::Vary, Operation::Fill}) {
    auto input = p;
    Request r{op,0,4};
    if (op == Operation::Drums) r.dest = 1;
    if (op == Operation::Harmony) r.dest = 3;
    if (op == Operation::Continue) input.slots[0].steps = 64;
    if (op == Operation::Bass || op == Operation::Fill) r.src = 2;
    if (op == Operation::Fill) r.dest = 1;
    const auto start = std::chrono::steady_clock::now();
    constexpr int n = 10000;
    for (int i = 0; i < n; ++i) {
      r.seed = unsigned(i);
      assert(session.prepare(input,r,synthetic) == Error::Ok);
    }
    const auto elapsed = std::chrono::steady_clock::now() - start;
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
    std::printf("SYNTHETIC op=%u events=%zu prepare mean=%lld ns (%d runs)\n",
                unsigned(op), session.preview(input)->events.size(),
                static_cast<long long>(ns/n), n);
  }
  std::printf("PASS synthetic transaction probes. Host sizeof Event=%zu, Session=%zu (excludes heap)\n",
              sizeof(Event), sizeof(Session));
}
