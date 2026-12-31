#pragma once

// Host-only executable specification. There is deliberately no Scene, player,
// audio callback, clock, MIDI route or product enable flag in this model.
#include "../../src/atlas4/data_contract.h"

#include <algorithm>
#include <array>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

namespace AtlasExperiment {
using namespace Atlas4;

enum class Operation { Drums, Bass, Harmony, Continue, Vary, Fill };
enum class Error {
  Ok, NoProvider, Catalog, Off, Target, Occupied, Protected, Input, Range,
  Capacity, Polyphony, Key, NoMatch, Empty, Stale, Queued, Busy
};

struct Clip {
  Part part = Part::A;
  unsigned steps = 0;
  std::vector<Event> events{};
  bool locked = false, referenced = false, automation = false;

  bool operator==(const Clip& other) const {
    auto fields = [](const Event& e) {
      return std::tie(e.part, e.tone, e.step, e.length, e.note, e.velocity, e.offset, e.accent);
    };
    return part == other.part && steps == other.steps &&
        locked == other.locked && referenced == other.referenced &&
        automation == other.automation && events.size() == other.events.size() &&
        std::equal(events.begin(), events.end(), other.events.begin(),
                   [&](const auto& a, const auto& b) { return fields(a) == fields(b); });
  }
};

struct Project {
  unsigned project = 1, revision = 0, focus = 0;
  unsigned tempo = 97, patch = 12, route = 7;
  std::array<Clip, 6> slots{};
  bool operator==(const Project&) const = default;
};

struct Request {
  Operation op;
  unsigned src, dest;
  unsigned seed = 23, capacity = kMaxEvents;
  unsigned begin = 0, end = 16, low = 0, high = 127;
  unsigned key = 0, voices = 2;
};

inline Error build(const Clip& input, const Request& r, const Event& marker, Clip& out) {
  if (input.steps > kMaxSteps || input.events.size() > kMaxEvents) return Error::Capacity;
  const Entry view{0x4000, uint16_t(input.steps), input.events.data(), input.events.size()};
  if (validate(view) != Status::Ok) return Error::Input;
  for (const auto& e : input.events)
    if (e.part != input.part) return Error::Input;
  out.steps = input.steps;
  const bool pitched = input.part != Part::Drums;
  bool matched = false;
  switch (r.op) {
    case Operation::Drums:
      if (!pitched || out.part != Part::Drums) return Error::Target;
      for (const auto& e : input.events) {
        // Synthetic probe: mark each attack, leave every other step alone.
        // A same-step chord is rejected by validation, never collapsed.
        auto hit = marker;
        hit.step = e.step;
        hit.offset = e.offset;
        hit.accent = e.accent || e.velocity >= 110;
        const unsigned weight = (unsigned(e.velocity) + marker.velocity) / 2 +
                                (r.seed & 1) + (e.length > 1 ? 4 : 0);
        hit.velocity = uint8_t(std::min(weight, 127u));
        out.events.push_back(hit);
      }
      break;
    case Operation::Bass:
      if (pitched || out.part != Part::A) return Error::Target;
      for (auto e : input.events) {
        if (e.tone != marker.tone) continue;
        e.part = out.part;
        e.tone = Tone::None;
        e.note = 36;
        out.events.push_back(e);
      }
      break;
    case Operation::Harmony:
      if (!pitched || out.part != Part::B) return Error::Target;
      if (r.key > 11) return Error::Key;
      if (r.voices < 2) return Error::Polyphony;
      if (input.events.size() > kMaxEvents / 2) return Error::Capacity;
      for (const auto& e : input.events) {
        for (const auto& other : input.events)
          if (&e != &other && e.step < other.step + other.length &&
              other.step < e.step + e.length) return Error::Polyphony;
        for (int interval : {0, 7}) {
          auto voice = e;
          voice.part = out.part;
          voice.note = int16_t(36 + r.key + interval);
          out.events.push_back(voice);
        }
      }
      break;
    case Operation::Continue:
    case Operation::Vary:
    case Operation::Fill:
      if (input.part != out.part || (r.op == Operation::Fill && pitched) ||
          (r.op == Operation::Vary && !pitched)) return Error::Target;
      if (input.automation) return Error::Input; // Cannot clone unsupported fields.
      if (r.op == Operation::Continue && input.steps != 64) return Error::Range;
      if (r.op == Operation::Vary && (r.begin >= r.end || r.end > input.steps ||
          r.low > r.high || r.high > 127)) return Error::Range;
      if (r.op == Operation::Fill && input.steps % 16 != 0) return Error::Range;
      out.events = input.events;
      if (r.op == Operation::Continue) {
        auto last = std::max_element(out.events.begin(), out.events.end(),
            [](const Event& a, const Event& b) { return a.step < b.step; });
        last->accent = !last->accent;
        break;
      }
      for (auto& e : out.events) {
        if (r.op == Operation::Fill && e.step < input.steps - 16) continue;
        if (r.op == Operation::Vary &&
            (e.step < r.begin || e.step >= r.end ||
             unsigned(e.note) < r.low || unsigned(e.note) > r.high)) continue;
        e.accent = !e.accent;
        matched = true;
      }
      if (!matched) return Error::NoMatch;
      break;
    default: return Error::Target;
  }
  if (out.events.empty()) return Error::NoMatch;
  if (out.events.size() > r.capacity || out.events.size() > kMaxEvents)
    return Error::Capacity;
  const Entry result{0x4000, uint16_t(out.steps), out.events.data(), out.events.size()};
  return validate(result) == Status::Ok ? Error::Ok : Error::Input;
}

// A value snapshot is intentional for host comparisons. Never put these
// copies or the vectors in firmware. A real adapter must use existing owners.
class Session {
  struct Pending {
    Project before;
    unsigned dest;
    Clip candidate;
    bool queued;
  };
  std::optional<Pending> pending_;
  std::optional<Pending> undo_;
  bool enabled_ = false;

  Error check(const Project& p) {
    if (!pending_) return Error::Empty;
    if (!enabled_ || pending_->before != p) {
      cancel();
      return Error::Stale;
    }
    return Error::Ok;
  }

  void commit(Project& p) {
    // Prepare the expected post-image before the only project write.
    pending_->before.slots[pending_->dest] = pending_->candidate;
    undo_ = std::move(pending_);
    cancel();
    std::swap(p.slots[undo_->dest], undo_->candidate);
  }

 public:
  void cancel() { pending_.reset(); }
  void stop() { cancel(); }
  void enable(bool value) {
    enabled_ = value;
    if (!value) cancel();
  }

  Error prepare(const Project& p, const Request& r, Provider provider) {
    if (!enabled_) return Error::Off;
    if (pending_ && pending_->queued && check(p) == Error::Ok) return Error::Busy;
    cancel();
    if (!provider) return Error::NoProvider;
    const Entry* entry = nullptr;
    if (lookup(provider(), 0x4001, entry) != Status::Ok || entry->count != 1 ||
        entry->events[0].part != Part::Drums || entry->events[0].tone != Tone::Kick)
      return Error::Catalog;
    if (r.src >= p.slots.size() || r.dest >= p.slots.size() || r.src == r.dest)
      return Error::Target;
    const Clip& dst = p.slots[r.dest];
    if (dst.locked || dst.referenced) return Error::Protected;
    if (dst.steps || !dst.events.empty() || dst.automation) return Error::Occupied;
    Clip candidate{dst.part};
    const auto status = build(p.slots[r.src], r, entry->events[0], candidate);
    if (status == Error::Ok) pending_ = Pending{p, r.dest, std::move(candidate), false};
    return status;
  }

  const Clip* preview(const Project& p) {
    return check(p) == Error::Ok ? &pending_->candidate : nullptr;
  }

  Error accept(Project& p, bool playing) {
    const auto status = check(p);
    if (status != Error::Ok) return status;
    if (pending_->queued) return Error::Busy;
    if (playing) {
      pending_->queued = true;
      return Error::Queued;
    }
    commit(p);
    return Error::Ok;
  }

  Error boundary(Project& p) {
    const auto status = check(p);
    if (status != Error::Ok) return status;
    if (!pending_->queued) return Error::Empty;
    commit(p);
    return Error::Ok;
  }

  bool undo(Project& p) {
    if (pending_) {
      if (check(p) != Error::Ok) return false;
      cancel();
      return true;
    }
    if (!undo_ || undo_->before != p) return false;
    std::swap(p.slots[undo_->dest], undo_->candidate);
    undo_.reset();
    return true;
  }
};

}  // namespace AtlasExperiment
