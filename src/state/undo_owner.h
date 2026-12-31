#pragma once

#ifndef GROOVEPUTER_STATE_UNDO_OWNER_H
#define GROOVEPUTER_STATE_UNDO_OWNER_H

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

#include "bounded_undo_slot.h"
#include "scene_revision.h"

namespace GroovePuterUndo {

// Smallest measured capacity that fits the currently characterized Tier-1
// receipts, including one-row A+B+Drums materialization (1428 B).
constexpr std::size_t kUndoPayloadBytes = 1536;

// An exclusive commit depends on external state belonging only to the
// latest edit (for example TAKE's slot reservation and harmonic sidecar).
enum class Retention : uint8_t { Reversible, Exclusive };

enum class UndoResult : uint8_t {
  NothingToUndo = 0,
  KindMismatch,
  TargetUnavailable,
  ContextUnavailable,
  Expired,
  Restored,
};

template <typename T>
inline void exchangeFixedValue(T& live, T& retained) {
  static_assert(std::is_trivially_copyable<T>::value,
                "history exchange requires fixed trivially-copyable values");
  auto* lhs = reinterpret_cast<uint8_t*>(&live);
  auto* rhs = reinterpret_cast<uint8_t*>(&retained);
  for (std::size_t i = 0; i < sizeof(T); ++i) {
    const uint8_t value = lhs[i];
    lhs[i] = rhs[i];
    rhs[i] = value;
  }
}

class UndoOwner {
 public:
  UndoOwner() = default;
  UndoOwner(const UndoOwner&) = delete;
  UndoOwner& operator=(const UndoOwner&) = delete;

  static constexpr std::size_t payloadCapacity() { return kUndoPayloadBytes; }
  static constexpr uint8_t kDepth = 4;

  bool hasUndo() const { return count_ != 0; }
  UndoKind kind() const { return active().kind(); }
  uint16_t payloadSize() const { return active().payloadSize(); }
  uint32_t committedRevision() const { return committed_revision_; }
  bool nextIsRedo() const { return active().nextIsRedo(); }

  // Slots before the cursor contain before-images, those after it the
  // inverse images. The selected receipt stays on the last exchange so
  // existing direct toggle callers continue to see its inverse.
  uint8_t undoDepth() const {
    return count_ ? selected_ + (nextIsRedo() ? 0 : 1) : 0;
  }
  uint8_t redoDepth() const { return count_ - undoDepth(); }

  // Select the adjacent address *before* page dispatch. Neither selection
  // nor a failed page validation changes the cursor or consumes a receipt.
  bool selectHistory(bool redo) {
    const auto cursor = undoDepth();
    if (redo ? cursor == count_ : cursor == 0) return false;
    selected_ = redo ? cursor : cursor - 1;
    return true;
  }

  // A detached working slot is a barrier in either direction. Keep only
  // the contiguous history still reachable from the current position.
  // This path can run on a Song row boundary: scan at most four identity
  // bytes, without materializing any payload or shifting the remaining slots.
  template <typename Payload, std::size_t Offset>
  void invalidateTarget(UndoKind kind, uint8_t value) {
    const uint8_t cursor = undoDepth();
    uint8_t begin = 0, end = count_;
    for (uint8_t i = 0; i < count_; ++i) {
      if (!slot_[(first_ + i) % kDepth].template matchesByte<Payload, Offset>(kind, value))
        continue;
      if (i < cursor) begin = i + 1;
      else { end = i; break; }
    }
    if (begin == 0 && end == count_) return;
    if (begin == end) return clear();
    if (selected_ < begin) selected_ = begin;
    if (selected_ >= end) selected_ = end - 1;
    selected_ -= begin;
    first_ = (first_ + begin) % kDepth;
    count_ = end - begin;
  }

  void clear() {
    first_ = count_ = selected_ = 0;
    active().clear();
    retention_ = Retention::Reversible;
    committed_revision_ = 0;
  }

  // COMMIT entry point for already-prepared persistent edits.
  //
  // PREPARE must have completed all failure/no-op checks before this call. The
  // apply callback is therefore the bounded, synchronous, infallible commit
  // phase: it must not perform generation, filesystem/JSON work, waiting, or
  // unbounded allocation. One call represents one logical Scene mutation.
  //
  // Admission occurs before apply, so an oversized/invalid receipt leaves the
  // previous valid Undo and Scene revision untouched.
  template <typename Payload, typename ApplyFn>
  bool commitPrepared(UndoKind kind, const Payload& before, ApplyFn&& apply,
                      Retention retention = Retention::Reversible) {
    static_assert(std::is_trivially_copyable<Payload>::value,
                  "Undo payloads must remain trivially copyable fixed values");

    if (kind == UndoKind::None || sizeof(Payload) > kUndoPayloadBytes) {
      return false;
    }

    const GroovePuterState::SceneRevisionState revision_before =
        GroovePuterState::sceneRevisionSnapshot();

    // Publishing cannot fail after the identical admission check above. It is
    // done before the infallible commit callback so a successful persistent
    // write can never exist without its retained before-state receipt.
    append(kind, before, revision_before, retention);

    std::forward<ApplyFn>(apply)();
    completePersistentMutation();
    return true;
  }

  // Extend the current persistent edit without replacing its original receipt.
  // The caller must have completed all fallible preparation before this call.
  template <typename Payload, typename ApplyFn>
  bool amendPrepared(UndoKind expected_kind, ApplyFn&& apply) {
    static_assert(std::is_trivially_copyable<Payload>::value,
                  "Undo payloads must remain trivially copyable fixed values");
    if (expected_kind == UndoKind::None || !hasUndo() || redoDepth() != 0 ||
        active().kind() != expected_kind || active().payloadSize() != sizeof(Payload) ||
        sizeof(Payload) > kUndoPayloadBytes) return false;

    const GroovePuterState::SceneRevisionState current =
        GroovePuterState::sceneRevisionSnapshot();
    if (committed_revision_ == 0 ||
        current.currentRevision != committed_revision_) return false;
    Payload retained{};
    if (!active().read(expected_kind, retained)) return false;

    std::forward<ApplyFn>(apply)();
    completePersistentMutation();
    return true;
  }

  // Session-only Runtime Phrase uses the same bounded history but must not
  // manufacture persistent Scene dirt. Scene currentRevision is retained only
  // as an expiration token: any later persistent mutation invalidates this
  // runtime receipt. Revision zero is valid here because slot kind owns receipt
  // validity; unlike persistent commitPrepared(), no mutation is performed to
  // force the revision away from zero.
  template <typename Payload, typename ApplyFn>
  bool commitRuntimePrepared(UndoKind kind,
                             const Payload& before,
                             ApplyFn&& apply) {
    static_assert(std::is_trivially_copyable<Payload>::value,
                  "runtime Undo payloads must remain fixed values");

    if (kind != UndoKind::RuntimePhrase ||
        sizeof(Payload) > kUndoPayloadBytes) {
      return false;
    }

    const GroovePuterState::SceneRevisionState revision_before =
        GroovePuterState::sceneRevisionSnapshot();
    append(kind, before, revision_before, Retention::Reversible);

    // PREPARE/stale checks belong before this entry point. The callback is the
    // bounded, synchronous, infallible runtime commit and must not mutate Scene.
    std::forward<ApplyFn>(apply)();
    committed_revision_ = revision_before.currentRevision;
    return true;
  }

  // Receipt inspection stays typed and owned by the child that understands the
  // payload. Do not add scalar-returning peek helpers: values such as synth 0
  // are valid identities, not validity flags.
  template <typename Payload>
  bool read(UndoKind expected_kind, Payload& before) const {
    return active().read(expected_kind, before);
  }

  // User Undo restores the last committed persistent edit, not runtime
  // activation state. Validation must be read-only. restore() is the bounded,
  // synchronous, infallible restore phase after validation succeeds.
  template <typename Payload, typename ValidateFn, typename RestoreFn>
  UndoResult undoPrepared(UndoKind expected_kind,
                          ValidateFn&& validate,
                          RestoreFn&& restore) {
    if (!active().hasUndo()) return UndoResult::NothingToUndo;
    if (active().kind() != expected_kind) return UndoResult::KindMismatch;

    const GroovePuterState::SceneRevisionState current =
        GroovePuterState::sceneRevisionSnapshot();
    if (committed_revision_ == 0 || current.currentRevision != committed_revision_) {
      clear();
      return UndoResult::Expired;
    }

    Payload before{};
    if (!active().read(expected_kind, before)) return UndoResult::KindMismatch;
    if (!std::forward<ValidateFn>(validate)(before)) {
      return UndoResult::TargetUnavailable;
    }

    const GroovePuterState::SceneRevisionState revision_before =
        active().revisionBefore();
    std::forward<RestoreFn>(restore)(before);

    GroovePuterState::SceneRevisionState restored_revision = revision_before;
    // Save does not change currentRevision. If the committed edit itself became
    // the persisted baseline after this receipt was published, Undo restores
    // the older data but must remain dirty relative to that newer saved state.
    if (current.persistedRevision != revision_before.persistedRevision) {
      restored_revision.persistedRevision = current.persistedRevision;
    }
    GroovePuterState::restoreSceneRevision(restored_revision);
    clear();
    return UndoResult::Restored;
  }

  // Exchange just the selected receipt with the live state. Traversal does
  // not copy the ring or build a separate stack of inverse receipts.
  template <typename Payload, typename ValidateFn, typename ExchangeFn>
  UndoResult togglePrepared(UndoKind expected_kind,
                            ValidateFn&& validate,
                            ExchangeFn&& exchange) {
    static_assert(std::is_trivially_copyable<Payload>::value,
                  "Undo payloads must remain trivially copyable fixed values");
    if (!active().hasUndo()) return UndoResult::NothingToUndo;
    if (active().kind() != expected_kind) return UndoResult::KindMismatch;

    const GroovePuterState::SceneRevisionState current =
        GroovePuterState::sceneRevisionSnapshot();
    // Undo of the first edit restores the initial revision (zero). The
    // retained inverse is still valid until another persistent edit occurs.
    if ((!active().nextIsRedo() && committed_revision_ == 0) ||
        current.currentRevision != committed_revision_) {
      clear();
      return UndoResult::Expired;
    }

    Payload retained{};
    if (!active().read(expected_kind, retained)) return UndoResult::KindMismatch;
    if (!std::forward<ValidateFn>(validate)(retained)) {
      // Wrong owner context is not an Undo operation and must not consume the
      // retained pair. Let the application-level Ctrl+Z fallback report
      // UNDO/REDO: NOT HERE; navigation remains an explicit Esc action.
      return UndoResult::ContextUnavailable;
    }

    const bool was_redo = active().nextIsRedo();
    const GroovePuterState::SceneRevisionState target_revision =
        active().revisionBefore();
    std::forward<ExchangeFn>(exchange)(retained);

    GroovePuterState::SceneRevisionState restored_revision = target_revision;
    // The saved baseline belongs to the session, including across multiple
    // exchanges before or after Save. A receipt only restores the live side.
    restored_revision.persistedRevision = current.persistedRevision;
    GroovePuterState::restoreSceneRevision(restored_revision);

    // Same admitted payload size/kind, so publication cannot fail here. The
    // retained value now contains the state we just left and current is the
    // revision to restore on the inverse keypress.
    if (!active().publish(expected_kind, retained, current)) {
      clear();
      return UndoResult::Expired;
    }
    active().setNextIsRedo(!was_redo);
    committed_revision_ = restored_revision.currentRevision;
    return UndoResult::Restored;
  }

  // Runtime Phrase toggle deliberately does not restore or advance Scene
  // revision state. It only checks that the persistent revision has not moved
  // since the runtime receipt was published, then exchanges the retained
  // fixed-size state in the selected slot.
  template <typename Payload, typename ValidateFn, typename ExchangeFn>
  UndoResult toggleRuntimePrepared(UndoKind expected_kind,
                                   ValidateFn&& validate,
                                   ExchangeFn&& exchange) {
    static_assert(std::is_trivially_copyable<Payload>::value,
                  "runtime Undo payloads must remain fixed values");
    if (!active().hasUndo()) return UndoResult::NothingToUndo;
    if (expected_kind != UndoKind::RuntimePhrase ||
        active().kind() != expected_kind) {
      return UndoResult::KindMismatch;
    }

    const GroovePuterState::SceneRevisionState current =
        GroovePuterState::sceneRevisionSnapshot();
    if (current.currentRevision != committed_revision_) {
      clear();
      return UndoResult::Expired;
    }

    Payload retained{};
    if (!active().read(expected_kind, retained)) return UndoResult::KindMismatch;
    if (!std::forward<ValidateFn>(validate)(retained)) {
      return UndoResult::ContextUnavailable;
    }

    const bool was_redo = active().nextIsRedo();
    std::forward<ExchangeFn>(exchange)(retained);

    if (!active().publish(expected_kind, retained, current)) {
      clear();
      return UndoResult::Expired;
    }
    active().setNextIsRedo(!was_redo);
    committed_revision_ = current.currentRevision;
    return UndoResult::Restored;
  }

 private:
  using Slot = BoundedUndoSlot<kUndoPayloadBytes>;
  Slot& active() { return slot_[(first_ + selected_) % kDepth]; }
  const Slot& active() const { return slot_[(first_ + selected_) % kDepth]; }

  // Called only after admission. A foreign edit expires the entire chain.
  // Branching truncates the redo suffix. A full ring drops only its oldest
  // receipt, without moving any of the other payloads.
  template <typename Payload>
  void append(UndoKind kind, const Payload& before,
              const GroovePuterState::SceneRevisionState& revision, Retention retention) {
    if (revision.currentRevision != committed_revision_ ||
        retention == Retention::Exclusive || retention_ == Retention::Exclusive) clear();
    retention_ = retention;
    count_ = undoDepth();
    if (count_ == kDepth) {
      first_ = (first_ + 1) % kDepth;
      --count_;
    }
    selected_ = count_++;
    active().publish(kind, before, revision);
  }

  void completePersistentMutation() {
    GroovePuterState::markSceneMutated();
    committed_revision_ =
        GroovePuterState::sceneRevisionSnapshot().currentRevision;
  }

  BoundedUndoSlot<kUndoPayloadBytes> slot_[kDepth]{};
  uint32_t committed_revision_{0};
  uint8_t first_{0}, count_{0}, selected_{0};
  Retention retention_{Retention::Reversible};
};

inline UndoOwner& undoOwner() {
  static UndoOwner owner{};
  return owner;
}

static_assert(sizeof(UndoOwner) <= 6200,
              "four-level Undo owner exceeded its fixed DRAM budget");

}  // namespace GroovePuterUndo

#endif  // GROOVEPUTER_STATE_UNDO_OWNER_H
