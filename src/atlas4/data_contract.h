#pragma once

#include <cstddef>
#include <cstdint>

// Proposed normalized views, NOT an upstream file format or a release gate.
// Backing arrays are trusted, immutable and owned by the adapter. The offline
// importer must check their byte extents before constructing these views.
namespace Atlas4 {

constexpr uint16_t DraftRevision = 1;  // Internal view revision only.
constexpr size_t kMaxEntries = 64;
constexpr size_t kMaxEvents = 128;
constexpr unsigned kMaxSteps = 128;

enum class Part : uint8_t { A, B, DX, Drums };
enum class Tone : uint8_t {
  None, Kick, Snare, Clap, Hat1, Hat2, MidTom, Rim, HighTom, Cymbal
};
enum class Status : uint8_t {
  Ok, Missing, Version, Capacity, ReservedId, DuplicateId, UnknownId,
  Target, Range, Collision
};

struct Event {
  Part part;
  Tone tone;
  uint16_t step, length;
  int16_t note;  // -1 only for drums
  uint8_t velocity;
  int8_t offset;
  bool accent;
};

struct Entry {
  uint16_t id;
  uint16_t steps;
  const Event* events;
  size_t count;
};

struct Catalog {
  uint16_t revision;
  const Entry* entries;
  size_t count;
};

// Only a control-thread consumer may request a view. No provider has access
// to Scene, transport, MIDI, Undo or a writable project.
using Provider = Catalog (*)() noexcept;

constexpr int drumVoice(Tone tone) noexcept {
  switch (tone) {
    case Tone::Kick: return 0;
    case Tone::Snare: return 1;
    case Tone::Hat1: return 2;
    case Tone::Hat2: return 3;
    case Tone::MidTom: return 4;
    case Tone::HighTom:
    case Tone::Cymbal: return 5;
    case Tone::Rim: return 6;
    case Tone::Clap: return 7;
    default: return -1;
  }
}

inline Status validate(const Event& event, unsigned steps) noexcept {
  if (!steps || steps > kMaxSteps || !event.length ||
      unsigned(event.step) + event.length > steps ||
      !event.velocity || event.velocity > 127 ||
      event.offset < -23 || event.offset > 23)
    return Status::Range;
  switch (event.part) {
    case Part::A:
    case Part::B:
    case Part::DX:
      if (event.tone != Tone::None) return Status::Target;
      return event.note >= 0 && event.note <= 127 ? Status::Ok : Status::Range;
    case Part::Drums:
      if (drumVoice(event.tone) < 0) return Status::Target;
      return event.note == -1 && event.length == 1 ? Status::Ok : Status::Range;
    default: return Status::Target;
  }
}

inline Status validate(const Entry& item) noexcept {
  // Provisional separate identity domain. Never narrow to a legacy uint8_t.
  if (item.id < 0x4000 || item.id > 0x4fff) return Status::ReservedId;
  if (!item.events || !item.count) return Status::Missing;
  if (item.count > kMaxEvents) return Status::Capacity;
  for (size_t i = 0; i < item.count; ++i) {
    const auto& event = item.events[i];
    const auto status = validate(event, item.steps);
    if (status != Status::Ok) return status;
    for (size_t j = 0; j < i; ++j) {
      const auto& other = item.events[j];
      if (other.part != event.part || other.step != event.step) continue;
      if (event.part == Part::Drums ? drumVoice(other.tone) == drumVoice(event.tone)
                                    : other.note == event.note)
        return Status::Collision;
    }
  }
  return Status::Ok;
}

// Validate the whole catalog, including entries after a match, before
// publishing the output pointer. This deliberately has no fallback path.
inline Status lookup(Catalog catalog, uint16_t id, const Entry*& result) noexcept {
  if (catalog.revision != DraftRevision) return Status::Version;
  if (!catalog.entries || !catalog.count) return Status::Missing;
  if (catalog.count > kMaxEntries) return Status::Capacity;
  const Entry* match = nullptr;
  for (size_t i = 0; i < catalog.count; ++i) {
    const auto& item = catalog.entries[i];
    const auto status = validate(item);
    if (status != Status::Ok) return status;
    for (size_t j = 0; j < i; ++j)
      if (catalog.entries[j].id == item.id) return Status::DuplicateId;
    if (item.id == id) match = &item;
  }
  if (!match) return Status::UnknownId;
  result = match;
  return Status::Ok;
}

}  // namespace Atlas4
