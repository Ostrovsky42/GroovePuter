#ifndef GROOVEPUTER_UI_SEQTRAK_DRUM_PASTE_H
#define GROOVEPUTER_UI_SEQTRAK_DRUM_PASTE_H

// SEQTRAK DRUMS bar paste (Ctrl+C / Ctrl+V). Packed per-step cells, the plan
// (ADD / REPLACE / DELETE / known locked / skipped), and the apply driver that
// sends one verified DrumStepEdit at a time through the Reader.
//
// Memory: the grid owns the cells (one heap block per lane, 6 bytes a step) and
// the clipboard (one bar of 7 lanes). A DrumBarPaste is one heap object. It holds
// no pointer into grid storage across ticks: the host refills the LaneViews before
// every plan, write, or report, so a lane freed by a rescan cannot be reached.

#include <array>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include "src/midi/seqtrak/codec.h"
#include "src/midi/seqtrak/drum_edit.h"
#include "src/midi/seqtrak/reader.h"

namespace SeqtrakDrumPaste {

using seqtrak::Reader;

constexpr uint8_t kLanes = 7;
constexpr uint8_t kBarSteps = 16;
constexpr uint8_t kNeutral = seqtrak::kDrumDefaultMicrotiming;  // centre, 60

constexpr uint8_t kFlagHit = 1;
constexpr uint8_t kFlagUnrepresentable = 4;  // custom retrigger, unknown bytes, or a lock seen by a write

// One step as the grid keeps it. 6 bytes.
struct Cell {
  uint8_t note{seqtrak::kDrumDefaultNote};
  uint8_t velocity{seqtrak::kDrumDefaultVelocity};
  uint8_t micro{kNeutral};
  uint8_t flags{};
  uint16_t gate{seqtrak::kDrumDefaultGate};
};
static_assert(sizeof(Cell) == 6, "packed grid cell is 6 bytes");

inline bool isHit(const Cell& c) { return (c.flags & kFlagHit) != 0; }
inline bool representable(const Cell& c) { return (c.flags & kFlagUnrepresentable) == 0; }

// The 8 bytes a device reply carries for a hit: six wire bytes, then bytes 6 and 7
// which the reply parser never sets (zero). Used as the REPLACE expectation, so
// bytes 6 and 7 are compared as zero.
inline std::array<uint8_t, 8> rawFromCell(const Cell& c) {
  return {c.note, c.velocity, 0, c.micro, static_cast<uint8_t>((c.gate >> 7) & 0x7f),
          static_cast<uint8_t>(c.gate & 0x7f), 0, 0};
}

// A cell from a scan. raw is the snapshot form: bytes 0..5 are the wire record,
// byte 6 is the payload size marker (6 hit, 0 rest), byte 7 is never set by the
// device. A hit is representable only when byte 7 is zero and the record is in range
// with the default retrigger.
inline Cell cellFromScan(const std::array<uint8_t, 8>& raw, bool hit) {
  Cell c{};
  const seqtrak::DrumStepRecord rec = seqtrak::decodeDrumStepData(raw);
  c.note = rec.note;
  c.velocity = rec.velocity;
  c.micro = rec.microtiming;
  c.gate = rec.gate;
  c.flags = hit ? kFlagHit : 0;
  const bool ok = raw[7] == 0 && rec.retrigger == seqtrak::kDrumDefaultRetrigger &&
                  rec.note <= 127 && rec.velocity >= 1 && rec.velocity <= 127 &&
                  rec.microtiming <= seqtrak::kDrumMicrotimingMax && rec.gate >= 1 &&
                  rec.gate <= 16383;
  if (hit && !ok) c.flags |= kFlagUnrepresentable;
  return c;
}

// The default-retrigger, default-everything hit the grid shows as a plain hit.
inline bool isDefaultCell(const Cell& c) {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  return seqtrak::DrumStepEdit::isDefaultStandardHit(rawFromCell(c));
#else
  (void)c;
  return false;
#endif
}

// Equal for copying. Timing counts only when T is ON.
inline bool sameWritten(const Cell& a, const Cell& b, bool timingOn) {
  return a.note == b.note && a.velocity == b.velocity && a.gate == b.gate &&
         (!timingOn || a.micro == b.micro);
}

// The cell a verified ADD leaves: the source hit, neutral timing unless T is ON
// and the source is off centre (the same rule the request uses).
inline Cell addedCell(const Cell& src, bool timingOn) {
  Cell c = src;
  c.flags = kFlagHit;
  c.micro = (timingOn && src.micro != kNeutral) ? src.micro : kNeutral;
  return c;
}

// One lane as the host sees it right now. cells is indexed by absolute step.
struct LaneView {
  const Cell* clip{};     // 16 source cells of the clipboard, or null when not in the clip
  uint8_t clipSteps{};    // valid source steps (the copied bar length in this lane)
  Cell* cells{};          // grid cells for the lane, or null (no memory, dirty, not read)
  uint16_t steps{};       // lane length
  bool usable{};          // READY, not dirty, cells present, length known
};

struct Context {
  uint32_t generation{};
  uint8_t project{};
  std::array<uint8_t, kLanes> slot{};
  std::array<uint16_t, kLanes> steps{};
  std::array<bool, kLanes> usable{};
  bool same(const Context& o) const {
    return generation == o.generation && project == o.project && slot == o.slot &&
           steps == o.steps && usable == o.usable;
  }
};

// The grid, or a test double, implements this. Writes go through stepWritten so the
// grid's cells and its row bits stay the same.
class DrumBarHost {
 public:
  virtual void fill(std::array<LaneView, kLanes>& views, Context& ctx) = 0;
  // A verified write: hit with the cell it leaves, or a verified delete (hit false).
  virtual void stepWritten(uint8_t lane, uint8_t step, bool hit, const Cell& cell) = 0;
  // The device has a lock on this step (a read showed it, nothing was sent).
  virtual void stepLocked(uint8_t lane, uint8_t step) = 0;
  // The lane may no longer match its cells: rescan it after the stop.
  virtual void laneDirty(uint8_t lane) = 0;

 protected:
  ~DrumBarHost() = default;
};

// The copied bar, owned by the grid (survives closing the paste).
struct BarClip {
  std::unique_ptr<Cell[]> cells;               // kLanes * kBarSteps, lane-major
  std::array<uint8_t, kLanes> steps{};         // valid source steps per lane
  uint8_t laneMask{};
  uint8_t sourceBar{};
  const Cell* lane(uint8_t l) const { return cells.get() + l * kBarSteps; }
};

enum class OpKind : uint8_t { Add, Delete };

struct Op {
  uint8_t lane{};
  uint8_t step{};      // absolute step in the lane
  uint8_t src{};       // index into the clip lane (0..15)
  OpKind kind{OpKind::Add};
  bool replacePart{};  // a DELETE that is followed by its ADD
};

constexpr std::size_t kMaxOps = kLanes * kBarSteps * 2;

struct Counts {
  uint16_t add{}, replace{}, del{}, knownLocked{}, skippedSource{}, skippedLanes{};
  uint16_t offCentre{};  // source hits in usable lanes that are not at the centre
};

class Plan {
 public:
  void build(const std::array<LaneView, kLanes>& lanes, uint16_t barStart, bool timingOn) {
    n_ = 0;
    counts_ = Counts{};
    for (uint8_t lane = 0; lane < kLanes; ++lane) {
      const LaneView& v = lanes[lane];
      if (!v.clip) continue;  // a lane not in the clip is never touched
      // Skipped: not READY or dirty, no cells, or no step of the target bar in the lane.
      if (!v.usable || !v.cells || barStart >= v.steps) {
        ++counts_.skippedLanes;
        continue;
      }
      // Only the copied steps: a shorter clip never reaches the steps after it.
      for (uint16_t s = 0; s < v.clipSteps; ++s) {
        const uint32_t abs = uint32_t(barStart) + s;
        if (abs >= v.steps) break;
        const Cell& src = v.clip[s];
        const Cell& tgt = v.cells[abs];
        const bool srcHit = isHit(src);
        const bool tgtHit = isHit(tgt);
        if (srcHit && !representable(src)) {
          ++counts_.skippedSource;
          continue;
        }
        if (srcHit && src.micro != kNeutral) ++counts_.offCentre;
        if (!srcHit && !tgtHit) continue;
        if (tgtHit && !representable(tgt)) {
          ++counts_.knownLocked;
          continue;
        }
        const uint8_t step = static_cast<uint8_t>(abs);
        if (!srcHit) {
          push({lane, step, static_cast<uint8_t>(s), OpKind::Delete, false});
          ++counts_.del;
        } else if (!tgtHit) {
          push({lane, step, static_cast<uint8_t>(s), OpKind::Add, false});
          ++counts_.add;
        } else if (!sameWritten(src, tgt, timingOn)) {
          push({lane, step, static_cast<uint8_t>(s), OpKind::Delete, true});
          push({lane, step, static_cast<uint8_t>(s), OpKind::Add, false});
          ++counts_.replace;
        }
      }
    }
  }
  std::size_t size() const { return n_; }
  const Op& at(std::size_t i) const { return ops_[i]; }
  const Counts& counts() const { return counts_; }

 private:
  void push(Op op) {
    if (n_ < kMaxOps) ops_[n_++] = op;
  }
  std::array<Op, kMaxOps> ops_{};
  std::size_t n_{};
  Counts counts_{};
};

// 32-bit FNV-1a over the planned operations, the counts, and the cells the plan reads:
// the target and source of each op. The preview stores it; Enter compares a fresh plan
// with it, so any change to a planned step (after a rescan) shows as PLAN UPDATED.
inline uint32_t planHash(const std::array<LaneView, kLanes>& views, const Plan& plan,
                         uint16_t barStart) {
  uint32_t h = 2166136261u;
  auto mix = [&h](uint32_t v) {
    for (int i = 0; i < 4; ++i) {
      h ^= (v >> (8 * i)) & 0xffu;
      h *= 16777619u;
    }
  };
  auto cellBits = [&](const Cell& c) {
    mix(uint32_t(c.note) | uint32_t(c.velocity) << 8 | uint32_t(c.micro) << 16 |
        uint32_t(c.flags) << 24);
    mix(uint32_t(c.gate));
  };
  const Counts& c = plan.counts();
  mix(uint32_t(c.add) | uint32_t(c.replace) << 16);
  mix(uint32_t(c.del) | uint32_t(c.knownLocked) << 16);
  mix(uint32_t(c.skippedSource) | uint32_t(c.skippedLanes) << 16);
  mix(uint32_t(c.offCentre));
  mix(barStart);
  for (std::size_t i = 0; i < plan.size(); ++i) {
    const Op& op = plan.at(i);
    const LaneView& v = views[op.lane];
    mix(uint32_t(op.lane));
    mix(uint32_t(op.step));
    mix(uint32_t(op.src));
    mix(uint32_t(op.kind));
    mix(op.replacePart ? 1u : 0u);
    if (v.cells) cellBits(v.cells[op.step]);
    if (v.clip) cellBits(v.clip[op.src]);
  }
  return h;
}

enum class Phase : uint8_t { Preview, Applying, Summary };

enum class Stop : uint8_t {
  None,
  TimingNotAccepted,  // code 5
  CheckDevice,        // code 3 or a refused send
  LaneChanged,        // code 2 or a context change
  LockReadFailed,     // code 2 with the lock read failed
  ReplaceLocked,      // the ADD of a REPLACE was locked after its DELETE
  UsbLost,            // USB, wire lock, or generation changed
};

struct Summary {
  uint16_t written{}, deleted{}, lockedSkipped{};
  Stop stop{Stop::None};
  bool hole{};          // a DELETE of a REPLACE was verified and its ADD did not finish
  uint8_t holeLane{}, holeStep{};
};

enum class ReadbackState : uint8_t { Incomplete, WrongTarget, Changed, Compared };

struct Readback {
  ReadbackState state{ReadbackState::Incomplete};
  uint8_t found{}, planned{};
  uint8_t lane{0xff}, step{0xff};  // first difference, absolute step in the lane
};

class DrumBarPaste {
 public:
  // Plans from the host's state at barStart (bar * 16). The caller passes the TIMING
  // choice (off on the device). The 70 10|p write is not yet confirmed on hardware:
  // a refused write stops the paste at its first timed hit.
  void prepare(DrumBarHost& host, uint16_t barStart, bool timingOn) {
    barStart_ = barStart;
    timingOn_ = timingOn;
    host.fill(views_, ctx_);
    plan_.build(views_, barStart, timingOn);
    previewHash_ = planHash(views_, plan_, barStart);
    phase_ = Phase::Preview;
    summary_ = Summary{};
    additionsOnly_ = unknown_ = false;
    index_ = 0;
    pendingAdd_ = false;
    stopRequested_ = false;
    waiting_ = false;
  }
  // T in the preview. Only before writing.
  void setTiming(DrumBarHost& host, bool on) {
    if (phase_ == Phase::Preview) prepare(host, barStart_, on);
  }
  bool previewOnly() const {
    const auto& counts = plan_.counts();
    return seqtrak::previewOnly(counts.del, counts.replace) ||
           (!seqtrak::kBenchWrites && timingOn_ && counts.offCentre);
  }
  // Enter in the preview. Replans from the current cells first. If the plan or any
  // planned cell changed since the preview was drawn, the new plan replaces it, the
  // preview stays open, and false is returned. Otherwise writing starts (or an empty
  // plan finishes at once with nothing sent) and true is returned.
  bool start(DrumBarHost& host) {
    if (phase_ != Phase::Preview) return false;
    host.fill(views_, live_);
    if (!live_.same(ctx_)) {
      summary_.stop = Stop::LaneChanged;
      phase_ = Phase::Summary;
      return true;
    }
    plan_.build(views_, barStart_, timingOn_);
    const uint32_t hash = planHash(views_, plan_, barStart_);
    if (hash != previewHash_) {
      previewHash_ = hash;
      return false;
    }
    // Decide on the complete revalidated plan before sending even the first ADD.
    if (previewOnly()) return false;
    captureBar();
    phase_ = plan_.size() == 0 ? Phase::Summary : Phase::Applying;
    return true;
  }
  // Ops done so far (the OP counter while writing).
  std::size_t index() const { return index_; }
  // Esc while writing: stop after the current verified step (a REPLACE's ADD still runs).
  void requestStop() {
    if (phase_ == Phase::Applying) stopRequested_ = true;
  }

  // One step of the apply loop. Call every frame. One device operation is in flight
  // at a time; the next one is sent only after the previous one reports.
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  // ReaderT is seqtrak::Reader, or a test double with the same five-method surface.
  template <typename ReaderT>
  void tick(ReaderT& reader, DrumBarHost& host) {
    if (phase_ != Phase::Applying) return;
    if (waiting_) {
      if (!reader.editFinished()) return;
      waiting_ = false;
      host.fill(views_, live_);  // fresh cell pointers for the write
      report(reader.editOutcomeCode(), reader.drumLockReadFailed(), host);
      if (phase_ != Phase::Applying) return;
    }
    host.fill(views_, live_);
    if (reader.wireLocked() || !reader.usbConnected() || reader.usbGeneration() != ctx_.generation ||
        live_.generation != ctx_.generation) {
      stopWith(Stop::UsbLost, host);
      return;
    }
    if (!live_.same(ctx_)) {
      stopWith(Stop::LaneChanged, host);
      return;
    }
    if (!pendingAdd_ && (stopRequested_ || index_ >= plan_.size())) {
      phase_ = Phase::Summary;
      return;
    }
    const Op op = plan_.at(index_);
    const LaneView& v = views_[op.lane];
    seqtrak::DrumEditRequest req{};
    req.usbGeneration = ctx_.generation;
    req.project = ctx_.project;
    req.lane = op.lane;
    req.slot = ctx_.slot[op.lane];
    req.steps = ctx_.steps[op.lane];
    req.step = op.step;
    if (op.kind == OpKind::Delete) {
      const Cell& cur = v.cells[op.step];
      if (!isHit(cur) || !representable(cur)) {
        stopWith(Stop::LaneChanged, host);
        return;
      }
      req.op = seqtrak::DrumEditOp::Delete;
      req.replaceExpected = true;  // never forceDeleteLocked
      req.expectedRaw = rawFromCell(cur);
    } else {
      const Cell& s = addition(op);
      req.op = seqtrak::DrumEditOp::Add;
      req.note = s.note;
      req.velocity = s.velocity;
      req.gate = s.gate;
      req.withTiming = timingOn_ && s.micro != kNeutral;
      req.microtiming = req.withTiming ? s.micro : kNeutral;
    }
    inFlight_ = op;
    if (!reader.applyDrumEdit(req)) {
      stopWith(Stop::CheckDevice, host);
      return;
    }
    if (additionsOnly_) bar_[op.lane][op.src].flags |= kSubmitted;
    waiting_ = true;
  }
#endif  // GROOVEPUTER_SEQTRAK_DEVICE_EDIT

  // The grid can close mid-write. Keep this object for comparison only, even
  // if the very first ADD has no reply. Never send another op from the old plan.
  bool hasReadback() const {
    return additionsOnly_ && (waiting_ || unknown_ ||
        (summary_.written && (index_ < plan_.size() || summary_.stop != Stop::None)));
  }

  // freshLaneMask belongs to one new scan. A USB generation can change on
  // replug, but all rows must belong to the *current* connection. A match
  // describes the data read, never the identity of the connected instrument.
  Readback readback(DrumBarHost& host, uint8_t freshLaneMask, uint32_t usbGeneration) const {
    if (!hasReadback()) return {};
    Context scanned{};
    std::array<LaneView, kLanes> rows{};
    host.fill(rows, scanned);
    if (scanned.generation != usbGeneration) return {};
    if (scanned.project != ctx_.project) return {ReadbackState::WrongTarget};
    for (uint8_t lane = 0; lane < kLanes; ++lane) {
      if (!ctx_.usable[lane]) continue;
      const auto& row = rows[lane];
      if (!(freshLaneMask & (1u << lane)) || !row.usable || !row.cells || !scanned.usable[lane])
        return {ReadbackState::Incomplete, 0, 0, lane};
      if (scanned.slot[lane] != ctx_.slot[lane] || scanned.steps[lane] != ctx_.steps[lane] ||
          row.steps != ctx_.steps[lane])
        return {ReadbackState::WrongTarget, 0, 0, lane};
    }

    Readback result{ReadbackState::Compared, 0, static_cast<uint8_t>(plan_.counts().add)};
    for (uint8_t lane = 0; lane < kLanes; ++lane) {
      if (!ctx_.usable[lane]) continue;
      for (uint8_t i = 0; i < kBarSteps && barStart_ + i < ctx_.steps[lane]; ++i) {
        const uint8_t step = static_cast<uint8_t>(barStart_ + i);
        const auto& expected = bar_[lane][i];
        const auto& cell = rows[lane].cells[step];
        const bool planned = expected.flags & kPlanned;
        if (planned && !isHit(cell) && !(expected.flags & kWritten)) {
          if (result.lane == 0xff) { result.lane = lane; result.step = step; }
          continue;
        }
        // Preserve original hits, including those beyond the end of the
        // copied phrase. A matching hit in a never-sent step is external.
        if (isHit(expected) != isHit(cell) ||
            (planned && !(expected.flags & kSubmitted)) ||
            (isHit(cell) && (!sameWritten(expected, cell, true) ||
                             representable(expected) != representable(cell))))
          return {ReadbackState::Changed, 0, 0, lane, step};
        // The compact grid cannot prove equality of custom retrigger bytes.
        if (isHit(cell) && !representable(cell))
          return {ReadbackState::Incomplete, 0, 0, lane, step};
        if (planned) ++result.found;
      }
    }
    return result;
  }

  Phase phase() const { return phase_; }
  bool busy() const { return phase_ == Phase::Applying; }
  bool timingOn() const { return timingOn_; }
  const Plan& plan() const { return plan_; }
  const Summary& summary() const { return summary_; }

 private:
  // Capture the entire destination bar once, while all lane pointers are
  // valid. Three private flag bits distinguish expected additions from old
  // hits, and possible writes from confirmed ones. No clipboard is needed
  // after an interruption. This storage lives only in the heap paste object.
  static constexpr uint8_t kPlanned = 8, kSubmitted = 16, kWritten = 32;
  void captureBar() {
    const auto& counts = plan_.counts();
    additionsOnly_ = counts.add && !counts.del && !counts.replace &&
                     !(timingOn_ && counts.offCentre);
    if (!additionsOnly_) return;
    for (uint8_t lane = 0; lane < kLanes; ++lane) {
      if (!ctx_.usable[lane]) continue;
      for (uint8_t i = 0; i < kBarSteps && barStart_ + i < ctx_.steps[lane]; ++i)
        bar_[lane][i] = views_[lane].cells[barStart_ + i];
    }
    for (std::size_t i = 0; i < plan_.size(); ++i) {
      const auto& op = plan_.at(i);
      auto& cell = bar_[op.lane][op.src];
      cell = addedCell(views_[op.lane].clip[op.src], false);
      cell.flags |= kPlanned;
    }
  }

  // A confirmed additions-only paste owns its values. A subsequent clipboard
  // change cannot alter either a pending write or the report for the last one.
  const Cell& addition(const Op& op) const {
    return additionsOnly_ ? bar_[op.lane][op.src] : views_[op.lane].clip[op.src];
  }

  void markHole(const Op& op, DrumBarHost& host) {
    summary_.hole = true;
    summary_.holeLane = op.lane;
    summary_.holeStep = op.step;
    host.laneDirty(op.lane);
  }
  void stopWith(Stop reason, DrumBarHost& host) {
    if (pendingAdd_ && index_ < plan_.size()) markHole(plan_.at(index_), host);
    pendingAdd_ = false;
    summary_.stop = reason;
    phase_ = Phase::Summary;
  }

  void report(uint8_t code, bool lockFailed, DrumBarHost& host) {
    const Op op = inFlight_;
    if (additionsOnly_) {
      auto& cell = bar_[op.lane][op.src];
      unknown_ = code == 3;
      if (code == 1) cell.flags |= kWritten;
      else if (!unknown_) cell.flags &= ~kSubmitted;
    }
    if (op.kind == OpKind::Delete) {
      if (code == 1) {
        host.stepWritten(op.lane, op.step, false, Cell{});
        ++summary_.deleted;
        ++index_;
        pendingAdd_ = op.replacePart;  // the ADD follows, even after Esc
        return;
      }
      if (code == 4) {
        ++summary_.lockedSkipped;
        host.stepLocked(op.lane, op.step);
        index_ += op.replacePart ? 2 : 1;  // a REPLACE skips its ADD: nothing was removed
        return;
      }
      host.laneDirty(op.lane);
      stopWith(code == 2 ? (lockFailed ? Stop::LockReadFailed : Stop::LaneChanged)
                         : Stop::CheckDevice, host);
      return;
    }
    // ADD. pendingAdd_ says it finishes a REPLACE.
    const bool wasReplace = pendingAdd_;
    pendingAdd_ = false;
    if (code == 1 || code == 5) {
      Cell c = addedCell(addition(op), timingOn_);
      if (code == 5) c.micro = kNeutral;  // the device kept neutral timing
      host.stepWritten(op.lane, op.step, true, c);
      ++summary_.written;
      ++index_;
      if (code == 5) {
        host.laneDirty(op.lane);
        stopWith(Stop::TimingNotAccepted, host);
      }
      return;
    }
    if (code == 4) {
      host.stepLocked(op.lane, op.step);
      if (wasReplace) {
        markHole(op, host);
        ++summary_.lockedSkipped;
        stopWith(Stop::ReplaceLocked, host);
        return;
      }
      ++summary_.lockedSkipped;
      ++index_;
      return;
    }
    if (wasReplace) markHole(op, host);
    host.laneDirty(op.lane);
    stopWith(code == 2 ? (lockFailed ? Stop::LockReadFailed : Stop::LaneChanged)
                       : Stop::CheckDevice, host);
  }

  std::array<std::array<Cell, kBarSteps>, kLanes> bar_{};
  bool additionsOnly_{}, unknown_{};
  std::array<LaneView, kLanes> views_{};
  Plan plan_{};
  Context ctx_{};
  Context live_{};
  Op inFlight_{};
  std::size_t index_{};
  uint16_t barStart_{};
  Phase phase_{Phase::Preview};
  bool timingOn_{};
  bool pendingAdd_{};
  bool stopRequested_{};
  bool waiting_{};
  uint32_t previewHash_{};
  Summary summary_{};
};

// ---- text -------------------------------------------------------------------

// Bounded append. Never writes past size, and always leaves the buffer terminated.
inline void appendf(char* buf, std::size_t size, std::size_t& len, const char* fmt, ...) {
  if (size == 0 || len >= size - 1) return;
  va_list ap;
  va_start(ap, fmt);
  const int r = std::vsnprintf(buf + len, size - len, fmt, ap);
  va_end(ap);
  if (r < 0) return;
  const std::size_t room = size - len - 1;
  len += (static_cast<std::size_t>(r) > room) ? room : static_cast<std::size_t>(r);
}

// Preview lines in plain words.
inline std::size_t previewText(const DrumBarPaste& p, char* out, std::size_t size) {
  std::size_t len = 0;
  if (size) out[0] = '\0';
  const Counts& c = p.plan().counts();
  if (p.timingOn() && c.offCentre > 0) appendf(out, size, len, "TIMING: FIRST USE, TRY A COPY\n");
  appendf(out, size, len, "ADD %u  REPLACE %u  DELETE %u\n", unsigned(c.add), unsigned(c.replace),
          unsigned(c.del));
  appendf(out, size, len, "KNOWN LOCKED %u  SKIPPED SOURCE %u\n", unsigned(c.knownLocked),
          unsigned(c.skippedSource));
  appendf(out, size, len, "SKIPPED LANES %u\n", unsigned(c.skippedLanes));
  appendf(out, size, len, "LOCKS ARE NOT COPIED\n");
  if (c.offCentre > 0) {
    if (!seqtrak::kBenchWrites) appendf(out, size, len, "TIMING OFF / CENTERED\n");
    else appendf(out, size, len, "TIMING %s (T)\n", p.timingOn() ? "ON" : "OFF");
  }
  return len;
}

// One reason line for the summary screen (empty when the run finished cleanly).
inline const char* reasonText(const Summary& s) {
  switch (s.stop) {
    case Stop::TimingNotAccepted: return "TIMING NOT ACCEPTED";
    case Stop::CheckDevice: return "CHECK DEVICE";
    case Stop::LaneChanged: return "LANE CHANGED";
    case Stop::LockReadFailed: return "LOCK READ FAILED";
    case Stop::ReplaceLocked: return "LOCKED AFTER REMOVE";
    case Stop::UsbLost: return "USB LOST: REPLUG";
    case Stop::None: break;
  }
  return "";
}

}  // namespace SeqtrakDrumPaste

#endif  // GROOVEPUTER_UI_SEQTRAK_DRUM_PASTE_H
