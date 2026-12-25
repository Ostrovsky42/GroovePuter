#include "arduino_compat.h"
#include "src/generation/migration/response_variation.h"
#include <cassert>
#include <cstdio>
SerialMock Serial;
SDMock SD;
using namespace GroovePuterRhythm;
using namespace response_variation;
using GenreIdiom::genre_lab::cells::onsetMask;

int main() {
  GenreIdiom::Request r{};
  for (int mode = 0; mode < 16; ++mode) {
    r.generativeMode = mode;
    for (int depth = 0; depth <= 2; ++depth) {
      r.realizationDepth = depth;
      for (unsigned draw = 0; draw < 32; ++draw) {
        r.press = draw;
        SynthPattern p{};
        apply(r, 0, 0, 0, p);
        assert(!onsetMask(p));
        p.steps[0].note = 60;
        p.steps[0].accent = true;
        auto repeat = p;
        for (auto* part : {&p, &repeat})
          apply(r, stepBit(8), 2, 4, *part);
        auto mask = onsetMask(p);
        assert(mask == onsetMask(repeat));
        assert(p.steps[0].accent && p.steps[0].note == 60);
        assert(!(mask & 0xff06));
        if (!depth || mode == 9 || mode == 10 || mode == 13) assert(mask == 1);
        else assert(__builtin_popcount(mask) == 2);
        for (int i=1; i<16; ++i)
          if (p.steps[i].note >= 0) assert(p.steps[i].note == 60);
      }
    }
  }
  r.generativeMode = 7;
  r.press = 3;
  SynthPattern low{};
  low.steps[0].note = 36;
  assert(subPickup(r, stepBit(4), 6, low));
  assert(onsetMask(low) == 9 && low.steps[3].note == 36);
  assert(!subPickup(r, stepBit(4), 6, low));
  SynthPattern held{};
  held.steps[0].note = held.steps[1].note = 62;
  held.steps[1].slide = true;
  apply(r, 0, 0xfffc, 0, held);
  assert(held.steps[1].note == 62 && !held.steps[1].slide);
  for (uint8_t mode : {0, 5, 7}) {
    r.generativeMode = mode;
    r.barOrdinal = 1;
    r.phraseBars = 4;
    SynthPattern line{};
    line.steps[2].note = 36;
    line.steps[10].note = 38;
    assert(!delayAnswer(r, stepBit(11), 0, line));
    assert(!delayAnswer(r, 0, 1u << 11, line));
    r.realizationDepth = 1;
    assert(!delayAnswer(r, 0, 0, line));
    r.realizationDepth = 2;
    assert(delayAnswer(r, 0, 0, line));
    assert(onsetMask(line) == 0x804 && line.steps[11].note == 38);
  }
  r.barFunction = BarFunction::Break;
  assert(!subPickup(r, 0, 0, low));
  apply(r, 0, 0, 0, low);
  assert(onsetMask(low) == 9);
  puts("Response variation: PASS");
}
