#include <cassert>
#include <cstdio>
#include "src/performance/live_control_mix.h"

using Mix = GroovePuterPerformance::LiveControlMix;
int main() {
  assert(Mix::trackBit('1') == 1 && Mix::trackBit('0') == 512);
  assert(Mix::trackBit('9', true) == 512 && Mix::trackBit('0', true) == 256);
  assert(Mix::trackBit('x') == 0);
  Mix mix;
  mix.open(0x3fe);
  assert(!mix.has(0) && !mix.recall(0));
  assert(mix.save(0));
  mix.toggle(4);
  assert(mix.base() == 0x3fa);
  mix.setSolo(1 | 4);
  assert(mix.effective() == 5);
  assert(mix.save(1)); // saves baseline, never the solo
  mix.setSolo(4);
  assert(mix.effective() == 4);
  assert(mix.recall(0) && mix.effective() == 4);
  mix.setSolo(0);
  assert(mix.effective() == 0x3fe);
  assert(mix.recall(1) && mix.effective() == 0x3fa);
  mix.open(0);
  assert(mix.effective() == 0 && mix.has(1));
  assert(mix.save(2) && mix.recall(2));
  assert(!mix.save(4) && !mix.recall(4) && !mix.has(31));
  std::puts("Live Control mix: PASS");
}
