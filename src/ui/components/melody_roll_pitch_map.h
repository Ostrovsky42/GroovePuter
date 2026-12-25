#pragma once
#ifndef GROOVEPUTER_MELODY_ROLL_PITCH_MAP_H
#define GROOVEPUTER_MELODY_ROLL_PITCH_MAP_H

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include "melody_roll_geometry.h"

namespace MelodyRollPitchMap {
struct Result {
  MelodyRollGeometry::PitchMap map{};
  int firstStep{};
  int32_t cycle{};
  bool folded{};
};

// Persistent pitch window of either Roll. It is fitted when the visible
// bar window or zoom changes (and after invalidate()), then stays still while
// the cursor moves. `lowPitch` is the MIDI pitch of the lowest row, so the view
// survives a change of the scale-folded row list. `scroll` is a pending manual
// Alt+Up/Down step (rows), applied and cleared by the next build().
constexpr int kDraftTarget = -2;

struct View {
  bool valid{};
  uint8_t rows{};
  int firstStep{-1};
  int zoomBars{};
  int lowPitch{};
  // Last pinned target: the focus index (or kDraftTarget for an insert draft)
  // and its pitch. A pin moves the view only when this pair changes.
  int targetId{};
  int targetPitch{};
  int scroll{};
  void invalidate() { valid = false; scroll = 0; }
};

// noteAt(i) returns the *displayed* projection {start, length, pitch}, in
// 1/16 Yamaha ticks. The caller applies origin and draft substitutions.
// scaleMask is null for chromatic or points to 128 scale membership flags.
// anchor is the focused note or the insert draft pitch; it is kept on screen
// when pinAnchor is set (an empty cell passes false and never moves the view).
// targetId identifies the pinned note (focus index or kDraftTarget). The view
// moves for a pin only when (targetId, anchor) differs from the last pin, and
// then only if the target is off screen. Manual scroll is never undone here.
// No pointers are retained.
template <int Rows = MelodyRollGeometry::kRows, typename NoteAt>
Result build(unsigned count, int steps, int zoomBars, int activeStep,
             int focusStep, int anchor, bool pinAnchor, int targetId, View& view,
             const bool* scaleMask, NoteAt noteAt) {
  using namespace MelodyRollGeometry;
  static_assert(Rows >= 5 && Rows <= MelodyRollGeometry::kRows);
  constexpr int kMargin = 2;
  Result out{};
  steps = std::clamp(steps, 1, 128);
  if (zoomBars != 1 && zoomBars != 2 && zoomBars != 4) zoomBars = 1;
  activeStep = std::clamp(activeStep, 0, steps - 1);
  focusStep = std::clamp(focusStep, 0, steps - 1);
  anchor = std::clamp(anchor, 0, 127);
  count = std::min(count, 128u);
  const int windowSteps = kStepsPerBar * zoomBars;
  out.firstStep = (activeStep / windowSteps) * windowSteps;
  out.cycle = steps * kTickUnitsPerStep;
  const int32_t start = out.firstStep * kTickUnitsPerStep;
  const int32_t endWindow = start + windowSteps * kTickUnitsPerStep;
  bool included[128]{};
  bool visible[128]{};
  if (scaleMask) for (int p=0; p<128; ++p) included[p] = scaleMask[p];
  if (scaleMask) included[anchor] = true;
  for (unsigned i=0; i<count; ++i) {
    const auto note = noteAt(i);
    const int pitch = int(note.pitch);
    if (pitch < 0 || pitch > 127) continue;
    // Preserve RemoteFocus::stepFor semantics for pickup and out-of-range onsets.
    const int onsetStep = note.start < 0 ? steps - 1 :
        std::min(steps - 1, int(note.start / kTickUnitsPerStep));
    if (scaleMask && onsetStep == focusStep) included[pitch] = true;
    for (int offset : {0, int(out.cycle), -int(out.cycle)}) {
      const int64_t begin = int64_t(note.start) + offset;
      const int64_t end = std::min<int64_t>(begin + note.length, out.cycle);
      if (end > start && begin < endWindow && end > 0 && begin < out.cycle) {
        visible[pitch] = true;
        if (scaleMask) included[pitch] = true;
        break;
      }
    }
  }
  unsigned includedCount = 0;
  if (scaleMask) for (bool value : included) includedCount += value;
  out.folded = scaleMask && includedCount >= Rows;
  const bool* mask = out.folded ? included : nullptr;

  // Same list PitchMap::make builds: the rows the view can scroll through.
  uint8_t available[128];
  int n = 0;
  for (int p=0; p<128; ++p)
    if (!mask || mask[p] || p == anchor) available[n++] = uint8_t(p);
  if (n < Rows) { n = 128; for (int p=0; p<128; ++p) available[p] = uint8_t(p); }
  auto indexOf = [&](int p) { int i=0; while (i+1<n && available[i]<p) ++i; return i; };
  const int maxFirst = n - Rows;
  const int aIdx = indexOf(anchor);
  bool present[128]{};
  int visibleCount = 0;
  int lo = n, hi = -1;
  for (int i=0; i<n; ++i) if (visible[available[i]]) {
    present[i] = true; ++visibleCount; lo = std::min(lo, i); hi = std::max(hi, i);
  }
  const bool pin = pinAnchor;

  int first = view.valid ? indexOf(view.lowPitch) : aIdx - Rows / 2;
  const bool sameWindow = view.valid && view.rows == Rows && view.firstStep == out.firstStep && view.zoomBars == zoomBars;
  if (!sameWindow && (visibleCount > 0 || pin)) {
    // Fit to what sounds in the visible window; the pinned note must fit too.
    if (pin) { lo = std::min(lo, aIdx); hi = std::max(hi, aIdx); }
    if (hi - lo + 1 <= Rows) {
      first = (lo + hi) / 2 - Rows / 2;
    } else {
      int tMin = pin ? std::max(0, aIdx - (Rows - 1)) : 0;
      int tMax = pin ? std::min(aIdx, maxFirst) : maxFirst;
      int prefix[129]{};
      for (int i=0; i<n; ++i) prefix[i+1] = prefix[i] + (present[i] ? 1 : 0);
      const int mid2 = lo + hi;  // twice the span centre
      int best = -1, bestCount = -1, bestDistance = 0;
      for (int t = tMin; t <= tMax; ++t) {
        const int c = prefix[t + Rows] - prefix[t];
        const int distance = std::abs(2 * t + Rows - 1 - mid2);
        if (c > bestCount || (c == bestCount && distance < bestDistance)) {
          best = t; bestCount = c; bestDistance = distance;
        }
      }
      first = best;
    }
  } else if (sameWindow && pin && n >= Rows) {
    // Same window: a new target moves the view only when it is off screen,
    // by the minimum, leaving kMargin rows. A note already on screen never moves it.
    const bool changed = targetId != view.targetId || anchor != view.targetPitch;
    if (changed) {
      if (aIdx < first) first = aIdx - kMargin;
      else if (aIdx > first + Rows - 1) first = aIdx - (Rows - 1 - kMargin);
    }
  }
  if (pin) {
    view.targetId = targetId;
    view.targetPitch = anchor;
  }
  if (view.scroll) {
    first += view.scroll;
    view.scroll = 0;
  }
  first = std::clamp(first, 0, std::max(0, maxFirst));

  out.map.first = first;
  out.map.total = n;
  for (int r=0; r<Rows; ++r) out.map.pitch[r] = available[first + Rows - 1 - r];
  // Pitches are MIDI bytes 0..127. Unused rows must never match a sustained C-1.
  for (int r=Rows; r<MelodyRollGeometry::kRows; ++r) out.map.pitch[r] = 255;
  view.rows = Rows;
  view.valid = true;
  view.firstStep = out.firstStep;
  view.zoomBars = zoomBars;
  view.lowPitch = available[first];
  return out;
}
}

#endif  // GROOVEPUTER_MELODY_ROLL_PITCH_MAP_H
