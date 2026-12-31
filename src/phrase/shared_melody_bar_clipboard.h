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
using MelodyBarClipboard::PasteStats;

enum class Origin : uint8_t { None = 0, LocalMelody = 1, SeqtrakMelody = 2 };
// The latest synth copy owns Ctrl+V across pages. Steps and range data live
// in their editors. Changing owner also invalidates the native Yamaha cache.
enum class Kind : uint8_t { Bar, Melody, Steps, Pattern, Range, Empty };

struct Storage {
  std::unique_ptr<Buffer> bar;
  uint32_t sequence{0};
  Origin origin{Origin::None};
  Kind kind{Kind::Empty};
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
inline Kind kind() { return storage().kind; }
inline bool holdsMelody() { return hasBar() && storage().kind == Kind::Melody; }
inline uint32_t sequence() { return storage().sequence; }

inline bool holdsSteps() { return kind() == Kind::Steps || kind() == Kind::Pattern; }

inline void clear(Kind next = Kind::Empty) {
  auto& st = storage();
  st.bar.reset();
  st.origin = Origin::None;
  st.kind = next;
  ++st.sequence;
}

inline bool takeLocalBar(std::unique_ptr<Buffer> copy) {
  if (!copy || copy->lengthTicks != PhraseRuntime::kTicksPerBar ||
      !RuntimePhraseEdit::validate(*copy)) {
    clear();
    return false;
  }
  auto& st = storage();
  st.bar = std::move(copy);
  st.origin = Origin::LocalMelody;
  st.kind = Kind::Bar;
  ++st.sequence;
  return true;
}

inline bool storeFromLocal(const Buffer& oneBarSlice) {
  return takeLocalBar(std::unique_ptr<Buffer>(new (std::nothrow) Buffer(oneBarSlice)));
}

// Whole melody from the local page (Ctrl+Fn+C). Keeps the source length.
inline bool storeMelodyFromLocal(const Buffer& phrase) {
  auto stored = std::unique_ptr<Buffer>(new (std::nothrow) Buffer{});
  if (!stored) {
    clear();
    return false;
  }
  if (MelodyBarClipboard::copyWhole(phrase, *stored) != MelodyBarClipboard::Result::Ready) {
    return false;
  }
  auto& st = storage();
  st.bar = std::move(stored);
  st.origin = Origin::LocalMelody;
  st.kind = Kind::Melody;
  ++st.sequence;
  return true;
}

// Local tick (24 per 1/16 cell) <-> Yamaha tick (120 per 1/16 cell): 1 local tick
// is 5 Yamaha ticks. Shared by the bar and the melody conversions below.
inline uint16_t yamahaToLocalTick(int32_t relative, uint16_t exclusiveEnd) {
  return static_cast<uint16_t>(
      std::min<int32_t>(int32_t(exclusiveEnd) - 1, (relative + 2) / 5));
}
inline int32_t localTickToYamaha(uint16_t localTick) { return int32_t(localTick) * 5; }
// Gate ticks (Yamaha) -> sub-ticks (local), and back, as the bar paste always did.
inline uint32_t yamahaGateToSubticks(int32_t gate) {
  return static_cast<uint32_t>((gate * 16 + 2) / 5);
}
inline int32_t subticksToYamahaGate(uint32_t durationSubticks) {
  return (int32_t(durationSubticks) * 5 + 8) / 16;
}

// One SEQTRAK note (relative start already origin-corrected) as a local event.
// The duration is clamped to the loop end (loopTicks). Returns false for
// a note the local grid cannot hold.
inline bool localEventFromSeqtrak(const std::array<uint8_t, 8>& note, int32_t start,
                                  int32_t gate, uint16_t loopTicks, Event& out) {
  const uint16_t localStart = yamahaToLocalTick(start, loopTicks);
  const uint32_t startSub = uint32_t(localStart) * PhraseRuntime::kSubticksPerTick;
  const uint32_t maxDurSub = uint32_t(loopTicks) * PhraseRuntime::kSubticksPerTick - startSub;
  const uint32_t scaled = yamahaGateToSubticks(gate);
  out = Event{};
  out.startTick = localStart;
  out.durationSubticks = static_cast<uint16_t>(std::clamp<uint32_t>(scaled, 1u, maxDurSub));
  out.note = note[3];
  out.velocity = note[4];
  out.probability = 100;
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
  if (!out) {
    clear();
    return BarClipboardError::NoMemory;
  }
  out->count = 0;
  out->lengthTicks = PhraseRuntime::kTicksPerBar;

  constexpr int32_t kYamahaBarTicks = 1920;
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
      localEventFromSeqtrak(note, rel, gate, PhraseRuntime::kTicksPerBar,
                            out->events[out->count++]);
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
  st.kind = Kind::Bar;
  ++st.sequence;
  return BarClipboardError::Ok;
}

// Whole pattern from SEQTRAK (Ctrl+Fn+C). The local length is steps * 24 ticks; only
// the four lengths the local phrase accepts (1, 2, 4, 8 bars) can be copied.
// A whole melody is 1, 2, 4 or 8 bars (the four lengths the local phrase accepts).
inline bool isMelodyBarCount(unsigned steps) {
  return steps == 16 || steps == 32 || steps == 64 || steps == 128;
}

inline seqtrak::BarClipboardError storeMelodyFromSeqtrak(const seqtrak::Snapshot& source,
                                                         int32_t originTicks,
                                                         bool originKnown) {
  using seqtrak::BarClipboardError;
  if (!originKnown || originTicks < 0 || originTicks >= 120) {
    return BarClipboardError::InvalidOrigin;
  }
  if (source.isDrum() || source.localPart > 3 ||
      source.globalPart != 7 + source.localPart || source.count > 127) {
    return BarClipboardError::InvalidPattern;
  }
  if (!isMelodyBarCount(source.steps)) return BarClipboardError::MelodyLength;
  if (source.count == 0) return BarClipboardError::EmptyClipboard;
  const uint16_t loopTicks = static_cast<uint16_t>(source.steps * 24);

  auto out = std::unique_ptr<Buffer>(new (std::nothrow) Buffer{});
  if (!out) {
    clear();
    return BarClipboardError::NoMemory;
  }
  out->count = 0;
  out->lengthTicks = loopTicks;
  for (unsigned i = 0; i < source.count; ++i) {
    const auto& note = source.raw[i];
    for (uint8_t b : note) {
      if (b > 127) return BarClipboardError::InvalidPattern;
    }
    const int32_t start = int32_t(note[0]) * 128 + note[1] - originTicks;
    const int32_t gate = int32_t(note[6]) * 128 + note[7];
    if (note[2] != 0 || note[4] == 0 || gate < 1 || start < 0 ||
        start >= int32_t(source.steps) * 120 || start + gate > int32_t(source.steps) * 120) {
      return BarClipboardError::InvalidPattern;
    }
    localEventFromSeqtrak(note, start, gate, loopTicks, out->events[out->count++]);
  }
  for (unsigned i = 1; i < out->count; ++i) {
    Event cur = out->events[i];
    unsigned j = i;
    while (j > 0 && out->events[j - 1].startTick > cur.startTick) {
      out->events[j] = out->events[j - 1];
      --j;
    }
    out->events[j] = cur;
  }
  if (!RuntimePhraseEdit::validate(*out)) return BarClipboardError::InvalidPattern;

  auto& st = storage();
  st.bar = std::move(out);
  st.origin = Origin::SeqtrakMelody;
  st.kind = Kind::Melody;
  ++st.sequence;
  return BarClipboardError::Ok;
}

#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
// Appends local events to `candidate` as Yamaha rows. `begin` is the Yamaha tick of
// the loop start and `loopTicks` its local length. Shared by the bar paste and the
// whole-melody paste, so the timing and gate rules stay identical.
inline seqtrak::BarClipboardError appendLocalEventsToSeqtrak(
    seqtrak::Snapshot& candidate, const Buffer& clip, int32_t begin, uint16_t loopTicks,
    int32_t originTicks, const MelodyBarClipboard::Region& region, PasteStats& stats) {
  using namespace seqtrak;
  for (unsigned i = 0; i < clip.count; ++i) {
    const Event& ev = clip.events[i];
    if (ev.startTick >= loopTicks || ev.durationSubticks == 0 ||
        ev.note > 127 || ev.velocity == 0 || ev.velocity > 127) {
      return BarClipboardError::InvalidPattern;
    }
    // Deduplicate identical (startTick, note) unison duplicates, if any.
    bool duplicateOnsetSamePitch = false;

    // A re-attack of the same MIDI pitch at the same onset is a duplicate.
    for (unsigned j = 0; j < i; ++j) {
      if (clip.events[j].note == ev.note && clip.events[j].startTick == ev.startTick) {
        duplicateOnsetSamePitch = true;
        break;
      }
    }
    if (duplicateOnsetSamePitch) {
      ++stats.dropped;
      continue;
    }

    // Wanted gate from the note's own length. The loop end and a later same-pitch
    // re-attack only clamp it (maxYamahaGate): one comparison, so SHORTENED counts a
    // note once even when it is both cut and trimmed.
    const uint32_t durSub = ev.durationSubticks;
    const int32_t relStart = localTickToYamaha(ev.startTick);
    int32_t maxYamahaGate = int32_t(loopTicks) * 5 - relStart;
    for (unsigned j = 0; j < clip.count; ++j) {
      if (j != i && clip.events[j].note == ev.note &&
          clip.events[j].startTick > ev.startTick) {
        const int32_t nextRel = localTickToYamaha(clip.events[j].startTick);
        if (nextRel - relStart < maxYamahaGate) maxYamahaGate = nextRel - relStart;
      }
    }
    // A note pasted into the replaced span ends at the span's end, as at the loop end.
    if (!region.whole) {
      const int32_t regionLimit = int32_t(region.length -
          MelodyBarClipboard::regionOffset(ev.startTick, region, loopTicks)) * 5;
      if (regionLimit < maxYamahaGate) maxYamahaGate = regionLimit;
    }
    if (maxYamahaGate < 1) return BarClipboardError::InvalidPattern;
    const int32_t wantedGate = subticksToYamahaGate(durSub);
    const int32_t gate = std::clamp<int32_t>(wantedGate, 1, maxYamahaGate);
    if (gate < wantedGate) ++stats.shortened;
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

// Write plan for a whole-melody replace on SEQTRAK, as indices. Order of the writes:
// the deletes (base order; they touch only span rows), then the Gate edits (one per kept
// note that sounds into the span: its gate is lowered in place, so it is never lost),
// then the adds (target order). Rows are found by content on the device before each edit.
struct WholePlan {
  static constexpr unsigned kMaxRows = 127;
  // One Gate edit per cut kept row: the gate falls by `delta` Yamaha ticks (1-tick steps).
  struct GateOp {
    uint8_t row;   // base index of the kept row
    uint16_t delta;
  };
  GateOp gates[kMaxRows];
  uint8_t gateCount{};
  uint8_t del[kMaxRows];  // base indices
  uint8_t delCount{};
  uint8_t add[kMaxRows];  // target indices
  uint8_t addCount{};
};

inline uint32_t gateOf(const std::array<uint8_t, 8>& row) {
  return uint32_t(row[6]) * 128u + row[7];
}

// The base row `b` as it reads after the first `opsDone` gate ops of `plan`.
inline std::array<uint8_t, 8> rowAfterGates(const seqtrak::Snapshot& base, uint8_t b,
                                            const WholePlan& plan, unsigned opsDone) {
  std::array<uint8_t, 8> row = base.raw[b];
  uint32_t gate = gateOf(row);
  for (unsigned j = 0; j < opsDone && j < plan.gateCount; ++j) {
    if (plan.gates[j].row == b) {
      gate -= plan.gates[j].delta;
    }
  }
  row[6] = static_cast<uint8_t>(gate / 128);
  row[7] = static_cast<uint8_t>(gate % 128);
  return row;
}

// Diffs base against target. A target row equal to a base row in everything but a
// shorter gate is a cut: one Gate edit on that base row, lowering it by the difference in
// 1-tick steps. Other base rows are deleted, other target rows
// added. Returns false only if the plan would overflow its arrays.
inline bool planWholeWrite(const seqtrak::Snapshot& base, const seqtrak::Snapshot& target,
                           WholePlan& plan) {
  if (base.count > WholePlan::kMaxRows || target.count > WholePlan::kMaxRows) return false;
  plan.gateCount = plan.delCount = plan.addCount = 0;
  bool baseUsed[WholePlan::kMaxRows]{};
  bool targetUsed[WholePlan::kMaxRows]{};
  for (unsigned b = 0; b < base.count; ++b) {
    for (unsigned t = 0; t < target.count; ++t) {
      if (!targetUsed[t] && target.raw[t] == base.raw[b]) {
        targetUsed[t] = baseUsed[b] = true;
        break;
      }
    }
  }
  for (unsigned t = 0; t < target.count; ++t) {
    if (targetUsed[t]) continue;
    const auto& tr = target.raw[t];
    for (unsigned b = 0; b < base.count; ++b) {
      const auto& br = base.raw[b];
      if (baseUsed[b] || br[0] != tr[0] || br[1] != tr[1] || br[3] != tr[3] ||
          br[4] != tr[4] || br[5] != tr[5] || gateOf(br) <= gateOf(tr)) continue;
      if (plan.gateCount >= WholePlan::kMaxRows) return false;
      const uint32_t diff = gateOf(br) - gateOf(tr);  // Yamaha ticks, 1 <= diff <= 16383
      plan.gates[plan.gateCount++] = {uint8_t(b), uint16_t(diff)};
      baseUsed[b] = targetUsed[t] = true;
      break;
    }
  }
  for (unsigned b = 0; b < base.count; ++b) {
    if (!baseUsed[b]) plan.del[plan.delCount++] = uint8_t(b);
  }
  for (unsigned t = 0; t < target.count; ++t) {
    if (!targetUsed[t]) plan.add[plan.addCount++] = uint8_t(t);
  }
  return true;
}

// Whole-melody preview on SEQTRAK. The candidate holds the rows that stay: base rows
// outside the replaced span, a kept note that runs into the span with its gate cut at
// the span start, and the pasted notes (cut at the span end). The write plan is the
// diff against the base (planWholeWrite). `wrapped` is caller-owned scratch.
inline seqtrak::BarClipboardError previewMelodyPasteToSeqtrak(
    const seqtrak::Snapshot& base, uint16_t cursorStep, int32_t originTicks,
    bool originKnown, Buffer& wrapped, seqtrak::Snapshot& outPreview, PasteStats& stats) {
  using namespace seqtrak;
  if (storage().kind != Kind::Melody) return BarClipboardError::EmptyClipboard;
  const Buffer* clip = buffer();
  if (!clip) return BarClipboardError::EmptyClipboard;
  if (!originKnown || originTicks < 0 || originTicks >= 120) {
    return BarClipboardError::InvalidOrigin;
  }
  if (base.isDrum() || base.localPart > 3 || base.globalPart != 7 + base.localPart ||
      base.count > 127) {
    return BarClipboardError::InvalidPattern;
  }
  if (!isMelodyBarCount(base.steps)) return BarClipboardError::MelodyLength;
  if (clip->count > 127) return BarClipboardError::TooManyNotes;
  const uint16_t loopTicks = static_cast<uint16_t>(base.steps * 24);
  const uint32_t cursorTick = (uint32_t(cursorStep) * 24u) % loopTicks;
  const auto region = MelodyBarClipboard::pasteRegion(cursorTick, clip->lengthTicks, loopTicks);
  if (MelodyBarClipboard::wrapInto(*clip, cursorTick, loopTicks, wrapped, stats,
                                   /*cutAtEnd=*/false) != MelodyBarClipboard::Result::Ready) {
    return BarClipboardError::InvalidPattern;
  }
  const int32_t loopY = int32_t(loopTicks) * 5;
  const int32_t regionStartY = int32_t(region.start) * 5;
  const int32_t regionLenY = int32_t(region.length) * 5;
  Snapshot& candidate = outPreview;
  candidate = base;
  candidate.count = 0;
  for (unsigned i = 0; i < base.count; ++i) {
    if (region.whole) break;  // the whole melody is replaced: no base row stays
    const auto row = base.raw[i];
    const int32_t pos = int32_t(row[0]) * 128 + row[1] - originTicks;
    if (pos < 0 || pos >= loopY) return BarClipboardError::OutOfRange;
    if (((pos - regionStartY + loopY) % loopY) < regionLenY) {
      continue;  // replaced by the paste

    }
    if (candidate.count >= 127) return BarClipboardError::TooManyNotes;
    // Yamaha ticks from this note to the span start, going forward round the loop.
    const int32_t toSpan = (regionStartY - pos + loopY) % loopY;
    if (toSpan > 0 && toSpan < int32_t(gateOf(row))) {
      // Cut at the span start, unless that still runs past the loop end (the device does not
      // hold a note across its loop end): then cut at the loop end, which is clear of the span.
      const int32_t toLoop = loopY - pos;
      const int32_t cutAt = pos + toSpan > loopY ? toLoop : toSpan;
      auto cut = row;
      cut[6] = static_cast<uint8_t>(cutAt / 128);
      cut[7] = static_cast<uint8_t>(cutAt % 128);
      candidate.raw[candidate.count++] = cut;
      ++stats.shortened;
      continue;
    }
    // A kept note past the loop end that the span does not touch: the device model does
    // not take a note across its own loop end next to new notes, so the paste is refused.
    if (pos + int32_t(gateOf(row)) > loopY) return BarClipboardError::GateCrossesLoop;
    candidate.raw[candidate.count++] = row;
  }
  return appendLocalEventsToSeqtrak(candidate, wrapped, 0, loopTicks, originTicks, region, stats);
}
#endif

#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
inline seqtrak::BarClipboardError previewPasteToSeqtrak(
    const seqtrak::Snapshot& base,
    uint16_t targetBar,
    int32_t originTicks,
    bool originKnown,
    seqtrak::Snapshot& outPreview) {
  using namespace seqtrak;
  if (storage().kind != Kind::Bar) return BarClipboardError::EmptyClipboard;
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
  PasteStats stats{};
  const BarClipboardError appended = appendLocalEventsToSeqtrak(
      candidate, *clip, begin, PhraseRuntime::kTicksPerBar, originTicks,
      MelodyBarClipboard::Region{0u, PhraseRuntime::kTicksPerBar, true}, stats);
  if (appended != BarClipboardError::Ok) return appended;
  return BarClipboardError::Ok;
}
#endif

}  // namespace SharedMelodyBarClipboard

#endif  // GROOVEPUTER_SHARED_MELODY_BAR_CLIPBOARD_H
