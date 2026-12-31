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
  UndoResult result = UndoResult::ContextUnavailable;
  guard([&] {
    auto* live = writableDxMelody(scene);
    if (!live) return;
    result = undoOwner().togglePrepared<DxMelodyUndoPayload>(
        UndoKind::DxMelody,
        [&](const auto& old) { return old.slot == scene.dx.selected; },
        [&](auto& old) {
          exchangeFixedValue(*live, old.before);
          const bool wasEnabled = scene.dxMelodyActive();
          if (wasEnabled != old.enabled) scene.dxMelodies.enabled ^= 1u << old.slot;
          old.enabled = wasEnabled;
        });
  });
  return result;
}
}  // namespace GroovePuterUndo

#endif  // GROOVEPUTER_SRC_STATE_DX_MELODY_EDIT_H
