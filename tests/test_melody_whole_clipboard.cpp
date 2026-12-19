// Whole-melody copy (Ctrl+Fn+C) and paste (Ctrl+V) on the clipboard helpers.
// Local rules: the paste replaces every note, keeps the destination length,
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

  std::puts("melody whole clipboard PASS");
  return 0;
}
