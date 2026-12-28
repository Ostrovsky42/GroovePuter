#pragma once
#include "session.h"
#include <cstdint>

namespace seqtrak {
// Validate a length proposal before the verified transport transaction.
enum class LengthPreviewError : uint8_t {
  Ok, InvalidPattern, InvalidLength, NoteOutsidePattern
};
struct LengthImpact {
  uint8_t removed{}, shortened{};
};

inline uint16_t nextLengthPreset(uint16_t steps, int direction) {
  if (steps < 1 || steps > 128 || direction == 0) return 0;
  constexpr uint16_t presets[] = {16, 32, 64, 128};
  if (direction > 0) {
    for (uint16_t value : presets) if (value > steps) return value;
    return 128;
  }
  for (int i = 3; i >= 0; --i) if (presets[i] < steps) return presets[i];
  return 16;
}

inline LengthPreviewError previewPatternLength(const Snapshot& snapshot,
                                               uint16_t newSteps,
                                               int32_t origin,
                                               LengthImpact* impact = nullptr) {
  if (impact) *impact = {};
  if (snapshot.isDrum() || snapshot.localPart > 3 || snapshot.globalPart != 7 + snapshot.localPart ||
      snapshot.count > 127 || snapshot.steps < 1 || snapshot.steps > 128 ||
      origin < 0 || origin >= 120) return LengthPreviewError::InvalidPattern;
  if (newSteps < 1 || newSteps > 128) return LengthPreviewError::InvalidLength;
  const int32_t oldEnd = int32_t(snapshot.steps) * 120;
  const int32_t newEnd = int32_t(newSteps) * 120;
  LengthImpact affected{};
  for (unsigned i = 0; i < snapshot.count; ++i) {
    const auto& note = snapshot.raw[i];
    for (uint8_t byte : note) if (byte > 127) return LengthPreviewError::InvalidPattern;
    int32_t start = int32_t(note[0]) * 128 + note[1] - origin;
    // A pickup before the aligned first step belongs to the previous end of
    // this cyclic pattern, not to an invalid negative time.
    if (start < 0) start += oldEnd;
    const int32_t gate = int32_t(note[6]) * 128 + note[7];
    if (note[2] != 0 || note[4] == 0 || gate < 1 || start < 0 ||
        start >= oldEnd)
      return LengthPreviewError::InvalidPattern;
    // Increasing the loop cannot truncate an existing note, including a note
    // that already wraps past the old loop end.
    if (newSteps >= snapshot.steps) continue;
    if (start >= newEnd) ++affected.removed;
    else if (start + gate > newEnd) ++affected.shortened;
  }
  if (impact) *impact = affected;
  if (affected.removed || affected.shortened) return LengthPreviewError::NoteOutsidePattern;
  return LengthPreviewError::Ok;
}

// Compare full pattern contents before and after a proposed length change.
inline bool verifyPatternLengthSnapshot(const Snapshot& before, const Snapshot& after,
                                        uint16_t expectedSteps) {
  if (before.usbGeneration != after.usbGeneration || before.project != after.project ||
      before.mode != after.mode || before.globalPart != after.globalPart ||
      before.localPart != after.localPart || before.slot != after.slot ||
      before.count != after.count || before.count > 127 || after.steps != expectedSteps)
    return false;
  for (unsigned i = 0; i < before.count; ++i)
    if (before.raw[i] != after.raw[i]) return false;
  return true;
}

// Isolated proposal only. Sending requires a verified transaction around it.
inline bool preparePatternLengthFrame(const Snapshot& snapshot, uint16_t steps,
                                      int32_t origin, Frame& out) {
  out = {};
  if (previewPatternLength(snapshot, steps, origin) != LengthPreviewError::Ok)
    return false;
  Address address{};
  if (!stepsAddress(snapshot.globalPart, snapshot.slot, address)) return false;
  out.bytes = {0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c,
               address.high, address.middle, address.low,
               static_cast<uint8_t>(steps / 128),
               static_cast<uint8_t>(steps % 128), 0xf7};
  out.size = 12;
  return true;
}
}  // namespace seqtrak
