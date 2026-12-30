#pragma once
#ifndef GROOVEPUTER_RUNTIME_PHRASE_TIMING_H
#define GROOVEPUTER_RUNTIME_PHRASE_TIMING_H

#include <cstdint>
#include "runtime_phrase_edit.h"

// Fine timing for one local Melody note. A tick is 1/24 of a 1/16 step
// (kTicksPerBar 384 = 16 steps x 24), a subtick is 1/16 of a tick. Every
// function validates the whole phrase first and mutates only on success, so a
// refused edit leaves the phrase exactly as it was. newIndex is the note's index
// after chronological ordering (the same note stays the target).
namespace RuntimePhraseTiming {
using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
using Event = PhraseRuntime::RuntimeSynthEvent;
constexpr uint16_t kTicksPerCell = PhraseRuntime::kTicksPerBar / 16u;   // 24
constexpr uint32_t kSub = PhraseRuntime::kSubticksPerTick;               // 16
// Same cap as PhraseChordFocus (kMaxCellNotes): the chord focus helper cannot
// enumerate more notes in one cell.
constexpr uint16_t kMaxChordVoices = 16;

enum class Result : uint8_t {
  Changed = 0,
  NoChange,
  NoTarget,
  AtStart,      // the note would start before tick 0
  AtEnd,        // the note would end after the melody end
  TooShort,     // duration would drop below one tick
  ChordFull,    // the target tick already holds kMaxChordVoices notes (PhraseChordFocus cap)
  Overlap,      // a note of the same pitch would overlap
  Rejected,     // the phrase itself is invalid
};

// Same-pitch overlap test for an event with the given start and end (subticks).
inline bool overlapsSamePitch(const Buffer& phrase, uint16_t index,
                              uint32_t startSub, uint32_t endSub) {
  for (uint16_t j = 0; j < phrase.count; ++j) {
    if (j == index || phrase.events[j].note != phrase.events[index].note) continue;
    const uint32_t s = uint32_t(phrase.events[j].startTick) * kSub;
    const uint32_t e = s + phrase.events[j].durationSubticks;
    if (startSub < e && s < endSub) return true;
  }
  return false;
}

// Moves the event's start to newStart (ticks), keeping its duration.
inline Result applyStart(Buffer& phrase, uint16_t index, int32_t newStart, uint16_t& newIndex) {
  if (!RuntimePhraseEdit::validate(phrase)) return Result::Rejected;
  if (index >= phrase.count) return Result::NoTarget;
  if (newStart == phrase.events[index].startTick) return Result::NoChange;
  if (newStart < 0) return Result::AtStart;
  const uint32_t length = uint32_t(phrase.lengthTicks) * kSub;
  const uint32_t startSub = uint32_t(newStart) * kSub;
  const uint32_t endSub = startSub + phrase.events[index].durationSubticks;
  if (newStart >= phrase.lengthTicks || endSub > length) return Result::AtEnd;
  // Several notes may share a tick (a chord). Only a note of the same pitch that
  // would overlap is refused; the chord cap is kMaxChordVoices.
  uint16_t sameTick = 0;
  for (uint16_t j = 0; j < phrase.count; ++j)
    if (j != index && int32_t(phrase.events[j].startTick) == newStart) ++sameTick;
  if (sameTick + 1u > kMaxChordVoices) return Result::ChordFull;
  if (overlapsSamePitch(phrase, index, startSub, endSub)) return Result::Overlap;

  Event moved = phrase.events[index];
  moved.startTick = uint16_t(newStart);
  uint16_t i = index;
  while (i > 0 && phrase.events[i - 1].startTick > moved.startTick) {
    phrase.events[i] = phrase.events[i - 1];
    --i;
  }
  while (i + 1u < phrase.count && phrase.events[i + 1].startTick < moved.startTick) {
    phrase.events[i] = phrase.events[i + 1];
    ++i;
  }
  phrase.events[i] = moved;
  newIndex = i;
  return Result::Changed;
}

// Moves a note by deltaTicks (negative is earlier). Zero is NoChange.
inline Result moveByTicks(Buffer& phrase, uint16_t index, int32_t deltaTicks, uint16_t& newIndex) {
  if (!RuntimePhraseEdit::validate(phrase)) return Result::Rejected;
  if (index >= phrase.count) return Result::NoTarget;
  if (deltaTicks == 0) { newIndex = index; return Result::NoChange; }
  return applyStart(phrase, index, int32_t(phrase.events[index].startTick) + deltaTicks, newIndex);
}

// Moves a note's start to the nearest 1/16 grid line (ties go later).
inline Result snapToGrid(Buffer& phrase, uint16_t index, uint16_t& newIndex) {
  if (!RuntimePhraseEdit::validate(phrase)) return Result::Rejected;
  if (index >= phrase.count) return Result::NoTarget;
  const int32_t start = phrase.events[index].startTick;
  const int32_t grid = (start + kTicksPerCell / 2) / kTicksPerCell * kTicksPerCell;
  if (grid == start) { newIndex = index; return Result::NoChange; }
  return applyStart(phrase, index, grid, newIndex);
}

// Changes the duration by deltaTicks (subticks are deltaTicks * 16). The start
// stays; the note may not end past the melody end, shrink below one tick, or
// overlap a note of the same pitch.
inline Result lengthByTicks(Buffer& phrase, uint16_t index, int32_t deltaTicks, uint16_t& newIndex) {
  if (!RuntimePhraseEdit::validate(phrase)) return Result::Rejected;
  if (index >= phrase.count) return Result::NoTarget;
  if (deltaTicks == 0) { newIndex = index; return Result::NoChange; }
  const int64_t next = int64_t(phrase.events[index].durationSubticks) + int64_t(deltaTicks) * kSub;
  if (next < int64_t(kSub)) return Result::TooShort;
  const uint32_t startSub = uint32_t(phrase.events[index].startTick) * kSub;
  const uint32_t endSub = startSub + uint32_t(next);
  if (endSub > uint32_t(phrase.lengthTicks) * kSub || next > UINT16_MAX) return Result::AtEnd;
  if (overlapsSamePitch(phrase, index, startSub, endSub)) return Result::Overlap;
  phrase.events[index].durationSubticks = uint16_t(next);
  newIndex = index;
  return Result::Changed;
}

// Sets the duration to exactly `ticks` (one cell is kTicksPerCell). Same checks
// as lengthByTicks; NoChange when the duration already equals it.
inline Result setLengthTicks(Buffer& phrase, uint16_t index, uint16_t ticks, uint16_t& newIndex) {
  if (!RuntimePhraseEdit::validate(phrase)) return Result::Rejected;
  if (index >= phrase.count) return Result::NoTarget;
  const int32_t delta = int32_t(ticks) - int32_t(phrase.events[index].durationSubticks / kSub);
  if (phrase.events[index].durationSubticks % kSub != 0) {
    // Off-subtick durations: compare exactly in subticks.
    const uint32_t want = uint32_t(ticks) * kSub;
    if (want == phrase.events[index].durationSubticks) { newIndex = index; return Result::NoChange; }
    const uint32_t startSub = uint32_t(phrase.events[index].startTick) * kSub;
    if (want < kSub) return Result::TooShort;
    if (startSub + want > uint32_t(phrase.lengthTicks) * kSub) return Result::AtEnd;
    if (overlapsSamePitch(phrase, index, startSub, startSub + want)) return Result::Overlap;
    phrase.events[index].durationSubticks = uint16_t(want);
    newIndex = index;
    return Result::Changed;
  }
  return lengthByTicks(phrase, index, delta, newIndex);
}

}  // namespace RuntimePhraseTiming

#endif  // GROOVEPUTER_RUNTIME_PHRASE_TIMING_H
