#include "../src/audio/audio_ui_relief.h"

#include <cassert>
#include <cstdint>

int main() {
  AudioUiRelief relief;
  // A stopped interval and the first block of each take are never overload.
  assert(!relief.shouldYield(200000, 0, false, true, 20, false));
  assert(!relief.shouldYield(300000, 0, true, true, 20, false));
  assert(!relief.shouldYield(399999, 0, true, true, 20, false));
  // A recent UI heartbeat, an on-time render, a blocking write or a control
  // request all leave the audio task at its normal scheduling priority.
  assert(!relief.shouldYield(400000, 300001, true, true, 20, false));
  assert(!relief.shouldYield(425000, 0, true, false, 20, false));
  assert(!relief.shouldYield(450000, 0, true, true, 1000, false));
  assert(!relief.shouldYield(475000, 0, true, true, 20, true));
  assert(relief.shouldYield(500000, 400000, true, true, 20, false));
  assert(!relief.shouldYield(599999, 400000, true, true, 20, false));
  assert(relief.shouldYield(600000, 400000, true, true, 20, false));
  assert(!relief.shouldYield(750000, 400000, false, true, 20, false));
  assert(!relief.shouldYield(1000000, 400000, true, true, 20, false));

  // No extra waits during normal playback or when a busy UI still polls.
  for (uint32_t now = 1100000; now < 61000000; now += 23219) {
    assert(!relief.shouldYield(now, 400000, true, false, 30, false));
    assert(!relief.shouldYield(now, now - 25000, true, true, 30, false));
  }

  AudioUiRelief wrap;
  const uint32_t base = UINT32_MAX - 149999;
  assert(!wrap.shouldYield(base, base, true, true, 100, false));
  assert(wrap.shouldYield(base + 100000, base, true, true, 100, false));
  assert(!wrap.shouldYield(49999, base, true, true, 100, false));
  assert(!wrap.shouldYield(50000, UINT32_MAX - 49998, true, true, 100, false));
  assert(wrap.shouldYield(50000, UINT32_MAX - 49999, true, true, 100, false));
}
