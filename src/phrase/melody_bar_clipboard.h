#pragma once
#ifndef GROOVEPUTER_MELODY_BAR_CLIPBOARD_H
#define GROOVEPUTER_MELODY_BAR_CLIPBOARD_H

#include <cstdio>
#include "runtime_phrase_edit.h"

// Manual clipboard only. This does not relax the generator's range contract.
// Callers allocate the buffers and commit the prepared before/after images
// through the normal local phrase Undo owner.
namespace MelodyBarClipboard {
using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
using Event = PhraseRuntime::RuntimeSynthEvent;
constexpr uint32_t kBar = PhraseRuntime::kTicksPerBar;
constexpr uint32_t kSub = PhraseRuntime::kSubticksPerTick;
enum class Result { Ready, Invalid, InvalidBar, CrossingBoundary, Full, Empty };

inline bool crosses(const Event& e, uint32_t begin, uint32_t end) {
  const uint32_t start = uint32_t(e.startTick) * kSub;
  const uint32_t finish = start + e.durationSubticks;
  return start < end && finish > begin && (start < begin || finish > end);
}

// Copies a complete bar, including every chord voice and event field. A note
// crossing either boundary is rejected rather than silently truncated.
inline Result copy(const Buffer& source, unsigned bar, Buffer& clipboard) {
  if (&source == &clipboard || !RuntimePhraseEdit::validate(source)) return Result::Invalid;
  if (bar >= source.lengthTicks / kBar) return Result::InvalidBar;
  const uint32_t begin = bar * kBar * kSub, end = begin + kBar * kSub;
  for (unsigned i=0; i<source.count; ++i)
    if (crosses(source.events[i], begin, end)) return Result::CrossingBoundary;
  clipboard.count = 0;
  clipboard.lengthTicks = uint16_t(kBar);
  for (unsigned i=0; i<source.count; ++i) {
    const auto& e = source.events[i];
    if (e.startTick >= bar*kBar && e.startTick < (bar+1)*kBar) {
      auto& target = clipboard.events[clipboard.count++];
      target = e;
      target.startTick -= uint16_t(bar*kBar);
    }
  }
  return Result::Ready;
}

// Replaces a whole destination bar, leaving `source` and `clipboard` intact.
// Stable sorting preserves the order of equal onsets from both inputs.
inline Result preparePaste(const Buffer& source, unsigned bar,
                           const Buffer& clipboard, Buffer& after) {
  if (&source == &after || &clipboard == &after ||
      !RuntimePhraseEdit::validate(source) || !RuntimePhraseEdit::validate(clipboard) ||
      clipboard.lengthTicks != kBar) return Result::Invalid;
  if (bar >= source.lengthTicks / kBar) return Result::InvalidBar;
  const uint32_t begin = bar*kBar*kSub, end = begin+kBar*kSub;
  unsigned keep = 0;
  for (unsigned i=0; i<source.count; ++i) {
    const auto& e=source.events[i];
    if (crosses(e,begin,end)) return Result::CrossingBoundary;
    if (e.startTick < bar*kBar || e.startTick >= (bar+1)*kBar) ++keep;
  }
  if (keep + clipboard.count > PhraseRuntime::kMaxSynthEvents) return Result::Full;
  after = source;
  after.count = 0;
  for (unsigned i=0; i<source.count; ++i) {
    const auto& e=source.events[i];
    if (e.startTick < bar*kBar || e.startTick >= (bar+1)*kBar)
      after.events[after.count++] = e;
  }
  for (unsigned i=0; i<clipboard.count; ++i) {
    Event e=clipboard.events[i];
    e.startTick += uint16_t(bar*kBar);
    after.events[after.count++] = e;
  }
  for (unsigned i=1; i<after.count; ++i) {
    Event e=after.events[i];
    unsigned j=i;
    while (j && after.events[j-1].startTick > e.startTick) {
      after.events[j]=after.events[j-1]; --j;
    }
    after.events[j]=e;
  }
  return Result::Ready;
}

// Counts reported to the user after a whole-melody copy or paste.
struct PasteStats {
  uint16_t wrapped{};    // notes moved by the modulo wrap
  uint16_t shortened{};  // notes cut at the loop end (or to a same-pitch re-attack)
  uint16_t dropped{};    // identical duplicates the destination cannot hold
};

// Whole melody copy: the clipboard keeps the source length and every event.
inline Result copyWhole(const Buffer& source, Buffer& clipboard) {
  if (&source == &clipboard || !RuntimePhraseEdit::validate(source)) return Result::Invalid;
  if (source.count == 0) return Result::Empty;
  clipboard = source;
  return Result::Ready;
}

// Places every event at (start + cursorTick) modulo destLength. A note that would
// run past the loop end is cut there: the destination never holds a note across
// its end (RuntimePhraseEdit::validate). Sub-tick durations are kept exactly.
// Output stays in chronological order; equal onsets keep their source order.
// cutAtEnd=false keeps every duration and counts nothing: the SEQTRAK preview cuts and
// counts in one place (appendLocalEventsToSeqtrak), so a note is SHORTENED once.
inline Result wrapInto(const Buffer& clip, uint32_t cursorTick, uint16_t destLength,
                       Buffer& out, PasteStats& stats, bool cutAtEnd = true) {
  if (&clip == &out || destLength == 0 || clip.count > PhraseRuntime::kMaxSynthEvents) {
    return Result::Invalid;
  }
  stats = PasteStats{};
  out.count = 0;
  out.lengthTicks = destLength;
  const uint32_t loopSub = uint32_t(destLength) * kSub;
  for (unsigned i = 0; i < clip.count; ++i) {
    Event e = clip.events[i];
    const uint32_t raw = uint32_t(e.startTick) + cursorTick;
    if (raw >= destLength) ++stats.wrapped;
    const uint32_t pos = raw % destLength;
    const uint32_t startSub = pos * kSub;
    if (cutAtEnd && startSub + e.durationSubticks > loopSub) {
      e.durationSubticks = static_cast<uint16_t>(loopSub - startSub);
      ++stats.shortened;
    }
    e.startTick = static_cast<uint16_t>(pos);
    unsigned j = out.count++;
    while (j > 0 && out.events[j - 1].startTick > e.startTick) {
      out.events[j] = out.events[j - 1];
      --j;
    }
    out.events[j] = e;
  }
  return Result::Ready;
}

// The bars a whole-melody paste replaces: the bar-aligned span from the start of the
// cursor's bar, long enough to hold the clipboard from the cursor on. The span wraps
// modulo the destination length. `whole` means the span covers the destination.
struct Region {
  uint32_t start{};   // local tick where the span starts
  uint32_t length{};  // ticks, bar aligned (destLength when whole)
  bool whole{};
};
inline Region pasteRegion(uint32_t cursorTick, uint32_t clipLength, uint32_t destLength) {
  Region r{};
  const uint32_t cursor = cursorTick % destLength;
  const uint64_t need = uint64_t(cursor % kBar) + clipLength;
  const uint64_t len = (need + kBar - 1) / kBar * kBar;
  r.whole = len >= destLength;
  r.start = r.whole ? 0u : (cursor / kBar) * kBar;
  r.length = r.whole ? destLength : uint32_t(len);
  return r;
}
// Ticks from the region start to `tick`, modulo the destination length.
inline uint32_t regionOffset(uint32_t tick, const Region& r, uint32_t destLength) {
  return (tick % destLength + destLength - r.start) % destLength;
}

// Whole melody paste. Destination notes whose start lies in the region are removed;
// a kept note that starts before the region and sounds into it is cut at the region
// start; a pasted note is cut at the region end and at the loop end. Notes outside
// the region are kept. A region that covers the destination replaces every note.
// Each note counts once in `shortened`, however many of those cuts apply to it.
inline Result preparePasteWhole(const Buffer& phrase, uint32_t cursorTick,
                                const Buffer& clipboard, Buffer& after, PasteStats& stats) {
  if (&after == &phrase || &after == &clipboard ||
      !RuntimePhraseEdit::validate(phrase) || !RuntimePhraseEdit::validate(clipboard)) {
    return Result::Invalid;
  }
  const uint32_t destLength = phrase.lengthTicks;
  if (destLength == 0 || clipboard.count > PhraseRuntime::kMaxSynthEvents) return Result::Invalid;
  const Region region = pasteRegion(cursorTick, clipboard.lengthTicks, destLength);
  const uint32_t loopSub = destLength * kSub;
  stats = PasteStats{};

  unsigned kept = 0;
  for (unsigned i = 0; i < phrase.count; ++i) {
    if (!region.whole && regionOffset(phrase.events[i].startTick, region, destLength) >= region.length) ++kept;
  }
  if (kept + clipboard.count > PhraseRuntime::kMaxSynthEvents) return Result::Full;

  after.count = 0;
  after.lengthTicks = uint16_t(destLength);
  for (unsigned i = 0; i < phrase.count; ++i) {
    Event e = phrase.events[i];
    if (region.whole || regionOffset(e.startTick, region, destLength) < region.length) continue;
    if (!region.whole) {
      // Outside the region: distance from this start to the region start, in subticks.
      const uint32_t distance = (destLength - regionOffset(e.startTick, region, destLength)) * kSub;
      if (e.durationSubticks > distance) {
        e.durationSubticks = static_cast<uint16_t>(distance);
        ++stats.shortened;
      }
    }
    after.events[after.count++] = e;
  }
  const uint32_t cursor = cursorTick % destLength;
  for (unsigned i = 0; i < clipboard.count; ++i) {
    Event e = clipboard.events[i];
    const uint32_t raw = uint32_t(e.startTick) + cursor;
    if (raw >= destLength) ++stats.wrapped;
    const uint32_t pos = raw % destLength;
    const uint32_t startSub = pos * kSub;
    uint32_t limit = loopSub - startSub;
    if (!region.whole) {
      // Guard only: a validated clipboard never holds a note past its own end, so a pasted
      // note cannot reach past the span end. Kept so a broken clipboard cannot overwrite bars.
      const uint32_t regionLimit = (region.length - regionOffset(pos, region, destLength)) * kSub;
      if (regionLimit < limit) limit = regionLimit;
    }
    if (e.durationSubticks > limit) {
      e.durationSubticks = static_cast<uint16_t>(limit);
      ++stats.shortened;
    }
    e.startTick = static_cast<uint16_t>(pos);
    after.events[after.count++] = e;
  }
  // Stable insertion sort: kept notes stay ahead of pasted notes with the same onset.
  for (unsigned i = 1; i < after.count; ++i) {
    Event e = after.events[i];
    unsigned j = i;
    while (j && after.events[j - 1].startTick > e.startTick) {
      after.events[j] = after.events[j - 1];
      --j;
    }
    after.events[j] = e;
  }
  return RuntimePhraseEdit::validate(after) ? Result::Ready : Result::Invalid;
}
// The local toast: S = notes shortened (cut at the loop end, span end or span start),
// D = 0 (local keeps same-pitch repeats).
inline void formatWholePasteToast(char* out, size_t size, const PasteStats& stats) {
  std::snprintf(out, size, "PASTED MELODY S%u D%u  CTRL+Z",
                unsigned(stats.shortened), unsigned(stats.dropped));
}
} // namespace MelodyBarClipboard
#endif  // GROOVEPUTER_MELODY_BAR_CLIPBOARD_H
