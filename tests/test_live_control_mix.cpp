#include <cassert>
#include <initializer_list>
#include <cstdio>
#include "src/performance/live_control_mix.h"
#include "src/ui/project_mute_keys.h"

using Mix = GroovePuterPerformance::LiveControlMix;
int main() {
  using namespace GroovePuterUi;
  constexpr int tracks[] = {0, 1, 10, 2, 3, 9, 4, 5, 6, 7};
  for (int i = 0; i < 10; ++i) {
    const char key = "1234567890"[i];
    assert(projectRowTrack(i) == tracks[i]);
    assert(projectMuteKey(tracks[i]) == key);
    assert(projectMuteTrack(key) == tracks[i]);
    assert(projectSoloMask(1 << i) == projectTrackMask(tracks[i]));
  }
  assert(projectMuteKey(8) == '9' && projectMuteTrack('-') == -1);
  assert(projectSoloMask(0x3ffu) == 0x7ffu);
  assert(projectSoloMask(0x104) == 0x540);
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
  // A legacy scene can mute just one of the two voices on PERC 1.
  for (uint16_t active : {0x440, 0x500, 0x540}) {
    mix.open(active);
    mix.toggle(0x140);
    assert(mix.effective() == 0x400);
    assert(mix.save(3));
    mix.open(0);
    assert(mix.recall(3));
    mix.toggle(0x140);
    assert(mix.effective() == active);
  }
  mix.open(0);
  mix.toggle(0x140);
  assert(mix.effective() == 0x140);
  std::puts("Live Control mix: PASS");
}
