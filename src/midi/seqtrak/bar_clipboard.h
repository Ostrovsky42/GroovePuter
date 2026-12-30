#pragma once
#include "pattern_length.h"
#include <array>
#include <cstdint>

namespace seqtrak {

enum class BarClipboardError : uint8_t {
  Ok, InvalidPattern, InvalidOrigin, IncompleteBar, CrossingBoundary,
  DifferentContext, StaleRevision, DestinationOccupied, TooManyNotes,
  OutOfRange, EmptyClipboard, MelodyLength, NoMemory, GateCrossesLoop
};

// Own one instance on demand. Rows retain their complete Yamaha event bytes.
// This is a local preview only and does not provide a USB write operation.
class BarClipboard {
 public:
  BarClipboardError copy(const Snapshot& source, uint16_t bar, int32_t origin,
                         bool originKnown) {
    valid_ = false;
    count_ = 0;
    if (!originKnown || origin < 0 || origin >= 120) return BarClipboardError::InvalidOrigin;
    if (source.isDrum() || source.localPart > 3 || source.globalPart != 7 + source.localPart ||
        source.steps < 1 || source.steps > 128 || source.count > 127)
      return BarClipboardError::InvalidPattern;
    if (uint32_t(bar + 1) * 16 > source.steps) return BarClipboardError::IncompleteBar;
    std::array<std::array<uint8_t, 8>, 127> copied{};
    uint8_t count = 0;
    const int32_t begin = int32_t(bar) * 1920;
    const int32_t end = begin + 1920;
    for (unsigned i = 0; i < source.count; ++i) {
      const auto& note = source.raw[i];
      for (uint8_t b : note) if (b > 127) return BarClipboardError::InvalidPattern;
      const int32_t start = int32_t(note[0]) * 128 + note[1] - origin;
      const int32_t gate = int32_t(note[6]) * 128 + note[7];
      if (note[2] != 0 || note[4] == 0 || gate < 1 || start < 0 ||
          start >= int32_t(source.steps) * 120 || start + gate > int32_t(source.steps) * 120)
        return BarClipboardError::InvalidPattern;
      if (start < end && start + gate > begin) {
        if (start < begin || start + gate > end) return BarClipboardError::CrossingBoundary;
        auto row = note;
        const int32_t relative = start - begin;
        row[0] = relative / 128;
        row[1] = relative % 128;
        copied[count++] = row;
      }
    }
    rows_ = copied;
    count_ = count;
    usbGeneration_ = source.usbGeneration;
    revision_ = source.revision;
    fingerprint_ = fingerprint(source);
    project_ = source.project;
    part_ = source.localPart;
    slot_ = source.slot;
    mode_ = source.mode;
    steps_ = source.steps;
    origin_ = origin;
    valid_ = true;
    return BarClipboardError::Ok;
  }

  BarClipboardError previewPaste(const Snapshot& source, uint16_t targetBar,
                                 int32_t origin, bool originKnown,
                                 Snapshot& preview) const {
    if (!valid_) return BarClipboardError::EmptyClipboard;
    if (!originKnown || origin != origin_) return BarClipboardError::InvalidOrigin;
    if (source.usbGeneration != usbGeneration_ || source.project != project_ ||
        source.localPart != part_ || source.globalPart != 7 + part_ ||
        source.slot != slot_ || source.mode != mode_ || source.steps != steps_)
      return BarClipboardError::DifferentContext;
    if (source.revision != revision_ || source.count > 127 ||
        fingerprint(source) != fingerprint_) return BarClipboardError::StaleRevision;
    if (uint32_t(targetBar + 1) * 16 > source.steps) return BarClipboardError::IncompleteBar;
    if (source.count > 127 || source.count + count_ > 127) return BarClipboardError::TooManyNotes;
    const int32_t begin = int32_t(targetBar) * 1920;
    const int32_t end = begin + 1920;
    for (unsigned i = 0; i < source.count; ++i) {
      const auto& note = source.raw[i];
      const int32_t start = int32_t(note[0]) * 128 + note[1] - origin;
      const int32_t gate = int32_t(note[6]) * 128 + note[7];
      if (start < end && start + gate > begin) return BarClipboardError::DestinationOccupied;
    }
    Snapshot candidate = source;
    for (unsigned i = 0; i < count_; ++i) {
      auto note = rows_[i];
      const int32_t start = begin + origin + int32_t(note[0]) * 128 + note[1];
      if (start < 0 || start > 16383) return BarClipboardError::OutOfRange;
      note[0] = start / 128;
      note[1] = start % 128;
      candidate.raw[candidate.count++] = note;
    }
    preview = candidate;
    return BarClipboardError::Ok;
  }

  bool valid() const { return valid_; }
  uint8_t count() const { return count_; }
  void clear() { valid_ = false; count_ = 0; }

 private:
  static uint32_t fingerprint(const Snapshot& snapshot) {
    uint32_t hash = 2166136261u;
    hash = (hash ^ snapshot.count) * 16777619u;
    for (unsigned i = 0; i < snapshot.count && i < 128; ++i)
      for (uint8_t value : snapshot.raw[i]) hash = (hash ^ value) * 16777619u;
    return hash;
  }
  std::array<std::array<uint8_t, 8>, 127> rows_{};
  uint32_t usbGeneration_{}, revision_{}, fingerprint_{};
  int32_t origin_{};
  uint16_t steps_{};
  uint8_t count_{}, project_{}, part_{}, slot_{}, mode_{};
  bool valid_{};
};
// A preview owns one local copy, allocated by the UI only while needed.
// Undo discards that copy. The device snapshot remains unchanged throughout.
class BarPastePreview {
 public:
  BarClipboardError begin(const BarClipboard& clipboard, const Snapshot& base,
                          uint16_t targetBar, int32_t origin, bool originKnown) {
    Snapshot candidate{};
    const auto result = clipboard.previewPaste(base, targetBar, origin, originKnown, candidate);
    if (result == BarClipboardError::Ok) {
      draft_ = candidate;
      active_ = true;
      redoAvailable_ = false;
    }
    return result;
  }
  void adopt(const Snapshot& candidate) {
    draft_ = candidate;
    active_ = true;
    redoAvailable_ = false;
  }
  const Snapshot* get() const { return active_ ? &draft_ : nullptr; }
  bool undo() {
    if (!active_) return false;
    active_ = false;
    redoAvailable_ = true;
    return true;
  }
  bool redo() {
    if (active_ || !redoAvailable_) return false;
    active_ = true;
    redoAvailable_ = false;
    return true;
  }
 private:
  Snapshot draft_{};
  bool active_{}, redoAvailable_{};
};
}  // namespace seqtrak
