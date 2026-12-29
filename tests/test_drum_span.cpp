#include <initializer_list>
#include "src/audio/drum_span.h"
#include <cassert>
#include <cstdint>

int main() {
  using namespace DrumSpan;
  // The current sample already consumed its tick. The next tick must never
  // be crossed, even for a single-sample window or a block > scratch capacity.
  for (uint64_t inc : {0ULL, 1ULL, 2ULL, 31490001ULL, 0x80000000ULL,
                       0xffffffffULL, 0x100000000ULL}) {
    for (uint64_t phase = 0; phase < (1ULL<<32); phase += 1431781) {
      for (size_t left : {1u, 31u, 127u, 129u, 511u, 513u}) {
        size_t expected = 1;
        while (expected < left && expected < kFrames &&
               phase + expected * inc < (1ULL<<32)) ++expected;
        assert(beforeTick(left, phase, inc) == expected);
      }
    }
  }
  assert(beforeTick(256, 1ULL<<32, 12) == 1);
  assert(beforeTick(0, 0, 0) == 0);
  assert(beforeRepeat(48, 0) == 1);
  assert(beforeRepeat(48, -1) == 1);
  assert(beforeRepeat(48, 1) == 1);
  assert(beforeRepeat(48, 33) == 33);
  assert(beforeRepeat(48, 52) == 48);
}
