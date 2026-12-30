// Off-grid notes through the bar clipboards. The copy code is unchanged; these
// tests pin what it already does: local bar copy keeps startTick and
// durationSubticks exactly; local -> SEQTRAK start is exactly 5 Yamaha ticks per
// local tick; SEQTRAK -> local start is rounded by at most 2 Yamaha ticks.
#ifndef SEQTRAK_EDIT_SIMULATOR
#define SEQTRAK_EDIT_SIMULATOR
#endif
#ifndef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
#define GROOVEPUTER_SEQTRAK_DEVICE_EDIT
#endif
#include "src/phrase/melody_bar_clipboard.h"
#include "src/phrase/shared_melody_bar_clipboard.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>

namespace {
seqtrak::Snapshot emptyPattern(uint16_t steps = 16) {
  seqtrak::Snapshot s{};
  s.globalPart = 7;
  s.localPart = 0;
  s.slot = 0;
  s.mode = 1;
  s.steps = steps;
  s.count = 0;
  s.usbGeneration = 1;
  return s;
}
}  // namespace

int main() {
  using namespace MelodyBarClipboard;
  // A. Local bar copy and paste keep an off-grid start and duration exactly.
  {
    Buffer src{}, clip{}, out{};
    src.lengthTicks = 8 * kBar;
    src.count = 1;
    src.events[0] = {7, 13, 61, 90, 100, 0, 0, 0};  // startTick 7, durationSubticks 13 (not a tick multiple)
    assert(copy(src, 0, clip) == Result::Ready && clip.count == 1);
    assert(clip.events[0].startTick == 7 && clip.events[0].durationSubticks == 13);
    assert(preparePaste(src, 2, clip, out) == Result::Ready && out.count == 2);
    assert(out.events[1].startTick == 2 * kBar + 7);
    assert(out.events[1].durationSubticks == 13 && out.events[1].note == 61);
  }
  // B. Local -> SEQTRAK: the start is exactly 5 Yamaha ticks per local tick.
  {
    Buffer slice{};
    slice.lengthTicks = PhraseRuntime::kTicksPerBar;
    slice.count = 1;
    slice.events[0] = {7, 13, 61, 90, 100, 0, 0, 0};
    assert(SharedMelodyBarClipboard::storeFromLocal(slice));
    const auto base = emptyPattern();
    seqtrak::Snapshot preview{};
    assert(SharedMelodyBarClipboard::previewPasteToSeqtrak(base, 0, 0, true, preview) == seqtrak::BarClipboardError::Ok);
    assert(preview.count == 1);
    const int yamahaStart = preview.raw[0][0] * 128 + preview.raw[0][1];
    assert(yamahaStart == 7 * 5);
  }
  // C. SEQTRAK -> local: each Yamaha start is within 2 ticks of the local start.
  {
    int worst = 0;
    for (int t = 0; t < 1920 - 1; ++t) {
      seqtrak::Snapshot s = emptyPattern();
      s.count = 1;
      s.raw[0] = {uint8_t(t / 128), uint8_t(t % 128), 0, 60, 100, 64, 0, 1};
      assert(SharedMelodyBarClipboard::storeFromSeqtrak(s, 0, 0, true) == seqtrak::BarClipboardError::Ok);
      const int local = SharedMelodyBarClipboard::buffer()->events[0].startTick;
      const int diff = std::abs(local * 5 - t);
      if (t < 1918) {
        if (diff > worst) worst = diff;
        assert(diff <= 2);
      } else {
        // Finding (not fixed here, copy code unchanged): the last local tick is
        // clamped to 383, so Yamaha starts 1918 and 1919 move by 3 and 4 ticks.
        assert(local == 383 && diff == t - 1915);
      }
    }
    assert(worst == 2);  // rounding inside the bar is at most two ticks
  }
  std::puts("melody off-grid copy PASS");
  return 0;
}
