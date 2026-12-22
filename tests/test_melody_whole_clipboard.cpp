// Whole-melody copy (Ctrl+Fn+C) and paste (Ctrl+V) on the clipboard helpers.
// Local rules: the paste replaces the bars it covers (bar-aligned span from the cursor,
// wrapping), cuts a kept note that runs into the span, keeps the destination length,
// wraps each note modulo that length and cuts a note at the loop end.
// SEQTRAK rules: the same wrap in 120-per-cell Yamaha ticks, refused above 127
// notes before anything is written, and 1 local tick = 5 Yamaha ticks.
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
#include <cstring>

namespace {
using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
constexpr uint16_t kLocalBar = PhraseRuntime::kTicksPerBar;  // 384 local ticks

seqtrak::Snapshot pattern(uint16_t steps) {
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
// startTick, durationSubticks, note, velocity, probability, flags, fx, fxParam
PhraseRuntime::RuntimeSynthEvent ev(uint16_t start, uint16_t dur, uint8_t note) {
  return {start, dur, note, 100, 100, 0, 0, 0};
}
}  // namespace

int main() {
  using namespace MelodyBarClipboard;
  const uint32_t kCell = 24;  // local ticks per 1/16 cell

  // A. Copy keeps the whole source, including its length and every chord voice.
  {
    Buffer src{};
    src.lengthTicks = 2 * kLocalBar;
    src.count = 4;
    src.events[0] = ev(0, 16, 60);
    src.events[1] = ev(0, 16, 64);  // chord voice on the same onset
    src.events[2] = ev(7, 13, 61);  // off-grid start, sub-tick duration
    src.events[3] = ev(700, 32, 67);
    Buffer clip{};
    assert(copyWhole(src, clip) == Result::Ready);
    assert(clip.lengthTicks == 2 * kLocalBar && clip.count == 4);
    assert(std::memcmp(&clip, &src, sizeof(Buffer)) == 0);
    Buffer empty{};
    empty.lengthTicks = kLocalBar;
    assert(copyWhole(empty, clip) == Result::Empty);
  }

  // B. Offset and wrap into a 2-bar destination; the length does not change.
  {
    Buffer src{};
    src.lengthTicks = kLocalBar;  // a 1-bar source into a 2-bar destination
    src.count = 3;
    src.events[0] = ev(0, 16, 60);
    src.events[1] = ev(100, 32, 62);
    src.events[2] = ev(380, 16, 64);
    Buffer dest{};
    dest.lengthTicks = 2 * kLocalBar;
    dest.count = 1;
    dest.events[0] = ev(5, 16, 99);  // replaced
    Buffer after{};
    PasteStats stats{};
    const uint32_t cursor = 4 * kCell;  // step 4
    assert(preparePasteWhole(dest, cursor, src, after, stats) == Result::Ready);
    assert(after.lengthTicks == 2 * kLocalBar);
    assert(after.count == 3);
    assert(after.events[0].startTick == 96 && after.events[0].note == 60);
    assert(after.events[1].startTick == 196 && after.events[1].durationSubticks == 32);
    assert(after.events[2].startTick == 476 && after.events[2].note == 64);
    assert(stats.wrapped == 0 && stats.shortened == 0);
    // The source buffer is not touched by the paste.
    assert(src.count == 3 && src.events[0].startTick == 0);
  }

  // C. A note past the loop end wraps; a note that would cross the loop end is cut there.
  {
    Buffer src{};
    src.lengthTicks = 4 * kLocalBar;  // 4-bar source into a 1-bar destination
    src.count = 3;
    src.events[0] = ev(1000, 16, 60);  // 1000 % 384 = 232
    src.events[1] = ev(300, 16 * 100, 62);  // 100 ticks: cut at the loop end (84 ticks left)
    src.events[2] = ev(1500, 16, 64);  // 1500 % 384 = 348
    Buffer after{};
    PasteStats stats{};
    assert(wrapInto(src, 0, kLocalBar, after, stats) == Result::Ready);
    assert(after.count == 3 && after.lengthTicks == kLocalBar);
    assert(after.events[0].startTick == 232 && after.events[0].note == 60);
    assert(after.events[1].startTick == 300 && after.events[1].durationSubticks == 16 * 84);
    assert(after.events[2].startTick == 348);
    assert(stats.wrapped == 2 && stats.shortened == 1);
    for (unsigned i = 0; i < after.count; ++i) {
      const uint32_t end = uint32_t(after.events[i].startTick) * 16 + after.events[i].durationSubticks;
      assert(end <= uint32_t(kLocalBar) * 16);
    }
    // The shared validation accepts the destination the wrap produced.
    assert(RuntimePhraseEdit::validate(after));
  }

  // D. Sub-tick durations and off-grid onsets survive the wrap unchanged.
  {
    Buffer src{};
    src.lengthTicks = kLocalBar;
    src.count = 1;
    src.events[0] = ev(7, 13, 61);
    Buffer after{};
    PasteStats stats{};
    assert(wrapInto(src, 5 * kCell, 2 * kLocalBar, after, stats) == Result::Ready);
    assert(after.events[0].startTick == 7 + 5 * kCell && after.events[0].durationSubticks == 13);
    assert(stats.wrapped == 0 && stats.shortened == 0);
  }

  // E. Chord voices (equal onsets) keep their source order and all survive.
  {
    Buffer src{};
    src.lengthTicks = kLocalBar;
    src.count = 3;
    src.events[0] = ev(48, 16, 60);
    src.events[1] = ev(48, 16, 64);
    src.events[2] = ev(48, 16, 67);
    Buffer after{};
    PasteStats stats{};
    assert(wrapInto(src, 0, kLocalBar, after, stats) == Result::Ready);
    assert(after.count == 3);
    assert(after.events[0].note == 60 && after.events[1].note == 64 && after.events[2].note == 67);
  }

  // F. SEQTRAK -> local copy is exact at the cell start and keeps the whole pattern.
  {
    auto s = pattern(32);  // 2 bars = 2 * 1920 Yamaha ticks / 5 = 768 local ticks
    s.count = 2;
    s.raw[0] = {0, 0, 0, 60, 100, 64, 0, 120};     // start 0
    s.raw[1] = {1, 112, 0, 67, 90, 64, 0, 120};    // start 240 = local 48 (bytes are 7-bit)
    assert(SharedMelodyBarClipboard::storeMelodyFromSeqtrak(s, 0, true) ==
           seqtrak::BarClipboardError::Ok);
    assert(SharedMelodyBarClipboard::holdsMelody());
    assert(SharedMelodyBarClipboard::buffer()->lengthTicks == 2 * kLocalBar);
    assert(SharedMelodyBarClipboard::buffer()->count == 2);
    assert(SharedMelodyBarClipboard::buffer()->events[1].startTick == 48);
  }

  // G. Local -> SEQTRAK: the whole melody lands from the cursor step at 5 Yamaha ticks per local tick.
  {
    Buffer slice{};
    slice.lengthTicks = kLocalBar;
    slice.count = 2;
    slice.events[0] = ev(7, 13, 61);
    slice.events[1] = ev(100, 32, 64);
    assert(SharedMelodyBarClipboard::storeMelodyFromLocal(slice));
    assert(SharedMelodyBarClipboard::kind() == SharedMelodyBarClipboard::Kind::Melody);
    auto base = pattern(32);  // 2 bars
    base.count = 3;           // existing notes: all replaced
    for (int i = 0; i < 3; ++i) base.raw[i] = {0, uint8_t(i * 10), 0, uint8_t(50 + i), 100, 64, 0, 60};
    auto wrapped = std::unique_ptr<Buffer>(new Buffer{});
    seqtrak::Snapshot preview{};
    MelodyBarClipboard::PasteStats stats{};
    const auto result = SharedMelodyBarClipboard::previewMelodyPasteToSeqtrak(
        base, 2, 0, true, *wrapped, preview, stats);
    assert(result == seqtrak::BarClipboardError::Ok);
    assert(preview.count == 2);  // only the new notes: the old three are deleted on write
    const int yamaha0 = preview.raw[0][0] * 128 + preview.raw[0][1];
    const int yamaha1 = preview.raw[1][0] * 128 + preview.raw[1][1];
    assert(yamaha0 == (2 * 24 + 7) * 5);   // (cursor 48 + 7) * 5 = 275
    assert(yamaha1 == (2 * 24 + 100) * 5); // (48 + 100) * 5 = 740
  }

  // H. SEQTRAK -> local -> SEQTRAK round trip keeps each start within the rounding rule.
  {
    auto s = pattern(16);
    s.count = 1;
    s.raw[0] = {2, 19, 0, 60, 100, 64, 0, 40};  // start 275 = local 55
    assert(SharedMelodyBarClipboard::storeMelodyFromSeqtrak(s, 0, true) ==
           seqtrak::BarClipboardError::Ok);
    assert(SharedMelodyBarClipboard::buffer()->events[0].startTick == 55);
    auto base = pattern(16);
    seqtrak::Snapshot preview{};
    auto wrapped = std::unique_ptr<Buffer>(new Buffer{});
    MelodyBarClipboard::PasteStats stats{};
    assert(SharedMelodyBarClipboard::previewMelodyPasteToSeqtrak(base, 0, 0, true, *wrapped, preview, stats) ==
           seqtrak::BarClipboardError::Ok);
    assert(preview.count == 1 && preview.raw[0][0] * 128 + preview.raw[0][1] == 275);
  }

  // I. Cap: more than 127 notes is refused before any write (no candidate is produced).
  {
    Buffer big{};
    big.lengthTicks = kLocalBar;
    big.count = PhraseRuntime::kMaxSynthEvents;  // 128
    for (unsigned i = 0; i < big.count; ++i) big.events[i] = ev(uint16_t(i % 16 * 24), 16, uint8_t(40 + i % 40));
    assert(SharedMelodyBarClipboard::storeMelodyFromLocal(big));
    auto base = pattern(16);
    seqtrak::Snapshot preview{};
    auto wrapped = std::unique_ptr<Buffer>(new Buffer{});
    MelodyBarClipboard::PasteStats stats{};
    assert(SharedMelodyBarClipboard::previewMelodyPasteToSeqtrak(base, 0, 0, true, *wrapped, preview, stats) ==
           seqtrak::BarClipboardError::TooManyNotes);
  }

  // J. A melody in the slot never goes through the single-bar SEQTRAK paste.
  {
    Buffer slice{};
    slice.lengthTicks = kLocalBar;
    slice.count = 1;
    slice.events[0] = ev(0, 16, 60);
    assert(SharedMelodyBarClipboard::storeMelodyFromLocal(slice));
    seqtrak::Snapshot preview{};
    assert(SharedMelodyBarClipboard::previewPasteToSeqtrak(pattern(16), 0, 0, true, preview) ==
           seqtrak::BarClipboardError::EmptyClipboard);
    // A bar copy takes the slot back and is tagged as a bar.
    assert(SharedMelodyBarClipboard::storeFromLocal(slice));
    assert(SharedMelodyBarClipboard::kind() == SharedMelodyBarClipboard::Kind::Bar);
  }

  // K. Local toast counts are local only: S = wrap cuts at the loop end, D = 0 (the local
  //    side keeps same-pitch repeats). The SEQTRAK preview reports its own D for the same
  //    melody. Probe: C at 0 and C at 384 (bar 2) into 1 bar -> local S0 D0, SEQTRAK D1.
  {
    Buffer clip{};
    clip.lengthTicks = 2 * kLocalBar;
    clip.count = 2;
    clip.events[0] = ev(0, 48 * 16, 60);
    clip.events[1] = ev(384, 48 * 16, 60);
    Buffer wrapped{};
    MelodyBarClipboard::PasteStats localStats{};
    assert(MelodyBarClipboard::wrapInto(clip, 0, kLocalBar, wrapped, localStats) ==
           MelodyBarClipboard::Result::Ready);
    assert(localStats.shortened == 0 && localStats.dropped == 0 && wrapped.count == 2);
    char toast[64];
    MelodyBarClipboard::formatWholePasteToast(toast, sizeof toast, localStats);
    assert(std::strcmp(toast, "PASTED MELODY S0 D0  CTRL+Z") == 0);
    assert(SharedMelodyBarClipboard::storeMelodyFromLocal(clip));
    seqtrak::Snapshot preview{};
    auto scratch = std::unique_ptr<Buffer>(new Buffer{});
    MelodyBarClipboard::PasteStats seqStats{};
    assert(SharedMelodyBarClipboard::previewMelodyPasteToSeqtrak(pattern(16), 0, 0, true, *scratch,
                                                                 preview, seqStats) ==
           seqtrak::BarClipboardError::Ok);
    assert(seqStats.dropped == 1);
  }

  // K2. One note, one SHORTENED. A at 370 (len 100 ticks) crosses the 1-bar loop end and
  //     B at 380 is a same-pitch re-attack: A is both cut and trimmed, counted once.
  {
    Buffer clip{};
    clip.lengthTicks = 2 * kLocalBar;
    clip.count = 2;
    clip.events[0] = ev(370, 100 * 16, 60);
    clip.events[1] = ev(380, 4 * 16, 60);
    Buffer wrapped{};
    MelodyBarClipboard::PasteStats localStats{};
    assert(MelodyBarClipboard::wrapInto(clip, 0, kLocalBar, wrapped, localStats) ==
           MelodyBarClipboard::Result::Ready);
    assert(localStats.shortened == 1);
    assert(SharedMelodyBarClipboard::storeMelodyFromLocal(clip));
    seqtrak::Snapshot preview{};
    auto scratch = std::unique_ptr<Buffer>(new Buffer{});
    MelodyBarClipboard::PasteStats seqStats{};
    assert(SharedMelodyBarClipboard::previewMelodyPasteToSeqtrak(pattern(16), 0, 0, true, *scratch,
                                                                 preview, seqStats) ==
           seqtrak::BarClipboardError::Ok);
    assert(seqStats.shortened == 1 && seqStats.dropped == 0);
    assert(preview.count == 2);
  }

  // L. Only 1, 2, 4 or 8 bars: a 3-bar SEQTRAK source is refused, a 2-bar one is kept.
  {
    auto three = pattern(48);
    three.count = 1;
    three.raw[0] = {0, 0, 0, 60, 100, 64, 0, 48};
    assert(SharedMelodyBarClipboard::storeMelodyFromSeqtrak(three, 0, true) ==
           seqtrak::BarClipboardError::MelodyLength);
    auto two = pattern(32);
    two.count = 1;
    two.raw[0] = {0, 0, 0, 60, 100, 64, 0, 48};
    assert(SharedMelodyBarClipboard::storeMelodyFromSeqtrak(two, 0, true) ==
           seqtrak::BarClipboardError::Ok);
    // A 3-bar destination is refused before anything is written.
    seqtrak::Snapshot preview{};
    auto scratch = std::unique_ptr<Buffer>(new Buffer{});
    MelodyBarClipboard::PasteStats stats{};
    assert(SharedMelodyBarClipboard::previewMelodyPasteToSeqtrak(pattern(48), 0, 0, true, *scratch,
                                                                 preview, stats) ==
           seqtrak::BarClipboardError::MelodyLength);
  }

  // M. Region paste, local. A 4-bar destination with one note per bar.
  auto fourBars = [] {
    Buffer p{};
    p.lengthTicks = 4 * kLocalBar;
    p.count = 4;
    p.events[0] = ev(0, 16, 50);
    p.events[1] = ev(384, 16, 51);
    p.events[2] = ev(768, 16, 52);
    p.events[3] = ev(1152, 16, 53);
    return p;
  };
  // M1. A 2-bar clip at bar 3 replaces bars 3-4; bars 1-2 stay as they were.
  {
    Buffer clip{};
    clip.lengthTicks = 2 * kLocalBar;
    clip.count = 2;
    clip.events[0] = ev(0, 16, 60);
    clip.events[1] = ev(384, 16, 62);
    Buffer after{};
    MelodyBarClipboard::PasteStats stats{};
    assert(MelodyBarClipboard::preparePasteWhole(fourBars(), 768, clip, after, stats) ==
           MelodyBarClipboard::Result::Ready);
    assert(after.count == 4);
    assert(after.events[0].note == 50 && after.events[0].startTick == 0);
    assert(after.events[1].note == 51 && after.events[1].startTick == 384);
    assert(after.events[2].note == 60 && after.events[2].startTick == 768);
    assert(after.events[3].note == 62 && after.events[3].startTick == 1152);
    assert(stats.wrapped == 0 && stats.shortened == 0);
  }
  // M2. Mid-bar cursor (tick 400, inside bar 2): the span starts at bar 2 and runs 2 bars.
  {
    Buffer clip{};
    clip.lengthTicks = kLocalBar;
    clip.count = 1;
    clip.events[0] = ev(0, 16, 60);
    Buffer after{};
    MelodyBarClipboard::PasteStats stats{};
    assert(MelodyBarClipboard::preparePasteWhole(fourBars(), 400, clip, after, stats) ==
           MelodyBarClipboard::Result::Ready);
    assert(after.count == 3);
    assert(after.events[0].note == 50 && after.events[0].startTick == 0);
    assert(after.events[1].note == 60 && after.events[1].startTick == 400);
    assert(after.events[2].note == 53 && after.events[2].startTick == 1152);
    assert(stats.shortened == 0);
  }
  // M3. Wrap: a 2-bar clip at bar 4 covers bars 4 and 1, so bars 2-3 stay.
  {
    Buffer clip{};
    clip.lengthTicks = 2 * kLocalBar;
    clip.count = 2;
    clip.events[0] = ev(0, 16, 60);
    clip.events[1] = ev(384, 16, 62);
    Buffer after{};
    MelodyBarClipboard::PasteStats stats{};
    assert(MelodyBarClipboard::preparePasteWhole(fourBars(), 1152, clip, after, stats) ==
           MelodyBarClipboard::Result::Ready);
    assert(after.count == 4);
    assert(after.events[0].note == 62 && after.events[0].startTick == 0);
    assert(after.events[1].note == 51 && after.events[1].startTick == 384);
    assert(after.events[2].note == 52 && after.events[2].startTick == 768);
    assert(after.events[3].note == 60 && after.events[3].startTick == 1152);
    assert(stats.wrapped == 1);
  }
  // M4. A kept note from bar 2 that runs into the span (bar 3) is cut at the span start.
  {
    Buffer dest = fourBars();
    dest.events[1].durationSubticks = 2 * kLocalBar * 16;  // bar 2 into bar 3 and bar 4
    Buffer clip{};
    clip.lengthTicks = 2 * kLocalBar;
    clip.count = 1;
    clip.events[0] = ev(0, 16, 60);
    Buffer after{};
    MelodyBarClipboard::PasteStats stats{};
    assert(MelodyBarClipboard::preparePasteWhole(dest, 768, clip, after, stats) ==
           MelodyBarClipboard::Result::Ready);
    assert(after.count == 3);
    assert(after.events[0].note == 50 && after.events[0].startTick == 0);
    assert(after.events[1].note == 51 && after.events[1].startTick == 384);
    assert(after.events[1].durationSubticks == kLocalBar * 16);  // cut to bar 2's length
    assert(after.events[2].note == 60 && after.events[2].startTick == 768);
    assert(stats.shortened == 1);
  }
  // M5. A clip as long as the destination replaces every note.
  {
    Buffer clip{};
    clip.lengthTicks = 4 * kLocalBar;
    clip.count = 1;
    clip.events[0] = ev(0, 16, 70);
    Buffer after{};
    MelodyBarClipboard::PasteStats stats{};
    assert(MelodyBarClipboard::preparePasteWhole(fourBars(), 0, clip, after, stats) ==
           MelodyBarClipboard::Result::Ready);
    assert(after.count == 1 && after.events[0].note == 70);
  }
  // M6. Over the 128-note cap is refused and `after` is not touched.
  {
    Buffer dest{};
    dest.lengthTicks = 4 * kLocalBar;
    dest.count = 100;
    for (unsigned i = 0; i < 100; ++i) dest.events[i] = ev(uint16_t(i), 16, 40);
    Buffer clip{};
    clip.lengthTicks = 2 * kLocalBar;
    clip.count = 30;
    for (unsigned i = 0; i < 30; ++i) clip.events[i] = ev(uint16_t(i), 16, 60);
    Buffer after{};
    after.count = 7;
    MelodyBarClipboard::PasteStats stats{};
    assert(MelodyBarClipboard::preparePasteWhole(dest, 768, clip, after, stats) ==
           MelodyBarClipboard::Result::Full);
    assert(after.count == 7);
  }

  // N. Region paste on SEQTRAK (bases from fourBarRows: steps 1, 17, 33, 49).
  auto fourBarRows = [] {
    seqtrak::Snapshot b = pattern(64);
    b.count = 4;
    b.raw[0] = {0, 0, 0, 50, 100, 64, 0, 48};
    b.raw[1] = {15, 0, 0, 51, 100, 64, 0, 48};
    b.raw[2] = {30, 0, 0, 52, 100, 64, 0, 48};
    b.raw[3] = {45, 0, 0, 53, 100, 64, 0, 48};
    return b;
  };
  auto storeClip = [](uint16_t steps, seqtrak::Snapshot src) {
    (void)steps;
    return SharedMelodyBarClipboard::storeMelodyFromSeqtrak(src, 0, true);
  };
  // N1. A 1-bar clip at step 32 (bar 3): only bar 3's row is deleted (bar 4 stays), the
  // pasted note is added, and nothing needs a gate edit.
  {
    seqtrak::Snapshot clipSrc = pattern(16);
    clipSrc.count = 1;
    clipSrc.raw[0] = {0, 0, 0, 60, 100, 64, 0, 48};
    assert(storeClip(16, clipSrc) == seqtrak::BarClipboardError::Ok);
    seqtrak::Snapshot preview{};
    auto scratch = std::unique_ptr<Buffer>(new Buffer{});
    MelodyBarClipboard::PasteStats stats{};
    assert(SharedMelodyBarClipboard::previewMelodyPasteToSeqtrak(fourBarRows(), 32, 0, true,
                                                                 *scratch, preview, stats) ==
           seqtrak::BarClipboardError::Ok);
    assert(preview.count == 4 && preview.raw[3][3] == 60);
    auto plan = std::unique_ptr<SharedMelodyBarClipboard::WholePlan>(new SharedMelodyBarClipboard::WholePlan);
    assert(SharedMelodyBarClipboard::planWholeWrite(fourBarRows(), preview, *plan));
    assert(plan->gateCount == 0);
    assert(plan->delCount == 1 && plan->del[0] == 2);
    assert(plan->addCount == 1 && plan->add[0] == 3);
    assert(stats.shortened == 0);
  }
  // N2. The kept row from bar 2 (step 17, gate 2 bars) runs into bar 3: its gate is cut
  // at the span start in place (one coarse gate op: 1920 = 16 x 120), not deleted.
  {
    seqtrak::Snapshot base = fourBarRows();
    base.raw[1][6] = 30;  // gate 3840 Yamaha ticks: 2 bars
    base.raw[1][7] = 0;
    seqtrak::Snapshot clipSrc = pattern(16);
    clipSrc.count = 1;
    clipSrc.raw[0] = {0, 0, 0, 60, 100, 64, 0, 48};
    assert(storeClip(16, clipSrc) == seqtrak::BarClipboardError::Ok);
    seqtrak::Snapshot preview{};
    auto scratch = std::unique_ptr<Buffer>(new Buffer{});
    MelodyBarClipboard::PasteStats stats{};
    assert(SharedMelodyBarClipboard::previewMelodyPasteToSeqtrak(base, 32, 0, true, *scratch,
                                                                 preview, stats) ==
           seqtrak::BarClipboardError::Ok);
    auto plan = std::unique_ptr<SharedMelodyBarClipboard::WholePlan>(new SharedMelodyBarClipboard::WholePlan);
    assert(SharedMelodyBarClipboard::planWholeWrite(base, preview, *plan));
    assert(plan->gateCount == 1);
    assert(plan->gates[0].row == 1 && plan->gates[0].delta == 1920);  // 3840 -> 1920
    assert(plan->delCount == 1 && plan->del[0] == 2 && plan->addCount == 1);
    assert(stats.shortened == 1);
    // The base row itself is never deleted or re-added.
    for (unsigned i = 0; i < plan->delCount; ++i) assert(plan->del[i] != 1);
  }
  // N3. Span-end clamp on SEQTRAK, called directly: a note two bars long, pasted into a
  // one-bar span at bar 3, must end at the span end (gate 1920 Yamaha ticks, not 3840).
  // A validated clipboard never holds such a note (validate rejects it), so the clamp is
  // only reachable this way; the test pins it.
  {
    Buffer clip{};
    clip.lengthTicks = kLocalBar;
    clip.count = 1;
    clip.events[0] = ev(2 * kLocalBar, 2 * kLocalBar * 16, 60);  // already placed in the span
    seqtrak::Snapshot candidate = fourBarRows();
    candidate.count = 0;
    MelodyBarClipboard::Region span{2 * kLocalBar, kLocalBar, false};
    MelodyBarClipboard::PasteStats stats{};
    assert(SharedMelodyBarClipboard::appendLocalEventsToSeqtrak(
               candidate, clip, 0, 4 * kLocalBar, 0, span, stats) ==
           seqtrak::BarClipboardError::Ok);
    assert(candidate.count == 1 && candidate.raw[0][3] == 60);
    assert(candidate.raw[0][6] * 128 + candidate.raw[0][7] == 1920);
    assert(stats.shortened == 1);
  }
  // N4. A kept row whose gate runs past the loop end (starts 7200, gate 1000, loop 7680).
  // Span at bar 2: the note does not reach it, so it would be kept, but a kept note across
  // the loop end is refused with its own error (GateCrossesLoop), nothing written.
  // Span at bar 1: the note sounds into the span round the loop end, so its gate is cut to
  // the span start (480 Yamaha ticks).
  {
    seqtrak::Snapshot base = pattern(64);
    base.count = 1;
    base.raw[0] = {56, 32, 0, 70, 100, 64, 7, 104};
    seqtrak::Snapshot clipSrc = pattern(16);
    clipSrc.count = 1;
    clipSrc.raw[0] = {0, 0, 0, 60, 100, 64, 0, 48};
    assert(storeClip(16, clipSrc) == seqtrak::BarClipboardError::Ok);
    seqtrak::Snapshot preview{};
    auto scratch = std::unique_ptr<Buffer>(new Buffer{});
    MelodyBarClipboard::PasteStats stats{};
    assert(SharedMelodyBarClipboard::previewMelodyPasteToSeqtrak(base, 16, 0, true, *scratch,
                                                                 preview, stats) ==
           seqtrak::BarClipboardError::GateCrossesLoop);
    assert(SharedMelodyBarClipboard::previewMelodyPasteToSeqtrak(base, 0, 0, true, *scratch,
                                                                 preview, stats) ==
           seqtrak::BarClipboardError::Ok);
    assert(preview.count == 2 && preview.raw[0][3] == 70);
    assert(preview.raw[0][6] * 128 + preview.raw[0][7] == 480);
  }
  // N6. A kept note at 6000 (bar 4) with gate 4000 runs round the loop end into a span
  // starting at bar 2 (1920). Cut at the span start it would still cross the loop end (3600
  // ends at 9600), so it is cut at the loop end instead: gate 1680. Accepted, not refused.
  {
    seqtrak::Snapshot base = pattern(64);
    base.count = 1;
    base.raw[0] = {46, 112, 0, 52, 100, 64, 31, 32};  // start 6000, gate 4000
    seqtrak::Snapshot clipSrc = pattern(16);
    clipSrc.count = 1;
    clipSrc.raw[0] = {0, 0, 0, 60, 100, 64, 0, 48};
    assert(storeClip(16, clipSrc) == seqtrak::BarClipboardError::Ok);
    seqtrak::Snapshot preview{};
    auto scratch = std::unique_ptr<Buffer>(new Buffer{});
    MelodyBarClipboard::PasteStats stats{};
    assert(SharedMelodyBarClipboard::previewMelodyPasteToSeqtrak(base, 16, 0, true, *scratch,
                                                                 preview, stats) ==
           seqtrak::BarClipboardError::Ok);
    assert(preview.count == 2 && preview.raw[0][3] == 52);
    assert(preview.raw[0][6] * 128 + preview.raw[0][7] == 1680);
    assert(preview.raw[1][3] == 60);
    assert(stats.shortened == 1);
  }
  // N5. A row before the grid origin: refused by a partial paste (OutOfRange), but a
  // whole-melody paste replaces it without complaint.
  {
    seqtrak::Snapshot base = fourBarRows();
    base.raw[0] = {0, 2, 0, 50, 100, 64, 0, 48};  // absolute 2, origin 5
    seqtrak::Snapshot clipSrc = pattern(16);
    clipSrc.count = 1;
    clipSrc.raw[0] = {0, 0, 0, 60, 100, 64, 0, 48};
    assert(storeClip(16, clipSrc) == seqtrak::BarClipboardError::Ok);
    seqtrak::Snapshot preview{};
    auto scratch = std::unique_ptr<Buffer>(new Buffer{});
    MelodyBarClipboard::PasteStats stats{};
    assert(SharedMelodyBarClipboard::previewMelodyPasteToSeqtrak(base, 32, 5, true, *scratch,
                                                                 preview, stats) ==
           seqtrak::BarClipboardError::OutOfRange);
    seqtrak::Snapshot whole = pattern(16);
    whole.count = 1;
    whole.raw[0] = {0, 2, 0, 50, 100, 64, 0, 48};
    seqtrak::Snapshot wholeClip = pattern(64);
    wholeClip.count = 1;
    wholeClip.raw[0] = {0, 0, 0, 60, 100, 64, 0, 48};
    assert(storeClip(64, wholeClip) == seqtrak::BarClipboardError::Ok);
    seqtrak::Snapshot wholeBase = pattern(64);
    wholeBase.count = 1;
    wholeBase.raw[0] = {0, 2, 0, 50, 100, 64, 0, 48};
    assert(SharedMelodyBarClipboard::previewMelodyPasteToSeqtrak(wholeBase, 0, 5, true, *scratch,
                                                                 preview, stats) ==
           seqtrak::BarClipboardError::Ok);
    assert(preview.count == 1 && preview.raw[0][3] == 60);
  }

  // Four-bar performance through both format boundaries. The destination is eight
  // bars and the paste starts on bar 3, so bars 1-2 and 7-8 are outside the span.
  {
    using Row = std::array<uint8_t, 8>;
    auto row = [](uint16_t start, uint16_t gate, uint8_t note, uint8_t velocity) -> Row {
      return {uint8_t(start >> 7), uint8_t(start & 127), 0, note, velocity, 64,
              uint8_t(gate >> 7), uint8_t(gate & 127)};
    };
    auto source = pattern(64);
    const Row melody[] = {row(0, 240, 60, 91), row(0, 240, 64, 82), row(0, 240, 67, 73),
                          row(275, 95, 62, 88), row(3780, 400, 69, 96), row(6000, 120, 71, 86)};
    source.count = 6;
    for (unsigned i = 0; i < source.count; ++i) source.raw[i] = melody[i];
    assert(SharedMelodyBarClipboard::storeMelodyFromSeqtrak(source, 0, true) ==
           seqtrak::BarClipboardError::Ok);
    const Buffer clip = *SharedMelodyBarClipboard::buffer();
    assert(clip.lengthTicks == 1536 && clip.count == 6);
    const PhraseRuntime::RuntimeSynthEvent wanted[] = {
      {0, 768, 60, 91, 100, 0, 0, 0}, {0, 768, 64, 82, 100, 0, 0, 0},
      {0, 768, 67, 73, 100, 0, 0, 0}, {55, 304, 62, 88, 100, 0, 0, 0},
      {756, 1280, 69, 96, 100, 0, 0, 0}, {1200, 384, 71, 86, 100, 0, 0, 0}
    };

    Buffer baseLocal{};
    baseLocal.lengthTicks = 8 * kLocalBar;
    baseLocal.count = 4;
    baseLocal.events[0] = ev(0, 16, 45);
    baseLocal.events[1] = ev(744, 48 * 16, 47);  // starts before the span, sounds into it
    baseLocal.events[2] = ev(768, 16, 48);       // replaced
    baseLocal.events[3] = ev(2304, 16, 49);      // exactly on the first protected bar
    Buffer after{};
    PasteStats stats{};
    assert(preparePasteWhole(baseLocal, 768, clip, after, stats) == Result::Ready);
    assert(after.lengthTicks == baseLocal.lengthTicks && after.count == 9);
    assert(stats.shortened == 1 && stats.dropped == 0);
    assert(std::memcmp(&after.events[0], &baseLocal.events[0], sizeof(wanted[0])) == 0);
    assert(std::memcmp(&after.events[8], &baseLocal.events[3], sizeof(wanted[0])) == 0);
    assert(after.events[1].startTick == 744 && after.events[1].note == 47 &&
           after.events[1].durationSubticks == 24 * 16);
    for (unsigned i = 0; i < clip.count; ++i) {
      auto expected = wanted[i];
      assert(std::memcmp(&clip.events[i], &expected, sizeof(expected)) == 0);
      expected.startTick += 768;
      assert(std::memcmp(&after.events[i + 2], &expected, sizeof(expected)) == 0);
    }

    // Recopied from a four-bar local slot. Check Yamaha bytes independently of the
    // conversion helper (five Yamaha ticks per local tick).
    assert(SharedMelodyBarClipboard::storeMelodyFromLocal(clip));
    auto baseYamaha = pattern(128);
    baseYamaha.count = 4;
    baseYamaha.raw[0] = row(0, 5, 45, 100);
    baseYamaha.raw[1] = row(3720, 240, 47, 100);
    baseYamaha.raw[2] = row(3840, 5, 48, 100);
    baseYamaha.raw[3] = row(11520, 5, 49, 100);
    seqtrak::Snapshot preview{};
    Buffer scratch{};
    assert(SharedMelodyBarClipboard::previewMelodyPasteToSeqtrak(
               baseYamaha, 32, 0, true, scratch, preview, stats) == seqtrak::BarClipboardError::Ok);
    assert(preview.steps == 128 && preview.count == 9);
    assert(stats.shortened == 1 && stats.dropped == 0);
    assert(preview.raw[0] == baseYamaha.raw[0] && preview.raw[2] == baseYamaha.raw[3]);
    assert(preview.raw[1] == row(3720, 120, 47, 100));
    const Row expectedYamaha[] = {row(3840, 240, 60, 91), row(3840, 240, 64, 82),
      row(3840, 240, 67, 73), row(4115, 95, 62, 88), row(7620, 400, 69, 96), row(9840, 120, 71, 86)};
    for (unsigned i = 0; i < source.count; ++i) {
      assert(preview.raw[i + 3] == expectedYamaha[i]);
      assert(source.raw[i] == melody[i]);
    }
  }

  std::puts("melody whole clipboard PASS");
  return 0;
}
