#include "arduino_compat.h"
#include "src/generation/migration/broken_beat_development.h"
#include "src/generation/migration/response_variation.h"

#include <cassert>
#include <cstdio>
#include <cstring>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GroovePuterRhythm;
using GenreIdiom::Request;
using GenreIdiom::genre_lab::cells::onsetMask;
using broken_beat_development::apply;

SynthPattern sparse() {
  SynthPattern p{};
  p.steps[2].note = 34;
  p.steps[10].note = 41;
  return p;
}

void unchanged(Request r, SynthPattern p, uint16_t blocked = 0) {
  const auto original = p;
  assert(!apply(r, stepBit(0), blocked, p));
  assert(!std::memcmp(&p, &original, sizeof p));
}

void check(Request r, const SynthPattern& p, StepMask harmony, uint16_t blocked) {
  auto a = p, b = p;
  const bool changed = apply(r, harmony, blocked, a);
  assert(apply(r, harmony, blocked, b) == changed);
  assert(!std::memcmp(&a, &b, sizeof a));
  assert(changed == (std::memcmp(&a, &p, sizeof a) != 0));
  assert(onsetMask(a) & (1u << 2)); // keep the first attack
  for (int i = 0; i < 16; ++i) {
    const auto& before = p.steps[i];
    const auto& after = a.steps[i];
    if (((blocked | r.keptKickMask) & (1u << i)) || before.slide ||
        (i < 15 && p.steps[i+1].slide))
      assert(!std::memcmp(&before, &after, sizeof before));
    if (before.note < 0 && after.note >= 0) {
      assert(i % 4 != 0);
      int src = i - 1;
      while (src >= 0 && p.steps[src].note < 0) --src;
      assert(src >= 0 && p.steps[src].note == after.note);
      for (int j = src + 1; j <= i; ++j) assert(!(harmony & stepBit(j)));
      if (after.slide) assert(src == i-1 && a.steps[src].note == after.note);
    }
  }
}
}

int main() {
  Request r{};
  r.generativeMode = 7;
  r.recipe = 3;
  r.keptKickMask = 0xc241; // Footwork, first kick on UI step 1
  r.realizationDepth = 0;
  unchanged(r, sparse());
  r.realizationDepth = 2;
  unchanged(r, {});
  unchanged(r, sparse(), 0xffff);
  // A probabilistic kick on step 12 blocks that landing, not the next gap.
  auto footwork = sparse();
  r.keptKickMask = 0xca41;
  assert(apply(r, stepBit(0) | stepBit(8), r.keptKickMask, footwork));
  assert(onsetMask(footwork) == 0x2004);
  r.keptKickMask = 0xc241;
  auto anchored = sparse();
  assert(!apply(r, stepBit(0) | stepBit(10), 0, anchored));
  r.hasKeptBass = true;
  unchanged(r, sparse());
  r.hasKeptBass = false;
  r.barFunction = BarFunction::Break;
  unchanged(r, sparse());
  r.barFunction = BarFunction::Statement;
  r.generativeMode = 14;
  unchanged(r, sparse());
  r.generativeMode = 7;
  // The Footwork control has no upper voice. Replay the previous pickup
  // pass first, then compare actual attacks without counting longer gates.
  int distinct = 0;
  for (int press = 0; press < 16; ++press) {
    r.press = press;
    auto render = [&](int depth) {
      r.realizationDepth = depth;
      auto p = sparse();
      const StepMask clock = stepBit(0) | stepBit(8);
      const uint16_t before = onsetMask(p);
      response_variation::subPickup(r, clock, r.keptKickMask, p);
      const uint16_t added = onsetMask(p) & ~before;
      apply(r, clock, r.keptKickMask | added, p);
      assert((onsetMask(p) & added) == added);
      assert(!(onsetMask(p) & r.keptKickMask));
      return onsetMask(p);
    };
    const auto p2 = render(1);
    const auto p3 = render(2);
    distinct += __builtin_popcount(p2 ^ p3) >= 2;
  }
  std::printf("Footwork after subPickup: %d/16\n", distinct);
  assert(distinct >= 12);
  r.recipe = 38;
  unchanged(r, sparse());
  for (int id : {0, 1, 2, 3, 8, 9, 32}) {
    r.recipe = id;
    int shifts = 0, gates = 0;
    for (unsigned press = 0; press < 16; ++press) {
      r.press = press;
      auto a = sparse(), b = a;
      const StepMask clock = stepBit(0) | stepBit(8);
      r.barOrdinal = 0;
      r.realizationDepth = 1;
      assert(apply(r, clock, 0, a));
      gates += onsetMask(a) == onsetMask(sparse()) && (a.steps[3].slide || a.steps[11].slide);
      r.realizationDepth = 2;
      assert(apply(r, clock, 0, b));
      shifts += __builtin_popcount(onsetMask(a) ^ onsetMask(b)) >= 2;
      if (id == 3) {
        assert(b.steps[13].note == 41 && b.steps[10].note < 0);
        auto other = sparse();
        auto movedKick = r;
        movedKick.keptKickMask = 0xa241;
        assert(apply(movedKick, clock, 0, other));
        assert(other.steps[13].note < 0);
      }
      r.barOrdinal = 2;
      auto repeat = sparse();
      assert(apply(r, clock, 0, repeat));
      assert(!std::memcmp(&repeat, &b, sizeof b));
      for (int depth : {1, 2}) {
        r.realizationDepth = depth;
        for (int i = 0; i < 16; ++i) {
          auto tied = sparse();
          tied.steps[11] = tied.steps[10];
          tied.steps[11].slide = true;
          const auto barrier = clock | stepBit(i);
          check(r, sparse(), barrier, 0);
          check(r, tied, clock, 1u << i);
          check(r, sparse(), clock, 1u << i);
        }
      }
    }
    assert(gates == 16 && shifts == 16);
    std::printf("Breaks %d: gates=%d shifts=%d\n", id, gates, shifts);
  }
}
