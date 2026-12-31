#pragma once

#include <memory>
#include <new>
#include "src/dsp/miniacid_engine.h"
#include "src/state/dx_melody_edit.h"
#include "src/state/undo_receipts.h"

namespace GroovePuterLooper {
using TakeBuffer = PhraseRuntime::RuntimeSynthEventBuffer;

// Build in scratch. Drums store a single hit per lane and sixteenth, with
// a signed tick offset. Never partially overwrite a pattern on collision.
inline bool makeDrumTake(const TakeBuffer& take, DrumPatternSet& scratch) {
    if (!take.count || take.lengthTicks != PhraseRuntime::kTicksPerBar) return false;
    scratch = DrumPatternSet{};
    scratch.groove = {0.0f, 0.0f};  // the performance already includes its swing
    for (uint16_t i = 0; i < take.count; ++i) {
        const auto& event = take.events[i];
        if (event.note >= DrumPatternSet::kVoices || event.startTick >= take.lengthTicks) return false;
        auto& step = scratch.voices[event.note].steps[event.startTick / 24];
        if (step.hit) return false;
        step.hit = true;
        step.timing = static_cast<int8_t>(event.startTick % 24);
        step.velocity = event.velocity;
    }
    return true;
}

inline int drumSlot(const SceneManager& manager) {
    return songPatternFromPageBankIndex(manager.currentPageIndex(),
        manager.getCurrentBankIndex(0), manager.getCurrentDrumPatternIndex());
}

template<class Guard>
bool keepDrumTake(SceneManager& manager, int expectedSlot, const DrumPatternSet& take, Guard guard) {
    using namespace GroovePuterUndo;
    std::unique_ptr<DrumPatternUndoPayload> before(new (std::nothrow) DrumPatternUndoPayload());
    if (!before) return false;
    bool done = false;
    guard([&] {
        if (drumSlot(manager) != expectedSlot || !captureCurrentDrumPatternUndo(manager, *before)) return;
        auto& dest = manager.currentScene().drumBanks[before->bankIndex].patterns[before->patternIndex];
        done = undoOwner().commitPrepared(UndoKind::Pattern, *before, [&] { dest = take; });
    });
    return done;
}

template<class Guard>
bool keepDxTake(MiniAcid& engine, unsigned slot, std::unique_ptr<TakeBuffer> take, Guard guard) {
    using namespace GroovePuterUndo;
    if (slot >= 16 || !take || !RuntimePhraseEdit::validate(*take)) return false;
    std::unique_ptr<DxMelodyUndoPayload> before(new (std::nothrow) DxMelodyUndoPayload());
    if (!before) return false;
    std::shared_ptr<TakeBuffer> next(std::move(take));
    bool done = false;
    guard([&] {
        auto& scene = engine.sceneManager().currentScene();
        if (scene.dx.selected != slot || engine.isPageLoading()) return;
        auto& live = scene.dxMelodies.slots[slot];
        before->slot = static_cast<uint8_t>(slot);
        before->enabled = scene.dxMelodyActive();
        before->present = bool(live);
        if (live) before->before = *live;
        done = undoOwner().commitPrepared(UndoKind::DxMelody, *before, [&] {
            live.swap(next);
            engine.setDxMelodyActive(true);
        });
    });
    return done;
}
}  // namespace GroovePuterLooper
