#pragma once
#ifndef GROOVEPUTER_SRC_STATE_DX_MELODY_EDIT_H
#define GROOVEPUTER_SRC_STATE_DX_MELODY_EDIT_H
#include "undo_owner.h"
#include "../phrase/runtime_phrase_edit.h"

// The same note operations as A/B, committed directly to the project bank.
// No second Working/Next pair or voice-bound 303 state is needed by DX.
namespace GroovePuterUndo {
struct DxMelodyUndoPayload {
  DxMelodyBank::Buffer before;
  uint8_t slot;
  bool enabled{true};
  bool present{true};  // An empty saved Melody is distinct from an unused slot.
};

inline DxMelodyBank::Buffer* writableDxMelody(Scene& scene) {
  if (scene.dx.selected >= 16) return nullptr;
  auto& held = scene.dxMelodies.slots[scene.dx.selected];
  if (!held) return nullptr;
  if (held.use_count() != 1) {
    auto* copy = new (std::nothrow) DxMelodyBank::Buffer(*held);
    if (!copy) return nullptr;
    held.reset(copy);
  }
  return held.get();
}

template <typename Guard>
bool commitDxMelody(Scene& scene, const DxMelodyBank::Buffer& before,
                    const DxMelodyBank::Buffer& after, Guard guard) {
  if (!scene.dxMelodyActive() || !RuntimePhraseEdit::validate(after)) return false;
  bool committed = false;
  guard([&] {
    auto* live = writableDxMelody(scene);
    if (!live || !RuntimePhraseEdit::same(*live, before)) return;
    const DxMelodyUndoPayload receipt{before, scene.dx.selected};
    committed = undoOwner().commitPrepared(UndoKind::DxMelody, receipt, [&] { *live = after; });
  });
  return committed;
}

template <typename Guard>
UndoResult toggleDxMelodyUndo(Scene& scene, Guard guard) {
  const auto slot = scene.dx.selected;
  if (slot >= 16) return UndoResult::ContextUnavailable;
  auto& live = scene.dxMelodies.slots[slot];
  // Prepare Redo from an absent slot, or a private copy for a shared slot,
  // before taking the audio guard. Release detached buffers after the guard.
  std::shared_ptr<DxMelodyBank::Buffer> next, retired;
  if (!live || live.use_count() > 1) {
    try {
      next = std::make_shared<DxMelodyBank::Buffer>();
    } catch (const std::bad_alloc&) {
      return UndoResult::TargetUnavailable;
    }
  }
  UndoResult result = UndoResult::ContextUnavailable;
  guard([&] {
    result = undoOwner().togglePrepared<DxMelodyUndoPayload>(
        UndoKind::DxMelody,
        [&](const auto& old) {
          return old.slot == slot && slot == scene.dx.selected &&
                 (old.present ? (live.use_count() == 1 || next) : bool(live));
        },
        [&](auto& old) {
          const bool wasEnabled = scene.dxMelodyActive();
          const bool wasPresent = bool(live);
          if (old.present && live.use_count() == 1) {
            exchangeFixedValue(*live, old.before);
          } else {
            if (old.present) *next = old.before;
            if (live) old.before = *live;
            retired.swap(live);
            if (old.present) live.swap(next);
          }
          if (wasEnabled != old.enabled) scene.dxMelodies.enabled ^= 1u << slot;
          old.enabled = wasEnabled;
          old.present = wasPresent;
        });
  });
  return result;
}
}  // namespace GroovePuterUndo

#endif  // GROOVEPUTER_SRC_STATE_DX_MELODY_EDIT_H
