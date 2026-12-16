#pragma once
#ifndef GROOVEPUTER_MELODY_BAR_CLIPBOARD_H
#define GROOVEPUTER_MELODY_BAR_CLIPBOARD_H

#include "runtime_phrase_edit.h"

// Manual clipboard only. This does not relax the generator's range contract.
// Callers allocate the buffers and commit the prepared before/after images
// through the normal local phrase Undo owner.
namespace MelodyBarClipboard {
using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
using Event = PhraseRuntime::RuntimeSynthEvent;
constexpr uint32_t kBar = PhraseRuntime::kTicksPerBar;
constexpr uint32_t kSub = PhraseRuntime::kSubticksPerTick;
enum class Result { Ready, Invalid, InvalidBar, CrossingBoundary, Full };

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
} // namespace MelodyBarClipboard
#endif  // GROOVEPUTER_MELODY_BAR_CLIPBOARD_H
