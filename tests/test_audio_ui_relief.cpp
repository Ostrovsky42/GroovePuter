#include "../src/audio/audio_ui_relief.h"

#include <cassert>
#include <cstdint>

int main() {
  AudioUiRelief relief;
  // A stopped interval and the first block of each take are never overload.
  assert(!relief.yieldTicks(200000, 0, false, true, 20, false));
  assert(!relief.yieldTicks(300000, 0, true, true, 20, false));
  assert(!relief.yieldTicks(399999, 0, true, true, 20, false));
  // A recent UI heartbeat, an on-time render, a blocking write or a control
  // request all leave the audio task at its normal scheduling priority.
  assert(!relief.yieldTicks(400000, 300001, true, true, 20, false));
  assert(!relief.yieldTicks(425000, 0, true, false, 20, false));
  assert(!relief.yieldTicks(450000, 0, true, true, 1000, false));
  assert(!relief.yieldTicks(475000, 0, true, true, 20, true));
  assert(relief.yieldTicks(500000, 400000, true, true, 20, false) == 1);
  assert(!relief.yieldTicks(599999, 400000, true, true, 20, false));
  // A one-tick delay can return at the very next tick. If the same
  // input poll is still outstanding, the next delay spans a full tick.
  assert(relief.yieldTicks(600000, 400000, true, true, 20, false) == 2);
  assert(!relief.yieldTicks(650000, 400000, true, true, 20, false));
  assert(!relief.yieldTicks(700000, 400000, true, true, 20, true));
  assert(!relief.yieldTicks(700000, 400000, true, true, 1000, false));
  assert(!relief.yieldTicks(700000, 400000, true, false, 20, false));
  assert(relief.yieldTicks(700000, 400000, true, true, 20, false) == 2);
  assert(relief.yieldTicks(800000, 700000, true, true, 20, false) == 1);
  assert(!relief.yieldTicks(850000, 700000, false, true, 20, false));
  assert(!relief.yieldTicks(1000000, 700000, true, true, 20, false));
  assert(relief.yieldTicks(1100000, 700000, true, true, 20, false) == 1);

  // No extra waits during normal playback or when a busy UI still polls.
  for (uint32_t now = 1100000; now < 61000000; now += 23219) {
    assert(!relief.yieldTicks(now, 400000, true, false, 30, false));
    assert(!relief.yieldTicks(now, now - 25000, true, true, 30, false));
  }

  AudioUiRelief wrap;
  const uint32_t base = UINT32_MAX - 149999;
  assert(!wrap.yieldTicks(base, base, true, true, 100, false));
  assert(wrap.yieldTicks(base + 100000, base, true, true, 100, false) == 1);
  assert(!wrap.yieldTicks(49999, base, true, true, 100, false));
  assert(!wrap.yieldTicks(50000, UINT32_MAX - 49998, true, true, 100, false));
  assert(wrap.yieldTicks(50000, UINT32_MAX - 49999, true, true, 100, false) == 1);

  UiDrawCadence frames;
  frames.recordDraw(50000, 58000);
  assert(!frames.due(89999));
  assert(frames.due(90000));  // Fast refreshes keep the normal start cadence.
  frames.recordDraw(90000, 1752000);
  assert(!frames.due(1752000));  // No back-to-back refresh on a stalled frame.
  assert(!frames.due(1791999));
  assert(frames.due(1792000));
  assert(frames.takeDrawUs() == 1670000);  // Two draws in one loop.
  assert(frames.takeDrawUs() == 0);        // Next poll has no redraw.
  frames.recordDraw(UINT32_MAX - 34999, 5000);  // Exactly 40 ms over wrap.
  assert(!frames.due(44999));
  assert(frames.due(45000));
  assert(frames.takeDrawUs() == 40000);
}
