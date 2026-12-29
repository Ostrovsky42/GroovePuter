#pragma once
#ifndef GROOVEPUTER_TRANSPORT_CLOCK_RUNTIME_H
#define GROOVEPUTER_TRANSPORT_CLOCK_RUNTIME_H

#include <cmath>
#include <cstdint>
#include <limits>

#include "external_midi_clock_tracker.h"
#include "midi_realtime_word.h"
#include "transport_clock_source.h"

namespace GroovePuterMidi {

struct TransportClockRuntimeSnapshot {
    TransportClockSource source{TransportClockSource::GroovePuterInternal};
    ExternalClockLockState externalState{ExternalClockLockState::Waiting};
    bool externalFollowEnabled{true};
    bool externalRunning{false};
    bool externalTempoValid{false};
    // The displayed BPM is the actual external source tempo. The small local PLL
    // trim is exposed separately as a phase correction diagnostic.
    uint32_t externalBpmQ16{0};
    int32_t externalPhaseErrorQ16{0};
    int32_t externalPhaseCorrectionQ16{0};
    uint32_t externalEpoch{0};
    uint32_t externalPulseCount{0};
    uint32_t externalFailureCount{0};

    double externalBpm() const {
        return static_cast<double>(externalBpmQ16) / 65536.0;
    }

    double externalPhaseErrorSteps() const {
        return static_cast<double>(externalPhaseErrorQ16) / 65536.0;
    }

    double externalPhaseCorrectionSteps() const {
        return static_cast<double>(externalPhaseCorrectionQ16) / 65536.0;
    }
};

using TransportClockControlChangedCallback = void (*)(
    TransportClockSource source,
    bool externalFollowEnabled);

class TransportClockRuntime {
public:
    TransportClockSource source() const {
        return normalizeTransportClockSource(
            static_cast<uint8_t>(source_.loadAcquire()));
    }

    void setSource(TransportClockSource source) {
        const TransportClockSource normalized = normalizeTransportClockSource(
            static_cast<uint8_t>(source));
        if (normalized == this->source()) return;
        source_.storeRelease(static_cast<uint32_t>(normalized));
        notifyControlChanged();
    }

    TransportClockSource toggleSource() {
        const auto next = nextTransportClockSource(source());
        setSource(next);
        return next;
    }

    // Zero-initialized runtime state intentionally means FOLLOW ON. This keeps
    // the common path usable without static initialization order dependencies.
    bool externalFollowEnabled() const {
        return externalFollowDisabled_.loadAcquire() == 0u;
    }

    void setExternalFollowEnabled(bool enabled) {
        if (enabled == externalFollowEnabled()) return;
        externalFollowDisabled_.storeRelease(enabled ? 0u : 1u);
        notifyControlChanged();
    }

    bool toggleExternalFollowEnabled() {
        const bool enabled = !externalFollowEnabled();
        setExternalFollowEnabled(enabled);
        return enabled;
    }

    // While following, the master owns Start/Stop; Space only silences
    // GroovePuter (audio and its MIDI notes) and keeps it in phase. Runtime
    // only: never persisted, and it does not notify the settings callback.
    bool followOutputMuted() const {
        return followOutputMuted_.loadAcquire() != 0u;
    }

    void setFollowOutputMuted(bool muted) {
        followOutputMuted_.storeRelease(muted ? 1u : 0u);
    }

    // Runtime only, never persisted. A SEQTRAK rhythm audition plays notes
    // without owning the SEQTRAK transport: while this is set the audio task
    // publishes no outbound Start, Stop, Continue or Clock. Set and cleared by
    // the audition session, under the audio guard, around MiniAcid start/stop.
    bool outboundTransportSuppressed() const {
        return outboundSuppressed_.loadAcquire() != 0u;
    }

    void setOutboundTransportSuppressed(bool suppressed) {
        outboundSuppressed_.storeRelease(suppressed ? 1u : 0u);
    }

    // Applies decoded settings before registering the persistence callback.
    // This avoids rewriting NVS merely because a record was loaded or migrated.
    void applyPersistedControl(TransportClockSource source,
                               bool externalFollowEnabled) {
        source_.storeRelease(static_cast<uint32_t>(
            normalizeTransportClockSource(static_cast<uint8_t>(source))));
        externalFollowDisabled_.storeRelease(
            externalFollowEnabled ? 0u : 1u);
    }

    void setControlChangedCallback(
            TransportClockControlChangedCallback callback) {
        controlChangedCallback_ = callback;
    }

    void publishExternalEstimate(TransportClockSource blockSource,
                                 const ExternalClockEstimate& estimate,
                                 uint32_t failureCount) {
        const uint32_t version = version_.loadRelaxed();
        version_.storeRelease(version + 1u);
        estimateSource_.storeRelaxed(static_cast<uint32_t>(blockSource));
        externalState_.storeRelaxed(static_cast<uint32_t>(estimate.state));
        externalRunning_.storeRelaxed(estimate.transportRunning ? 1u : 0u);
        externalTempoValid_.storeRelaxed(estimate.validTempo ? 1u : 0u);
        externalBpmQ16_.storeRelaxed(
            estimate.sourceBpmQ16 != 0 ? estimate.sourceBpmQ16
                                       : estimate.bpmQ16);
        externalPhaseErrorQ16_.storeRelaxed(
            static_cast<uint32_t>(toSignedQ16(estimate.phaseErrorSteps)));
        externalPhaseCorrectionQ16_.storeRelaxed(
            static_cast<uint32_t>(toSignedQ16(
                estimate.phaseCorrectionSteps)));
        externalEpoch_.storeRelaxed(estimate.transportEpoch);
        externalPulseCount_.storeRelaxed(
            static_cast<uint32_t>(estimate.pulseCount));
        externalFailureCount_.storeRelaxed(failureCount);
        version_.storeRelease(version + 2u);
    }

    bool trySnapshot(TransportClockRuntimeSnapshot& out) const {
        for (int attempt = 0; attempt < 4; ++attempt) {
            const uint32_t before = version_.loadAcquire();
            if (before & 1u) continue;
            out.source = source();
            out.externalFollowEnabled = externalFollowEnabled();
            const auto measured = static_cast<TransportClockSource>(estimateSource_.loadRelaxed());
            out.externalState = static_cast<ExternalClockLockState>(
                externalState_.loadRelaxed());
            out.externalRunning = externalRunning_.loadRelaxed() != 0u;
            out.externalTempoValid =
                externalTempoValid_.loadRelaxed() != 0u;
            out.externalBpmQ16 = externalBpmQ16_.loadRelaxed();
            out.externalPhaseErrorQ16 = static_cast<int32_t>(
                externalPhaseErrorQ16_.loadRelaxed());
            out.externalPhaseCorrectionQ16 = static_cast<int32_t>(
                externalPhaseCorrectionQ16_.loadRelaxed());
            out.externalEpoch = externalEpoch_.loadRelaxed();
            out.externalPulseCount = externalPulseCount_.loadRelaxed();
            out.externalFailureCount = externalFailureCount_.loadRelaxed();
            const uint32_t after = version_.loadAcquire();
            if (before != after || (after & 1u)) continue;
            if (measured != out.source) {
                // Until the first estimate from the new port is ready, expose
                // only the selected controls. Never relabel the old lock.
                out = TransportClockRuntimeSnapshot{out.source,
                    ExternalClockLockState::Waiting, out.externalFollowEnabled};
            }
            return true;
        }
        return false;
    }

    TransportClockRuntimeSnapshot snapshot() const {
        TransportClockRuntimeSnapshot out{};
        if (!trySnapshot(out)) {
            out = {};
            out.source = source();
            out.externalFollowEnabled = externalFollowEnabled();
        }
        return out;
    }

private:
    static int32_t toSignedQ16(double value) {
        const double scaled = value * 65536.0;
        if (scaled >= static_cast<double>(
                std::numeric_limits<int32_t>::max())) {
            return std::numeric_limits<int32_t>::max();
        }
        if (scaled <= static_cast<double>(
                std::numeric_limits<int32_t>::min())) {
            return std::numeric_limits<int32_t>::min();
        }
        return static_cast<int32_t>(std::llround(scaled));
    }

    void notifyControlChanged() {
        if (controlChangedCallback_ != nullptr) {
            controlChangedCallback_(source(), externalFollowEnabled());
        }
    }

    MidiRealtimeWord source_;
    MidiRealtimeWord externalFollowDisabled_;
    MidiRealtimeWord followOutputMuted_;
    MidiRealtimeWord outboundSuppressed_;
    MidiRealtimeWord version_;
    MidiRealtimeWord estimateSource_;
    MidiRealtimeWord externalState_;
    MidiRealtimeWord externalRunning_;
    MidiRealtimeWord externalTempoValid_;
    MidiRealtimeWord externalBpmQ16_;
    MidiRealtimeWord externalPhaseErrorQ16_;
    MidiRealtimeWord externalPhaseCorrectionQ16_;
    MidiRealtimeWord externalEpoch_;
    MidiRealtimeWord externalPulseCount_;
    MidiRealtimeWord externalFailureCount_;
    TransportClockControlChangedCallback controlChangedCallback_{nullptr};
};

inline TransportClockRuntime& transportClockRuntime() {
    static TransportClockRuntime runtime;
    return runtime;
}

// While GroovePuter follows incoming MIDI Clock, Start/Stop belong to the
// clock source. A local Play would restart the engine (all-notes-off) and run
// it on a transport the follower does not own.
inline bool externalClockOwnsTransport() {
    const TransportClockRuntime& runtime = transportClockRuntime();
    return isExternalClockSource(runtime.source()) &&
           runtime.externalFollowEnabled();
}

// What the audio task asks before publishing Start/Stop/Clock to MIDI OUT:
// the clock source publishes, and no rhythm audition holds the transport.
inline bool publishesOutboundTransport(bool sourcePublishes) {
    return sourcePublishes && !transportClockRuntime().outboundTransportSuppressed();
}
inline bool publishesOutboundTransport(TransportClockSource source) {
    return publishesOutboundTransport(transportClockSourcePublishesOutboundClock(source));
}

// The mute takes effect only while GroovePuter actually follows; leaving MIDI
// IN therefore restores sound without anyone having to remember the flag.
inline bool followOutputSilenced() {
    return externalClockOwnsTransport() &&
           transportClockRuntime().followOutputMuted();
}

// Space while following: silence or restore GroovePuter. Returns the toast.
inline const char* toggleFollowOutputMute() {
    TransportClockRuntime& runtime = transportClockRuntime();
    const bool muted = !runtime.followOutputMuted();
    runtime.setFollowOutputMuted(muted);
    return muted ? "GP MUTED / SPACE: SOUND" : "GP SOUND ON";
}

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_TRANSPORT_CLOCK_RUNTIME_H
