#pragma once

#include "effect_layers.h"
#include "usb_midi_output.h"
#include "src/performance/performance_macro_cc.h"
#ifdef GROOVEPUTER_TILT
#include "src/input/tilt_axis.h"
#endif

namespace GroovePuterMidi {

// One input snapshot per dispatch pass, even when the first voice rotates.
// Offsets only affect outgoing levels. Each voice owns its held values, sweep
// and pending returns, including while the receiver refuses writes.
struct SynthCcLayers {
    GroovePuterPerformance::Macros::State macros = GroovePuterPerformance::Macros::unpackState(
        GroovePuterPerformance::MacroCc::gPublishedMacroState.load(std::memory_order_acquire));
    GroovePuterPerformance::MacroCc::Link link = static_cast<GroovePuterPerformance::MacroCc::Link>(
        GroovePuterPerformance::MacroCc::gLinkMode);
#ifdef GROOVEPUTER_TILT
    uint32_t tilt = GroovePuterTilt::gWord.loadAcquire();
    uint8_t axes[3] = {GroovePuterTilt::gAxisChoice[0], GroovePuterTilt::gAxisChoice[1],
                       GroovePuterTilt::gAxisChoice[2]};
#endif

    uint8_t apply(const UsbMidiOutput& output, uint8_t voice, CutoffVoice& control,
                  CutoffVoice::Level (&levels)[kControllerCount], uint16_t& pending) const {
        uint8_t count = control.levels(levels);
#ifdef GROOVEPUTER_TILT
        const bool tilted = GroovePuterTilt::wordTargetsVoice(tilt, voice);
#else
        constexpr bool tilted = false;
#endif
        if (voice == kDxControlVoice) {
            if (!count && !tilted && !pending) return 0;
            if (!output.hasDxControllerRoute()) return 0;
        }
        // CC LINK belongs to the A/B performance pair, even in its ALL mode.
        const bool linked = voice < kDxControlVoice && link != GroovePuterPerformance::MacroCc::Link::Off;
        if (!tilted && !pending && !linked) return count;

        int sums[kControllerCount]{};
        if (linked) {
            GroovePuterPerformance::MacroCc::offsetsFor(macros, link, voice, sums);
        }
#ifdef GROOVEPUTER_TILT
        if (tilted) {
            using namespace GroovePuterTilt;
            static_assert(kControllers[tiltControllerIndex(1)].number == 74 &&
                          kControllers[tiltControllerIndex(2)].number == 91 &&
                          kControllers[tiltControllerIndex(3)].number == 94 &&
                          kControllers[tiltControllerIndex(5)].number == 73 &&
                          kControllers[tiltControllerIndex(6)].number == 75 &&
                          kControllers[tiltControllerIndex(7)].number == 7 &&
                          kControllers[tiltControllerIndex(8)].number == 10,
                          "Saved TILT assignments must keep their CC numbers");
            const int offsets[] = {wordX(tilt), wordY(tilt), wordZ(tilt)};
            for (uint8_t axis = 0; axis < 3; ++axis) {
                const int index = tiltControllerIndex(axes[axis]);
                if (index < 0) continue;
                const auto cc = kControllers[index].number;
                if (cc == 91 || cc == 94) control.setDefault(index, 0);
                if (cc == 7) control.setDefault(index, 70);
                sums[index] += offsets[axis];
            }
        }
#endif
        for (uint8_t index = 0; index < kControllerCount; ++index) {
            const uint16_t bit = static_cast<uint16_t>(1u << index);
            const bool wasPending = (pending & bit) != 0u;
            if (sums[index] == 0 && !wasPending) continue;
            const CutoffController& info = kControllers[index];
            CutoffVoice::Level level{};
            const bool baseKnown = control.levelFor(index, level);
            // EXPRESSION rests at 127 when nothing was set; the others follow the layer rules.
            const int fallback = index == GroovePuterPerformance::MacroCc::kIndexExpr ? 127 : -1;
            const LayerStep step = composeLayer(
                info.kind, baseKnown, level.value, info.minValue, sums[index], wasPending, fallback);
            if (step.dropPending) pending = static_cast<uint16_t>(pending & ~bit);
            if (!step.send) continue;
            // Replace a selected/sweeping level or add a separate layered CC.
            uint8_t i = 0;
            while (i < count && levels[i].index != index) ++i;
            const uint8_t value = clampForController(index, step.value);
            levels[i] = {index, value};  // at most one level per controller
            if (i == count) ++count;
            if (sums[index] != 0) pending = static_cast<uint16_t>(pending | bit);
            if (step.returnsToBase && output.cutoffDelivered(voice, info.number, value)) {
                pending = static_cast<uint16_t>(pending & ~bit);
            }
        }
        return count;
    }
};

}  // namespace GroovePuterMidi
