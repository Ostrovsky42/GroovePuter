#pragma once

#include "midi_realtime_word.h"

namespace GroovePuterMidi {

struct ClockSnapshot {
    uint32_t planned{}, sent{}, usbSent{}, stale{}, rejected{}, queueFull{},
             cancelled{}, worstLateUs{};
};

enum class ClockResult { Sent, Stale, Rejected, Cancelled };

// Last locally published Start or Continue. Stop leaves the take visible,
// including its final discarded in-flight pulse. Each word has one writer:
// AudioTask owns the plan, MidiDispatchTask owns the result. No locks or
// cross-core counter resets. During Play a planned pulse may still be pending.
class ClockDiagnostics {
public:
    void begin(uint32_t generation) {
        planned_.storeRelaxed(0);
        queueFull_.storeRelaxed(0);
        generation_.storeRelease(generation);
    }

    void plan(bool queued) {
        planned_.incrementRelaxed();
        if (!queued) queueFull_.incrementRelaxed();
    }

    void late(uint32_t generation, uint32_t us) {
        if (prepare(generation) && us > worstLateUs_.loadRelaxed())
            worstLateUs_.storeRelaxed(us);
    }

    void complete(uint32_t generation, ClockResult outcome, bool usb = false) {
        if (!prepare(generation)) return;
        switch (outcome) {
            case ClockResult::Sent:
                sent_.incrementRelaxed();
                if (usb) usbSent_.incrementRelaxed();
                break;
            case ClockResult::Stale: stale_.incrementRelaxed(); break;
            case ClockResult::Rejected: rejected_.incrementRelaxed(); break;
            case ClockResult::Cancelled: cancelled_.incrementRelaxed(); break;
        }
    }

    ClockSnapshot snapshot() const {
        const auto generation = generation_.loadAcquire();
        ClockSnapshot out{};
        out.planned = planned_.loadRelaxed();
        out.queueFull = queueFull_.loadRelaxed();
        if (generation == dispatchGeneration_.loadAcquire()) {
            out.sent = sent_.loadRelaxed();
            out.usbSent = usbSent_.loadRelaxed();
            out.stale = stale_.loadRelaxed();
            out.rejected = rejected_.loadRelaxed();
            out.cancelled = cancelled_.loadRelaxed();
            out.worstLateUs = worstLateUs_.loadRelaxed();
        }
        return generation == generation_.loadAcquire() ? out : ClockSnapshot{};
    }

private:
    bool prepare(uint32_t generation) {
        if (generation != generation_.loadAcquire()) return false;
        if (generation != dispatchGeneration_.loadRelaxed()) {
            sent_.storeRelaxed(0);
            usbSent_.storeRelaxed(0);
            stale_.storeRelaxed(0);
            rejected_.storeRelaxed(0);
            cancelled_.storeRelaxed(0);
            worstLateUs_.storeRelaxed(0);
            dispatchGeneration_.storeRelease(generation);
        }
        return true;
    }

    MidiRealtimeWord generation_, planned_, queueFull_;
    MidiRealtimeWord dispatchGeneration_, sent_, usbSent_, stale_, rejected_,
                     cancelled_, worstLateUs_;
};

inline ClockDiagnostics& clockDiagnostics() {
    static ClockDiagnostics instance;
    return instance;
}

}  // namespace GroovePuterMidi
