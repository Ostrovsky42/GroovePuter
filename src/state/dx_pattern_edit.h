#pragma once
#ifndef GROOVEPUTER_SRC_STATE_DX_PATTERN_EDIT_H
#define GROOVEPUTER_SRC_STATE_DX_PATTERN_EDIT_H

#include <algorithm>
#include <cstring>
#include "../../dx_track.h"
#include "undo_owner.h"

namespace GroovePuterUndo {

// DX is a single resident bank. Its address never includes a 303 voice or page.
struct DxPatternUndoPayload {
  DxPattern before{};
  uint8_t slot = 0;
};

template <typename Guard>
bool commitDxPattern(DxTrack& track, uint8_t slot, const DxPattern& after, Guard guard) {
  if (slot >= 16 || !std::memcmp(&track.patterns[slot], &after, sizeof(after))) return false;
  const DxPatternUndoPayload receipt{track.patterns[slot], slot};
  return undoOwner().commitPrepared(UndoKind::Dx, receipt, [&] {
    guard([&] { track.patterns[slot] = after; });
  });
}

template <typename Guard>
UndoResult toggleDxPatternUndo(DxTrack& track, uint8_t slot, Guard guard) {
  return undoOwner().togglePrepared<DxPatternUndoPayload>(
      UndoKind::Dx,
      [slot](const DxPatternUndoPayload& old) { return slot < 16 && old.slot == slot; },
      [&](DxPatternUndoPayload& old) {
        guard([&] { exchangeFixedValue(track.patterns[slot], old.before); });
      });
}

namespace PatternEdit {

inline void clearStep(DxPattern& pattern, int i) {
  pattern.steps[i] = {};
}

inline void adjustNote(DxPattern& pattern, int i, int semitones) {
  auto& pitch = pattern.steps[i].note;
  // Zero is a rest. DX does not encode ties or fold pitches into the 303 range.
  if (!pitch) {
    if (semitones > 0) pitch = 60;
    return;
  }
  pitch = static_cast<uint8_t>(std::clamp<int>(pitch + semitones, 1, 127));
}

inline void adjustOctave(DxPattern& pattern, int i, int octaves) {
  adjustNote(pattern, i, octaves * 12);
}

template <typename Edit>
inline void editSelectedNote(DxPattern& pattern, int i, Edit&& edit) {
  if (pattern.steps[i].note) edit(pattern, i);
}

inline void rotate(DxPattern& pattern, int steps) {
  const int shift = (steps % 16 + 16) % 16;
  std::rotate(pattern.steps, pattern.steps + 16 - shift, pattern.steps + 16);
}

}  // namespace PatternEdit
}  // namespace GroovePuterUndo

#endif  // GROOVEPUTER_SRC_STATE_DX_PATTERN_EDIT_H
