#include <cassert>
#include "src/ui/melody_range.h"

using namespace MelodyRange;
int main() {
  Buffer b{}, out{};
  b.lengthTicks = 768;
  const auto add = [&](int tick, int pitch, int len) {
    auto& e = b.events[b.count++];
    e.startTick = tick;
    e.note = pitch;
    e.durationSubticks = len * 16 + 1;
    e.fx = 3;
    e.fxParam = 96;
    e.velocity = 73;
    e.probability = 81;
    e.flags = 3;
  };
  add(350, 63, 48); // held into the range
  add(360, 60, 50); // crosses the bar
  add(361, 64, 49);
  add(361, 65, 48); // above
  add(393, 62, 19);
  add(408, 62, 13); // exact right boundary
  const Bounds box{360, 408, 60, 64};
  assert(box.count(b) == 3);
  const auto run = [&](Action action, int ticks, int pitch) {
    const Buffer before = b;
    const auto result = prepare(b, box, action, ticks, pitch, out);
    assert(RuntimePhraseEdit::same(b, before));
    return result;
  };
  assert(run(Action::Copy, -240, -12) == Result::Ready);
  assert(out.count == 9 && out.events[0].startTick == 120);
  auto expected = b.events[1];
  expected.startTick -= 240;
  expected.note -= 12;
  assert(!std::memcmp(&out.events[0], &expected, sizeof(expected)));
  assert(run(Action::Move, 24, 0) == Result::Conflict); // 62 overlaps at 408
  assert(run(Action::Move, 0, 1) == Result::Conflict);  // chord, held
  assert(run(Action::Move, 0, 0) == Result::Same);
  assert(run(Action::Copy, 0, 0) == Result::Same);
  assert(run(Action::Move, -384, 0) == Result::Outside);
  assert(run(Action::Move, 360, 0) == Result::Outside); // duration beyond loop
  assert(run(Action::Copy, 384, 0) == Result::Outside);
  assert(run(Action::Move, 0, -61) == Result::Outside);
  assert(run(Action::Move, -24, -12) == Result::Ready);
  assert(out.count == 6 && out.events[0].note == 48 && out.events[0].startTick == 336);
  assert(run(Action::Erase, 0, 0) == Result::Ready && out.count == 3);
  assert(out.events[0].startTick == 350 && out.events[1].note == 65 && out.events[2].startTick == 408);
  assert(prepare(b, {0, 24, 60, 64}, Action::Erase, 0, 0, out) == Result::Empty);
  for (int i=0; i<16; ++i) add(552, i, 6);
  assert(run(Action::Copy, 192, 0) == Result::ChordFull);
  while (b.count < PhraseRuntime::kMaxSynthEvents) add(600 + b.count, 87, 1);
  assert(run(Action::Copy, -96, 0) == Result::Full);
  assert(run(Action::Move, -96, 0) == Result::Ready);
}
