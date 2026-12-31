#pragma once
#ifndef GROOVEPUTER_LOOPER_MELODY_EXPORT_H
#define GROOVEPUTER_LOOPER_MELODY_EXPORT_H

#include <cstdint>

#include "looper_layer.h"
#include "src/phrase/runtime_phrase_edit.h"
#include "src/phrase/runtime_synth_events.h"

// LOOPER > MELODY: the loop as a Working Melody, played as it was played.
// Pure and allocation-free (the caller owns the 1284-byte buffer); main loop
// only. No Smart Play, no chord or arpeggio conversion: the pitch is the
// recorded pitch, the length is the recorded length cut at the pass end.
//
// Map 6 loop ticks per step to 24 Melody ticks. Preserve gate lengths,
// including the last fractional step. No implicit 1/16 quantisation.
//
// Skipped: pending pickups, SHADOW notes (hidden by the last undo unit), held notes (length 0:
// the person is still holding them), layers in muteMask (bit l = layer l).
// A note of one pitch is cut where the same pitch starts again on a later
// tick (as the loop itself plays it). Simultaneous unisons export once.
// Notes of different pitches may overlap (the Melody plays them as a chord).
//
// Melody tick grid: 24 ticks per sixteenth step, 384 per bar, 16 subticks per
// tick, so one step is 384 subticks.
namespace GroovePuterLooper {

enum class MelodyExportResult : uint8_t {
    Ok = 0,
    Empty,     // no sounding note in the unmuted layers
    Overflow,  // more notes than the Melody holds
    Invalid,   // the Melody did not validate
    BadArgs,   // bars not 1/2/4/8 or passSteps != bars * 16
};

constexpr uint8_t kMelodyTicksPerStep = PhraseRuntime::kTicksPerBar / kStepsPerBar;  // 24

static_assert(kMelodyTicksPerStep % kTicksPerStep == 0, "loop ticks must map exactly");
constexpr uint16_t kMelodyTicksPerLoopTick = kMelodyTicksPerStep / kTicksPerStep;

namespace detail {
inline bool melodyExports(const LoopNote& n, uint8_t passSteps, uint8_t muteMask) {
    return !n.shadow() && !n.pickup() && !n.held() && n.onsetTicks() < passSteps * kTicksPerStep &&
           (muteMask & (1u << n.layer())) == 0;
}
}  // namespace detail

inline MelodyExportResult loopToMelody(
        const LoopLayer& layer, uint8_t passSteps, uint8_t bars, uint8_t muteMask,
        PhraseRuntime::RuntimeSynthEventBuffer& out,
        uint16_t maxEvents = PhraseRuntime::kMaxSynthEvents) {
    out = PhraseRuntime::RuntimeSynthEventBuffer{};
    const uint16_t lengthTicks = RuntimePhraseEdit::lengthTicksForBars(bars);
    if (lengthTicks == 0 || passSteps != bars * kStepsPerBar || passSteps > kMaxLoopSteps)
        return MelodyExportResult::BadArgs;
    out.lengthTicks = lengthTicks;
    if (maxEvents > PhraseRuntime::kMaxSynthEvents) maxEvents = PhraseRuntime::kMaxSynthEvents;

    // Sort byte-sized pool indices only when the recording is out of order.
    // Two stable 5-bit passes cover every onset, including 8-bar triplets.
    static_assert(kMaxLoopSteps * kTicksPerStep <= 1024, "loop onset exceeds 10 bits");
    static_assert(PhraseRuntime::kMaxSynthEvents <= 255, "event index plus one must fit");
    uint8_t indices[kLoopCapacity];
    uint8_t count = 0;
    bool sorted = true;
    uint16_t previous = 0;
    for (uint8_t i = 0; i < layer.slotCount(); ++i) {
        const LoopNote& n = layer.note(i);
        if (!detail::melodyExports(n, passSteps, muteMask)) continue;
        const uint16_t start = layer.projectedOnset(n, passSteps);
        sorted &= previous <= start;
        previous = start;
        indices[count++] = i;
    }
    if (!sorted) {
        uint8_t scratch[kLoopCapacity];
        auto pass = [&](const uint8_t* from, uint8_t* to, unsigned shift) {
            uint8_t positions[32]{};
            auto bucket = [&](uint8_t i) { return (layer.projectedOnset(layer.note(i), passSteps) >> shift) & 31u; };
            for (uint8_t i = 0; i < count; ++i) ++positions[bucket(from[i])];
            uint8_t offset = 0;
            for (auto& pos : positions) {
                const auto size = pos;
                pos = offset;
                offset += size;
            }
            for (uint8_t i = 0; i < count; ++i) to[positions[bucket(from[i])]++] = from[i];
        };
        pass(indices, scratch, 0);
        pass(scratch, indices, 5);
    }

    uint8_t lastByPitch[128]{};  // one-based index, zero means no previous attack
    const uint16_t passTicks = static_cast<uint16_t>(passSteps * kTicksPerStep);
    for (uint8_t i = 0; i < count; ++i) {
        const LoopNote& n = layer.note(indices[i]);
        const uint16_t onset = layer.projectedOnset(n, passSteps);
        const uint8_t pitch = n.note();
        const uint16_t startTick = static_cast<uint16_t>(onset * kMelodyTicksPerLoopTick);

        if (lastByPitch[pitch]) {
            auto& prior = out.events[lastByPitch[pitch] - 1u];
            if (prior.startTick == startTick) continue;
            const uint16_t gap = (startTick - prior.startTick) * PhraseRuntime::kSubticksPerTick;
            if (prior.durationSubticks > gap) prior.durationSubticks = gap;
        }
        const uint16_t room = passTicks - onset;
        const uint16_t ticks = n.lengthTicks() == LoopNote::kLengthToEnd || n.lengthTicks() > room
            ? room : n.lengthTicks();
        if (out.count >= maxEvents) {
            out = PhraseRuntime::RuntimeSynthEventBuffer{};
            return MelodyExportResult::Overflow;
        }
        PhraseRuntime::RuntimeSynthEvent& event = out.events[out.count++];
        lastByPitch[pitch] = static_cast<uint8_t>(out.count);
        event.startTick = startTick;
        event.durationSubticks = static_cast<uint16_t>(
            ticks * kMelodyTicksPerLoopTick * PhraseRuntime::kSubticksPerTick);
        event.note = pitch;
        event.velocity = n.velocity() == 0 ? uint8_t{1} : n.velocity();
        event.probability = 100;
        event.flags = 0;
    }

    if (out.count == 0) {
        out = PhraseRuntime::RuntimeSynthEventBuffer{};
        out.lengthTicks = lengthTicks;
        return MelodyExportResult::Empty;
    }
    if (!RuntimePhraseEdit::validate(out)) {
        out = PhraseRuntime::RuntimeSynthEventBuffer{};
        return MelodyExportResult::Invalid;
    }
    return MelodyExportResult::Ok;
}

}  // namespace GroovePuterLooper

#endif  // GROOVEPUTER_LOOPER_MELODY_EXPORT_H
