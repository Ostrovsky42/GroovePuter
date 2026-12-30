#pragma once
#include <algorithm>
#include <cstdint>
#include "src/phrase/runtime_synth_events.h"
#include "src/midi/seqtrak/session.h"
#include "components/melody_roll_geometry.h"

namespace PhraseNotesView {
// A unit is 1/16 of a Yamaha tick. Signed starts allow a pickup before zero.
constexpr int32_t bar = 1920 * 16;
constexpr int32_t cell = 120 * 16;
struct Note {
  int32_t start, length;
  uint8_t pitch, velocity;
};
inline Note event(const PhraseRuntime::RuntimeSynthEventBuffer& s, unsigned index) {
  const auto& e = s.events[index];
  return {e.startTick * 80, e.durationSubticks * 5, e.note, e.velocity};
}
inline Note event(const seqtrak::Snapshot& s, unsigned index, int origin) {
  const auto& d = s.raw[index];
  return {(d[0] * 128 + d[1] - origin) * 16, (d[6] * 128 + d[7]) * 16, d[3], d[4]};
}
inline int x(int32_t position, int32_t from, int left, int width) {
  return MelodyRollGeometry::project(position, from, bar, left, width, true);
}
template <class Index, class Before>
inline void order(Index* rows, unsigned count, Before before) {
  for (unsigned i = 0; i < count; ++i) {
    unsigned j = i;
    while (j && before(i, rows[j - 1])) {
      rows[j] = rows[j - 1];
      --j;
    }
    rows[j] = static_cast<Index>(i);
  }
}
inline uint16_t scroll(uint16_t top, uint16_t selected, unsigned count) {
  if (count <= 5) return 0;
  if (selected < top) return selected;
  return selected >= top + 5 ? selected - 4 : top;
}

struct RemoteFocus {
  uint8_t rows[128]{};
  uint16_t top{};
  int index{-1}, step{};
  bool explicitChoice{};
  // A missing pitch at a linked position is not permission to edit a different sustain.
  bool unmatchedLink{};
  int origin{};
  int stepFor(const seqtrak::Snapshot& s, unsigned i) const {
    const auto start = event(s, i, origin).start;
    return start < 0 ? s.steps - 1 : std::min<int>(s.steps - 1, start / cell);
  }
  void load(const seqtrak::Snapshot& s, int offset) {
    unmatchedLink = false;
    origin = offset;
    order(rows, s.count, [&](unsigned a, unsigned b) {
      const auto l = event(s, a, origin), r = event(s, b, origin);
      return l.start != r.start ? l.start < r.start : l.pitch < r.pitch;
    });
    top = 0;
    index = s.count ? rows[0] : -1;
    step = s.count ? stepFor(s, index) : 0;
    explicitChoice = false;
  }
  int row(const seqtrak::Snapshot& s) const {
    for (int i = 0; i < s.count; ++i)
      if (index == rows[i]) return i;
    return 0;
  }
  void selectRow(const seqtrak::Snapshot& s, int delta) {
    if (!s.count) return;
    unmatchedLink = false;
    index = rows[std::clamp(row(s) + delta, 0, int(s.count) - 1)];
    step = stepFor(s, index);
    explicitChoice = true;
  }
  int chord(const seqtrak::Snapshot& s, int& position, bool cycle = false) {
    // List order breaks ties by start then original index.
    uint8_t group[128]{};
    int n = 0;
    position = 0;
    for (int i = 0; i < s.count; ++i) {
      auto id = rows[i];
      if (event(s, id, origin).start >= int32_t(s.steps) * cell ||
          stepFor(s, id) != step) continue;
      int j = n++;
      while (j && s.raw[group[j - 1]][3] > s.raw[id][3]) {
        group[j] = group[j - 1];
        --j;
      }
      group[j] = id;
    }
    for (int i = 0; i < n; ++i)
      if (index == group[i]) position = i + 1;
    if (cycle && n) {
      unmatchedLink = false;
      index = group[position % n];
      position = position % n + 1;
      explicitChoice = true;
    }
    return n;
  }
  void move(const seqtrak::Snapshot& s, int delta) {
    select(s, std::clamp(step + delta, 0, int(s.steps) - 1));
  }
  // Interactive Roll moves only. move() keeps clamping for every other caller.
  // Plain Left/Right wrap around the whole pattern.
  void wrapStep(const seqtrak::Snapshot& s, int dir) {
    if (s.steps == 0) return;
    const int steps = int(s.steps);
    int next = std::clamp(step, 0, steps - 1) + (dir > 0 ? 1 : -1);
    if (next < 0) next = steps - 1;
    else if (next >= steps) next = 0;
    select(s, next);
  }
  // Ctrl+Left/Right move one bar. From the last bar Right goes to bar 1 at the
  // same position; from bar 1 Left goes to the last bar, clamped to its last step.
  // Anything else inside the pattern clamps exactly as move() does.
  void wrapBar(const seqtrak::Snapshot& s, int dir) {
    if (s.steps == 0) return;
    const int steps = int(s.steps);
    const int cur = std::clamp(step, 0, steps - 1);
    const int lastBar = ((steps - 1) / 16) * 16;
    int next;
    if (dir > 0) {
      if (cur + 16 < steps) next = cur + 16;
      else if (cur >= lastBar) next = cur % 16;
      else next = steps - 1;
    } else {
      next = cur - 16 >= 0 ? cur - 16 : std::min(lastBar + cur % 16, steps - 1);
    }
    select(s, next);
  }

 private:
  void select(const seqtrak::Snapshot& s, int next) {
    unmatchedLink = false;
    step = next;
    index = -1;
    int position = 0;
    chord(s, position, true);
    explicitChoice = false;
  }
};
}  // namespace PhraseNotesView
