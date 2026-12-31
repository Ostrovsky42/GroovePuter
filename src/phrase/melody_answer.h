#pragma once

#include <algorithm>
#include <cstdlib>

#include "runtime_phrase_edit.h"
#include "../dsp/drum_timing.h"
#include "../input/call_response_planner.h"
#include "../ui/project_key.h"

namespace MelodyAnswer {
using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
enum class Direction : uint8_t { Resolve, Continue, Return };

namespace detail {
constexpr int bar = PhraseRuntime::kTicksPerBar;
constexpr int unit = PhraseRuntime::kSubticksPerTick;
constexpr int step = bar / 16;

struct Attack {
  int tick = -1;
  int bass = 128;
};

// The editor doesn't require storage order. Silent events travel with the
// phrase but do not define its contour or the target of the turnaround.
inline Attack previous(const Buffer& src, int before) {
  Attack a;
  for (unsigned i = 0; i < src.count; ++i) {
    const auto& e = src.events[i];
    if (!e.probability || e.startTick >= before || e.startTick < a.tick) continue;
    if (e.startTick != a.tick || e.note < a.bass) a = {e.startTick, e.note};
  }
  return a;
}

// Shift only in whole sixteenths relative to the written tick. Never snap
// to a drum step, merge groups, cross another attack or cut a gate.
inline int lastTick(const Buffer& src, Attack last, Attack first,
                    const DrumPatternSet& drums, Direction direction,
                    int swing, uint16_t mask) {
  int lo = 0, hi = bar - 1;
  for (unsigned i = 0; i < src.count; ++i) {
    const auto& e = src.events[i];
    const int gate = (e.durationSubticks + unit - 1) / unit;
    if (e.startTick < last.tick) lo = std::max(lo, e.startTick + gate);
    else if (e.startTick == last.tick) hi = std::min(hi, bar - gate);
    else hi = std::min(hi, int(e.startTick) - 1);
  }
  // Keep existing legato exactly as played.
  if (last.tick < lo || last.tick > hi) return last.tick;

  // Use a fixed reference bar for humanize, so browsing never changes it.
  const GroovePuterDsp::DrumTiming timing(drums.groove, swing, mask);
  const bool back = direction == Direction::Return;
  const int target = back ? bar + first.tick - 2 * step : last.tick;
  int best = last.tick, bestScore = -10000;
  for (int t = last.tick - (back ? 2 : 1) * step; t <= hi; t += step) {
    if (t < lo || (!back && t > last.tick + step)) continue;
    int kick = 0;
    for (int s = 0; s < DrumPattern::kSteps; ++s) {
      const auto& hit = drums.voices[0].steps[s];
      if (!hit.hit || !hit.probability) continue;
      const int distance = std::abs(t - int(timing.tick(hit, 0, s, 1)));
      if (distance <= step / 4)
        kick = std::max(kick, (2 * step - distance) * hit.probability / 100);
    }
    // Resolve locks to the kick. Continue and Return seek a pocket;
    // Return aims an eighth before the actual restart, not the bar line.
    const int score = (direction == Direction::Resolve ? kick : -kick)
                      - std::abs(t - target);
    if (score > bestScore) {
      bestScore = score;
      best = t;
    }
  }
  return best;
}

// acceptChordOnset restarts a held pitch. Try adjacent octaves as a group,
// never clamping a voice or introducing a new unison over a sustained note.
inline bool transpose(const Buffer& src, Attack a, int target, int& delta,
                      Attack prior = {}, int priorShift = 0) {
  for (int octave : {0, -12, 12}) {
    const int move = target - a.bass + octave;
    bool fits = true;
    for (unsigned i = 0; i < src.count && fits; ++i) {
      const auto& e = src.events[i];
      if (e.startTick != a.tick) continue;
      const int note = e.note + move;
      if (note < 0 || note > 127) { fits = false; break; }
      if (!e.probability) continue;
      for (unsigned j = 0; j < src.count; ++j) {
        const auto& held = src.events[j];
        if (!held.probability || held.startTick >= a.tick ||
            held.startTick * unit + held.durationSubticks <= a.tick * unit) continue;
        if (note == held.note + (held.startTick == prior.tick ? priorShift : 0)) {
          fits = false;
          break;
        }
      }
    }
    if (fits) { delta = move; return true; }
  }
  return false;
}

inline int contour(const Buffer& src, Attack last, Attack earlier, uint32_t seed) {
  // Strictly decreasing ticks, at most 64 attacks.
  while (earlier.tick >= 0 && earlier.bass == last.bass)
    earlier = previous(src, earlier.tick);
  if (earlier.tick < 0) return (seed & 1u) ? 1 : -1;
  return last.bass > earlier.bass ? 1 : -1;
}

inline int neighbour(int note, int dir, uint8_t root, ProjectKey::ScaleTypeValue scale) {
  const int next = ProjectKey::step(note, dir, root, scale);
  return next >= 0 ? next : ProjectKey::step(note, -dir, root, scale);
}
}  // namespace detail

// UI-side only. out is caller-owned scratch, never Working. No changes on
// rejection. Each direction starts from the same immutable one-bar source.
inline bool prepare(const Buffer& source, const DrumPatternSet& drums, uint8_t root,
                    ProjectKey::ScaleTypeValue scale, uint32_t seed,
                    Direction direction, Buffer& out, int swing = 50, uint16_t mask = 0) {
  using namespace detail;
  if (&source == &out || !source.count || source.count > PhraseRuntime::kMaxSynthEvents / 2 ||
      (source.lengthTicks != bar && source.lengthTicks != 2 * bar) ||
      !RuntimePhraseEdit::validate(source) || direction > Direction::Return ||
      !GroovePuterRhythm::isCatalogScaleTypeValue(scale)) return false;

  Attack first{bar, 128};
  for (unsigned i = 0; i < source.count; ++i) {
    const auto& e = source.events[i];
    if (e.startTick * unit + e.durationSubticks > bar * unit) return false;
    if (e.probability && (e.startTick < first.tick ||
        (e.startTick == first.tick && e.note < first.bass))) first = {e.startTick, e.note};
  }

  const Attack last = previous(source, bar);
  const Attack penult = previous(source, last.tick);
  const Attack anchor = previous(source, penult.tick);
  // Keep the opening and at least half of the motif when possible.
  const bool pair = anchor.tick > first.tick;
  int endTick = last.tick, endShift = 0, leadShift = 0;
  if (last.tick >= 0) {
    root = ProjectKey::pitchClass(root);
    endTick = lastTick(source, last, first, drums, direction, swing, mask);
    int end = 0, lead = 0;
    if (direction == Direction::Continue) {
      // Extend the last non-flat interval; only a flat line needs the seed.
      const int dir = contour(source, last, penult, seed);
      lead = pair ? neighbour(anchor.bass, dir, root, scale)
                  : (penult.tick >= 0 ? penult.bass : last.bass);
      end = neighbour(lead, dir, root, scale);
      const bool sameLead = !pair || lead == penult.bass;
      if (sameLead && end == last.bass) end = neighbour(end, dir, root, scale);
      if (ProjectKey::pitchClass(end) == root) {
        end = neighbour(end, dir, root, scale);
        // Skipping the tonic can land back on the written ending. Advance
        // once more if possible, without bouncing off a MIDI boundary.
        if (sameLead && end == last.bass) {
          const int next = ProjectKey::step(end, dir, root, scale);
          if (next >= 0 && ProjectKey::pitchClass(next) != root) end = next;
        }
      }
    } else {
      // HELPER's full cadence and RunUp, without PhraseCapture or its
      // monophonic projection. Return resolves only on the next CALL.
      end = direction == Direction::Resolve
              ? GroovePuterCallResponse::nearestOfPitchClass(last.bass, root, 0)
              : neighbour(first.bass, -1, root, scale);
      if (end < 0) end += 12;
      if (end > 127) end -= 12;
      lead = neighbour(end, -1, root, scale);
    }
    if (pair) transpose(source, penult, lead, leadShift);
    if (!transpose(source, last, end, endShift, penult, leadShift))
      leadShift = 0;  // impossible voicing: keep both original chords
  }

  out = source;
  out.lengthTicks = 2 * bar;
  for (unsigned i = 0; i < source.count; ++i) {
    auto& e = out.events[out.count++];
    e = source.events[i];
    if (e.startTick == last.tick) {
      e.startTick = endTick;
      e.note += endShift;
    } else if (e.startTick == penult.tick) {
      e.note += leadShift;
    }
    e.startTick += bar;
  }
  return true;
}
}  // namespace MelodyAnswer
