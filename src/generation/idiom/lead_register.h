#ifndef GROOVEPUTER_GENERATION_IDIOM_LEAD_REGISTER_H
#define GROOVEPUTER_GENERATION_IDIOM_LEAD_REGISTER_H

#include "../../../scenes.h"
#include <cstdlib>

namespace GenreIdiom::lead_register {

constexpr int high = 71;

struct Edges {
  int8_t first = -1;
  int8_t last = -1;
};

inline Edges edges(const SynthPattern& line) {
  Edges result;
  for (const auto& n : line.steps) {
    if (n.note < 0) continue;
    if (result.first < 0) result.first = n.note;
    result.last = n.note;
  }
  return result;
}

inline int internal(int pitch) {
  while (pitch > high) pitch -= 12;
  return pitch;
}

// The session remembers the octave chosen after the draw. A subsequent G
// compares like-for-like written material, without giving a register change
// credit for a new motif or moving the draw to a different rest.
enum Shift : uint8_t { None, Lower, Raise, LowerEnd, RaiseEnd };

inline int lastAttack(const SynthPattern& line) {
  int s = SynthPattern::kSteps - 1;
  while (s >= 0 && line.steps[s].note < 0) --s;
  while (s > 0 && line.steps[s].slide && line.steps[s - 1].note == line.steps[s].note) --s;
  return s;
}

inline int delta(uint8_t action) {
  return action == Lower || action == LowerEnd ? -12 :
         action == Raise || action == RaiseEnd ? 12 : 0;
}

// Count excessive jumps separately for what a MIDI receiver sees and
// what the device plays. Don't fix one edge by creating a bigger one.
inline int seam(int anchor, int before, int after) {
  if (anchor < 0) return 0;
  int cost = 0;
  for (int voice = 0; voice < 2; ++voice) {
    const int jump = std::abs(anchor - after);
    if (jump > 12 && jump > std::abs(anchor - before)) return 10000;
    if (jump > 12) cost += 128 + jump;
    anchor = internal(anchor);
    before = internal(before);
    after = internal(after);
  }
  return cost;
}

// Prefer moving the complete figure. A last attack may change octave on
// its own only to lead into the next bar, without breaking a tie or glide.
inline Shift fit(SynthPattern& line, int low, int previous = -1, int next = -1) {
  int bottom = 128, top = -1;
  for (const auto& n : line.steps) {
    if (n.note < 0) continue;
    if (n.note < bottom) bottom = n.note;
    if (n.note > top) top = n.note;
  }
  if (top < 0) return None;
  const auto ends = edges(line);
  auto score = [&](int shift) {
    return (top + shift > high ? 64 : 0) +
        seam(previous, ends.first, ends.first + shift) +
        seam(next, ends.last, ends.last + shift);
  };
  int best = score(0);
  if (!best) return None;
  Shift action = None;
  for (Shift option : {Lower, Raise}) {
    const int shift = delta(option);
    if (bottom + shift < low || top + shift > high) continue;
    const int cost = score(shift);
    if (cost < best) {
      best = cost;
      action = option;
    }
  }
  int start = 0;
  if (action == None && seam(next, ends.last, ends.last)) {
    const int tail = lastAttack(line);
    if (tail <= 0 || line.steps[tail].slide) return None;
    int prev = tail - 1;
    while (prev >= 0 && line.steps[prev].note < 0) --prev;
    if (prev < 0) return None;
    const int from = line.steps[prev].note;
    for (Shift option : {LowerEnd, RaiseEnd}) {
      const int to = ends.last + delta(option);
      if (to < low || to > high || seam(next, ends.last, to) ||
          seam(from, ends.last, to)) continue;
      // Turning a rising fifth down into a fourth can settle a cadence.
      // Never trade an audible step or unison for a wider approach.
      if (std::abs(from - to) > std::abs(from - ends.last) ||
          std::abs(internal(from) - internal(to)) >
          std::abs(internal(from) - internal(ends.last))) continue;
      action = option;
      start = tail;
      break;
    }
  }
  if (action != None)
    for (int s = start; s < SynthPattern::kSteps; ++s)
      if (line.steps[s].note >= 0) line.steps[s].note += delta(action);
  return action;
}

// Work in pairs of opposite bars. Both adjacent edges are known before
// the first move. If a neighbour rests, wait until the last bar to bridge
// that silence, when the opposite edge is known too.
inline Shift fitBetween(SynthPattern& line, int low, const Edges (&bars)[4], int bar) {
  int previous = bars[(bar + 3) % 4].last;
  int next = bars[(bar + 1) % 4].first;
  if (previous < 0 || next < 0) {
    if (bar < 2) return None;
    const auto& opposite = bars[bar - 2];
    if (previous < 0) previous = opposite.last;
    if (next < 0) next = opposite.first;
    if (previous < 0 || next < 0) return None;
  }
  return fit(line, low, previous, next);
}

}  // namespace GenreIdiom::lead_register

#endif  // GROOVEPUTER_GENERATION_IDIOM_LEAD_REGISTER_H
