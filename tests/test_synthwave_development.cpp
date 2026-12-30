#include "arduino_compat.h"
#include "src/generation/migration/neon_development.h"
#include <cassert>
#include <cstring>
#include <cstdio>
SerialMock Serial;
SDMock SD;

using namespace GroovePuterRhythm;
using GenreIdiom::genre_lab::cells::onsetMask;
using neon_development::apply;

void held(SynthPattern& p, int start, int pitch, int length) {
  for (int i = start; i < start + length; ++i) {
    p.steps[i].note = pitch;
    p.steps[i].slide = i != start;
  }
}

int main() {
  // Export 123456, material 1, first bar after response variation.
  SynthPattern hook{}, line{};
  held(hook,0,67,1); held(hook,1,67,3); held(hook,4,65,2);
  held(hook,6,75,2); held(hook,8,73,4); held(hook,12,72,2); held(hook,14,70,2);
  held(line,0,70,1); held(line,1,70,5); held(line,6,75,2); held(line,8,79,7);
  GenreIdiom::Request r{};
  r.generativeMode = 1;
  r.barOrdinal = 0;
  r.phraseBars = 4;
  r.keptKickMask = 0x1111;
  for (int recipe : {0,29,43}) {
    r.recipe = recipe;
    const auto& p = recipe == 43 ? line : hook;
    const uint16_t bass = recipe == 43 ? 0x5555 : 0x5d5d;
    auto a = p, b = p;
    r.realizationDepth = 1;
    apply(r, stepBit(0), bass, a);
    r.realizationDepth = 2;
    apply(r, stepBit(0), bass, b);
    assert(memcmp(&a,&p,sizeof p) && memcmp(&b,&p,sizeof p));
    assert(memcmp(&a,&b,sizeof p));
    if (recipe == 43) assert(a.steps[5].note < 0 && b.steps[15].slide);
    for (int i=0; i<16; ++i) {
      auto q = p;
      const uint16_t blocked = bass | (1u << i);
      apply(r, stepBit(0) | stepBit(i), blocked, q);
      assert(onsetMask(q) == onsetMask(p));
      for (int j=0; j<16; ++j)
        if ((blocked | onsetMask(p)) & (1u << j))
          assert(!memcmp(&q.steps[j],&p.steps[j],sizeof(SynthStep)));
      q = p;
      apply(r, stepBit(i), bass, q);
      assert(!memcmp(&q.steps[i],&p.steps[i],sizeof(SynthStep)));
    }
  }
  // P3 answers the opening on a free tie tail but never moves the cadence.
  r.barOrdinal = 1;
  for (int recipe : {0,29}) {
    r.recipe = recipe;
    auto q = hook;
    apply(r,stepBit(8),0x5d5d,q);
    const unsigned added = onsetMask(q) & ~onsetMask(hook);
    assert(__builtin_popcount(added) == 1 && !(added & (0x5d5d | 0xc000)));
    const int at = __builtin_ctz(added);
    assert(q.steps[at].note == hook.steps[at].note && !q.steps[at].slide);
  }
  r.recipe = 43;
  auto unchanged = [&](SynthPattern p, uint16_t blocked = 0) {
    auto q = p;
    apply(r,stepBit(0),blocked,q);
    assert(!memcmp(&p,&q,sizeof p));
  };
  unchanged(SynthPattern{});
  unchanged(line,0xffff);
  r.barOrdinal = 3; unchanged(line);
  r.barOrdinal = 0; r.realizationDepth = 0; unchanged(line);
  r.realizationDepth = 2; r.recipe = 32; unchanged(hook);
  r.recipe = 0; r.generativeMode = 2; unchanged(hook);
  r.generativeMode = 1; r.barFunction = BarFunction::Break; unchanged(hook);
  puts("Synthwave development OK");
}
