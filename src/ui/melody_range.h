#pragma once

#include <algorithm>
#include "src/phrase/runtime_phrase_timing.h"

namespace MelodyRange {
using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
using Event = PhraseRuntime::RuntimeSynthEvent;

// Half-open time, inclusive pitch. Test the stored onset, never a projected
// pixel, the grid-rounded onset or a sustain passing through the box.
struct Bounds {
  int begin, end, low, high;
  bool contains(const Event& e) const {
    return e.startTick >= begin && e.startTick < end && e.note >= low && e.note <= high;
  }
  int count(const Buffer& b) const {
    int n = 0;
    for (unsigned i = 0; i < b.count; ++i) n += contains(b.events[i]);
    return n;
  }
  Bounds shifted(int ticks, int pitch) const {
    return {begin + ticks, end + ticks, low + pitch, high + pitch};
  }
  bool fits(int length) const {
    return begin >= 0 && begin < end && end <= length && low >= 0 && low <= high && high <= 127;
  }
};

enum class Action : uint8_t { Copy, Move, Erase };
enum class Result : uint8_t { Ready, Empty, Outside, Same, Full, ChordFull, Conflict, Invalid };

// Pitch-only edits retain buffer order, including the order of chord
// siblings. Check conflicts after mapping the entire group, not mid-shift.
template<class Map>
inline Result transpose(const Buffer& source, Bounds box, Map map, Buffer& scratch) {
  if (!RuntimePhraseEdit::validate(source) || !box.fits(source.lengthTicks)) return Result::Invalid;
  if (!box.count(source)) return Result::Empty;
  scratch = source;
  for (unsigned i = 0; i < source.count; ++i) {
    if (!box.contains(source.events[i])) continue;
    const int pitch = map(source.events[i].note);
    if (pitch < 0 || pitch > 127) return Result::Outside;
    scratch.events[i].note = pitch;
  }
  for (unsigned i = 0; i < source.count; ++i) {
    if (!box.contains(source.events[i])) continue;
    const auto& e = scratch.events[i];
    const auto start = e.startTick * RuntimePhraseTiming::kSub;
    if (RuntimePhraseTiming::overlapsSamePitch(scratch, i, start, start + e.durationSubticks))
      return Result::Conflict;
  }
  return Result::Ready;
}

// The caller owns scratch. Only Ready can be committed. Remove *all* moving
// notes before checking the destination so a block may overlap itself.
inline Result prepare(const Buffer& source, Bounds box, Action action,
                      int ticks, int pitch, Buffer& scratch) {
  if (!RuntimePhraseEdit::validate(source) || !box.fits(source.lengthTicks)) return Result::Invalid;
  const int count = box.count(source);
  if (!count) return Result::Empty;
  if (action != Action::Erase) {
    if (!ticks && !pitch) return Result::Same;
    if (!box.shifted(ticks, pitch).fits(source.lengthTicks)) return Result::Outside;
  }
  if (action == Action::Move && !ticks)
    return transpose(source, box, [pitch](int n) { return n + pitch; }, scratch);
  if (action == Action::Copy && source.count + count > PhraseRuntime::kMaxSynthEvents)
    return Result::Full;

  scratch = source;
  scratch.count = 0;
  for (unsigned i = 0; i < source.count; ++i) {
    const auto& e = source.events[i];
    if (action == Action::Copy || !box.contains(e)) scratch.events[scratch.count++] = e;
  }
  if (action == Action::Erase) return Result::Ready;
  constexpr auto sub = RuntimePhraseTiming::kSub;
  for (unsigned i = 0; i < source.count; ++i) {
    auto e = source.events[i];
    if (!box.contains(e)) continue;
    e.startTick += ticks;
    e.note += pitch;
    const auto begin = e.startTick * sub, end = begin + e.durationSubticks;
    if (end > source.lengthTicks * sub) return Result::Outside;
    unsigned voices = 0;
    for (unsigned j = 0; j < scratch.count; ++j) {
      const auto& other = scratch.events[j];
      if (other.startTick == e.startTick && ++voices >= RuntimePhraseTiming::kMaxChordVoices)
        return Result::ChordFull;
      const auto start = other.startTick * sub;
      if (other.note == e.note && begin < start + other.durationSubticks && start < end)
        return Result::Conflict;
    }
    unsigned pos = scratch.count++;
    while (pos && scratch.events[pos - 1].startTick > e.startTick) {
      scratch.events[pos] = scratch.events[pos - 1];
      --pos;
    }
    scratch.events[pos] = e;
  }
  return RuntimePhraseEdit::validate(scratch) ? Result::Ready : Result::Invalid;
}

// A session lives on just the active page, only while BLOCK is open. Its
// immutable snapshot doubles as the clipboard and the guarded before-image.
struct Session {
  Buffer before;
  int slot, start, pitch, tip, tipPitch, quantum;
  uint8_t generation;
  bool frozen{};
  Action action{Action::Copy};
  int dt{}, dp{};
  Bounds source() const {
    return {std::min(start, tip), std::max(start, tip) + quantum,
            std::min(pitch, tipPitch), std::max(pitch, tipPitch)};
  }
  Bounds target() const { return source().shifted(dt, dp); }
  int cursor() const { return frozen ? target().begin : tip; }
  int cursorPitch() const { return frozen ? target().low : tipPitch; }
};
}  // namespace MelodyRange
