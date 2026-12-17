#pragma once
#ifndef GROOVEPUTER_SHARED_MELODY_BAR_CLIPBOARD_H
#define GROOVEPUTER_SHARED_MELODY_BAR_CLIPBOARD_H

#include "melody_bar_clipboard.h"
#include "src/midi/seqtrak/bar_clipboard.h"
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
#include "src/midi/seqtrak/device_edit.h"
#endif
#include <algorithm>
#include <cstdint>
#include <memory>
#include <new>

// Heap-on-demand cross-screen 1-bar melody clipboard bridging Local SYNTH MELODY
// and SEQTRAK MELODY (as well as cross-part S1/S2/DX/SAMPLER bar paste).
// Keeps local UndoOwner completely isolated from SEQTRAK preview/write flows.
namespace SharedMelodyBarClipboard {

using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
using Event = PhraseRuntime::RuntimeSynthEvent;

enum class Origin : uint8_t { None = 0, LocalMelody = 1, SeqtrakMelody = 2 };

struct Storage {
  std::unique_ptr<Buffer> bar;
  uint32_t sequence{0};
  Origin origin{Origin::None};
};

inline Storage& storage() {
  static Storage instance;
  return instance;
}

inline bool hasBar() {
  const auto& st = storage();
  return st.origin != Origin::None && st.bar != nullptr;
}

inline const Buffer* buffer() {
  const auto& st = storage();
  return st.origin != Origin::None ? st.bar.get() : nullptr;
}

inline Origin origin() { return storage().origin; }
inline uint32_t sequence() { return storage().sequence; }

inline void clear() {
  auto& st = storage();
  st.bar.reset();
  st.origin = Origin::None;
}

inline bool storeFromLocal(const Buffer& oneBarSlice) {
  if (oneBarSlice.lengthTicks != PhraseRuntime::kTicksPerBar ||
      !RuntimePhraseEdit::validate(oneBarSlice)) {
    return false;
  }
  auto copy = std::unique_ptr<Buffer>(new (std::nothrow) Buffer(oneBarSlice));
  if (!copy) return false;
  auto& st = storage();
  st.bar = std::move(copy);
  st.origin = Origin::LocalMelody;
  ++st.sequence;
  return true;
}

inline seqtrak::BarClipboardError storeFromSeqtrak(const seqtrak::Snapshot& source,
                                                   uint16_t bar,
                                                   int32_t originTicks,
                                                   bool originKnown) {
  using seqtrak::BarClipboardError;
  if (!originKnown || originTicks < 0 || originTicks >= 120) {
    return BarClipboardError::InvalidOrigin;
  }
  if (source.isDrum() || source.localPart > 3 ||
      source.globalPart != 7 + source.localPart ||
      source.steps < 1 || source.steps > 128 || source.count > 127) {
    return BarClipboardError::InvalidPattern;
  }
  if (uint32_t(bar + 1) * 16 > source.steps) {
    return BarClipboardError::IncompleteBar;
  }

  auto out = std::unique_ptr<Buffer>(new (std::nothrow) Buffer{});
  if (!out) return BarClipboardError::InvalidPattern;
  out->count = 0;
  out->lengthTicks = PhraseRuntime::kTicksPerBar;

  constexpr int32_t kYamahaBarTicks = 1920;
  constexpr uint32_t kLocalBarSubticks =
      uint32_t(PhraseRuntime::kTicksPerBar) * PhraseRuntime::kSubticksPerTick;
  const int32_t begin = int32_t(bar) * kYamahaBarTicks;
  const int32_t end = begin + kYamahaBarTicks;

  for (unsigned i = 0; i < source.count; ++i) {
    const auto& note = source.raw[i];
    for (uint8_t b : note) {
      if (b > 127) return BarClipboardError::InvalidPattern;
    }
    const int32_t start = int32_t(note[0]) * 128 + note[1] - originTicks;
    const int32_t gate = int32_t(note[6]) * 128 + note[7];
    if (note[2] != 0 || note[4] == 0 || gate < 1 || start < 0 ||
        start >= int32_t(source.steps) * 120 ||
        start + gate > int32_t(source.steps) * 120) {
      return BarClipboardError::InvalidPattern;
    }
    if (start < end && start + gate > begin) {
      if (start < begin || start + gate > end) {
        return BarClipboardError::CrossingBoundary;
      }
      if (out->count >= PhraseRuntime::kMaxSynthEvents) {
        return BarClipboardError::TooManyNotes;
      }
      const int32_t rel = start - begin;  // 0..1919
      // 1 local tick = 5 Yamaha ticks; 1 Yamaha tick = 16/5 local subticks.
      const uint16_t localStart = static_cast<uint16_t>(
          std::min<int32_t>(int32_t(PhraseRuntime::kTicksPerBar) - 1, (rel + 2) / 5));
      const uint32_t startSub = uint32_t(localStart) * PhraseRuntime::kSubticksPerTick;
      const uint32_t maxDurSub = kLocalBarSubticks - startSub;
      const uint32_t scaledDur = static_cast<uint32_t>((gate * 16 + 2) / 5);
      const uint16_t localDur = static_cast<uint16_t>(
          std::clamp<uint32_t>(scaledDur, 1u, maxDurSub));

      Event& ev = out->events[out->count++];
      ev = Event{};
      ev.startTick = localStart;
      ev.durationSubticks = localDur;
      ev.note = note[3];
      ev.velocity = note[4];
      ev.probability = 100;
    }
  }

  // Insertion sort by startTick so MelodyBarClipboard::preparePaste receives
  // canonical chronological order.
  for (unsigned i = 1; i < out->count; ++i) {
    Event cur = out->events[i];
    unsigned j = i;
    while (j > 0 && out->events[j - 1].startTick > cur.startTick) {
      out->events[j] = out->events[j - 1];
      --j;
    }
    out->events[j] = cur;
  }

  if (!RuntimePhraseEdit::validate(*out)) {
    return BarClipboardError::InvalidPattern;
  }

  auto& st = storage();
  st.bar = std::move(out);
  st.origin = Origin::SeqtrakMelody;
  ++st.sequence;
  return BarClipboardError::Ok;
}

#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
inline seqtrak::BarClipboardError previewPasteToSeqtrak(
    const seqtrak::Snapshot& base,
    uint16_t targetBar,
    int32_t originTicks,
    bool originKnown,
    seqtrak::Snapshot& outPreview) {
  using namespace seqtrak;
  const Buffer* clip = buffer();
  if (!clip) return BarClipboardError::EmptyClipboard;
  if (!originKnown || originTicks < 0 || originTicks >= 120) {
    return BarClipboardError::InvalidOrigin;
  }
  if (base.isDrum() || base.localPart > 3 ||
      base.globalPart != 7 + base.localPart ||
      base.steps < 1 || base.steps > 128 || base.count > 127) {
    return BarClipboardError::InvalidPattern;
  }
  if (uint32_t(targetBar + 1) * 16 > base.steps) {
    return BarClipboardError::IncompleteBar;
  }
  if (base.count + clip->count > 127) {
    return BarClipboardError::TooManyNotes;
  }

  const int32_t begin = int32_t(targetBar) * 1920;
  const int32_t end = begin + 1920;
  for (unsigned i = 0; i < base.count; ++i) {
    const auto& note = base.raw[i];
    for (uint8_t b : note) {
      if (b > 127) return BarClipboardError::InvalidPattern;
    }
    const int32_t start = int32_t(note[0]) * 128 + note[1] - originTicks;
    const int32_t gate = int32_t(note[6]) * 128 + note[7];
    if (start < end && start + gate > begin) {
      return BarClipboardError::DestinationOccupied;
    }
  }

  // Built in the caller's (heap) snapshot: the UI task stack is small.
  Snapshot& candidate = outPreview;
  candidate = base;
  for (unsigned i = 0; i < clip->count; ++i) {
    const Event& ev = clip->events[i];
    if (ev.startTick >= PhraseRuntime::kTicksPerBar || ev.durationSubticks == 0 ||
        ev.note > 127 || ev.velocity == 0 || ev.velocity > 127) {
      return BarClipboardError::InvalidPattern;
    }
    // Deduplicate identical (startTick, note) unison duplicates, if any.
    bool duplicateOnsetSamePitch = false;
    uint32_t audibleEndSub =
        uint32_t(ev.startTick) * PhraseRuntime::kSubticksPerTick + ev.durationSubticks;
    const uint32_t maxBarSub =
        uint32_t(PhraseRuntime::kTicksPerBar) * PhraseRuntime::kSubticksPerTick;
    if (audibleEndSub > maxBarSub) audibleEndSub = maxBarSub;

    // Trim overlapping tail against a later re-attack of the same MIDI pitch
    // in this bar so Yamaha safeGeometryDetailed never rejects legato repeats.
    for (unsigned j = 0; j < clip->count; ++j) {
      if (j == i || clip->events[j].note != ev.note) continue;
      if (clip->events[j].startTick == ev.startTick && j < i) {
        duplicateOnsetSamePitch = true;
        break;
      }
      if (clip->events[j].startTick > ev.startTick) {
        const uint32_t nextSub =
            uint32_t(clip->events[j].startTick) * PhraseRuntime::kSubticksPerTick;
        if (nextSub < audibleEndSub) audibleEndSub = nextSub;
      }
    }
    if (duplicateOnsetSamePitch) continue;

    const uint32_t startSub = uint32_t(ev.startTick) * PhraseRuntime::kSubticksPerTick;
    const uint32_t durSub = audibleEndSub > startSub ? (audibleEndSub - startSub) : 1u;
    const int32_t relStart = int32_t(ev.startTick) * 5;  // 0..1915
    int32_t maxYamahaGate = 1920 - relStart;
    for (unsigned j = 0; j < clip->count; ++j) {
      if (j != i && clip->events[j].note == ev.note &&
          clip->events[j].startTick > ev.startTick) {
        const int32_t nextRel = int32_t(clip->events[j].startTick) * 5;
        if (nextRel - relStart < maxYamahaGate) maxYamahaGate = nextRel - relStart;
      }
    }
    if (maxYamahaGate < 1) return BarClipboardError::InvalidPattern;
    const int32_t gate = std::clamp<int32_t>(
        (int32_t(durSub) * 5 + 8) / 16, 1, maxYamahaGate);
    const int32_t absPos = begin + relStart;
    const int32_t rawStart = absPos + originTicks;
    if (rawStart < 0 || rawStart > 16383) return BarClipboardError::OutOfRange;

    InsertDefaults insert{};
    insert.pitch = ev.note;
    insert.velocity = ev.velocity;
    insert.releaseVelocity = 64;
    insert.gate = static_cast<uint16_t>(gate);
    insert.timeOffset = static_cast<uint8_t>(absPos % 120);
    const int step = absPos / 120 + 1;

    std::array<uint8_t, 8> row{};
    const PreviewError pe = DeviceEdit::previewDetailed(
        candidate, candidate.count, DeviceField::Add, step, row, originTicks, insert);
    if (pe != PreviewError::Ok) {
      return pe == PreviewError::MaxNotes ? BarClipboardError::TooManyNotes
          : (pe == PreviewError::OutOfBounds || pe == PreviewError::EndOfCycle ||
             pe == PreviewError::ValueRange)
              ? BarClipboardError::OutOfRange
              : BarClipboardError::InvalidPattern;
    }
    candidate.raw[candidate.count++] = row;
  }

  return BarClipboardError::Ok;
}
#endif

}  // namespace SharedMelodyBarClipboard

#endif  // GROOVEPUTER_SHARED_MELODY_BAR_CLIPBOARD_H
