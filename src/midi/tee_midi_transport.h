#pragma once
#ifndef GROOVEPUTER_TEE_MIDI_TRANSPORT_H
#define GROOVEPUTER_TEE_MIDI_TRANSPORT_H

#include <cstdint>

#include "midi_transport.h"

namespace GroovePuterMidi {

// Sends one MIDI stream to two wires while keeping a single musical owner.
// The primary (USB) owns retry semantics while healthy. A stalled primary may
// be demoted so a live DIN secondary can continue, but any cleanup accepted
// only by DIN creates primary cleanup debt. USB cannot regain authority until
// that debt has been closed on USB itself.
//
// Either wire can be switched off (PROJECT -> MIDI OUT). A switched-off wire is
// invisible to the musical owner: nothing is sent to it, its rejections cannot
// be observed, and mounted()/linkKind() describe only the wires that are on.
// Switching the primary off leaves notes it may still be sounding, so the tee
// queues a channel-wide all-notes-off for it (servicePrimaryDisablePanic()); the
// secondary owns its own equivalent (CardputerUartMidiTransport panics).
class TeeMidiTransport final : public IMidiTransport {
public:
    static constexpr uint32_t kPrimaryStallRejects = 64;
    static constexpr uint8_t kRecoveryAllNotesOffController = 123;
    // Failed passes after which the switched-off primary's all-notes-off is
    // abandoned. The caller paces the passes (the dispatcher uses the SMF
    // cleanup cadence), so this bounds a host that never reads the endpoint.
    static constexpr uint8_t kPrimaryDisablePanicAttemptLimit = 32;

    struct Diagnostics {
        uint32_t secondaryRejected{0};
        uint32_t secondaryOnlyDelivered{0};
        uint32_t secondarySkipped{0};
        uint32_t primaryConsecutiveRejects{0};
        uint32_t primaryStallDemotions{0};
        uint32_t primaryRecoveryCleanups{0};
        uint32_t primaryRecoveryCleanupRejects{0};
        uint32_t primaryDisablePanicsSent{0};
        uint32_t primaryDisablePanicsAbandoned{0};
    };

    TeeMidiTransport(IMidiTransport& primary, IMidiTransport& secondary)
        : primary_(primary), secondary_(secondary) {}

    void setSecondaryEnabled(bool enabled) {
        // A receiver that comes back on has not seen controller levels sent
        // while it was off.
        if (enabled && !secondaryEnabled_) ++primaryControllerStateEpoch_;
        secondaryEnabled_ = enabled;
    }
    bool secondaryEnabled() const { return secondaryEnabled_; }

    // Single writer: the task that also calls dispatch (the MIDI dispatcher).
    // `panicOnDisable` is false only before anything has been sent (boot).
    void setPrimaryEnabled(bool enabled, bool panicOnDisable = true) {
        if (enabled == primaryEnabled_) return;
        primaryEnabled_ = enabled;
        if (!enabled) {
            // Every channel, not only the owner's: the owner's NoteOffs will no
            // longer reach this wire. The panic supersedes any cleanup debt.
            primaryDisablePanicMask_ = panicOnDisable ? 0xffffu : 0u;
            primaryDisablePanicFailures_ = 0;
            primaryCleanupDebtMask_ = 0;
            diagnostics_.primaryConsecutiveRejects = 0;
            return;
        }
        // Back on before the panic finished: the existing debt path reconciles
        // the remaining channels on USB before any application traffic.
        primaryCleanupDebtMask_ |= primaryDisablePanicMask_;
        primaryDisablePanicMask_ = 0;
        primaryDisablePanicFailures_ = 0;
    }
    bool primaryEnabled() const { return primaryEnabled_; }
    uint16_t primaryDisablePanicPending() const {
        return primaryDisablePanicMask_;
    }

    // Call periodically while the primary is off. One pass sends CC123 to every
    // channel still pending, stopping at the first refusal. After
    // kPrimaryDisablePanicAttemptLimit refused passes the rest is abandoned, so
    // a host that never reads cannot cause endless retries. While the primary
    // is unmounted nothing is attempted; the panic is sent on remount.
    void servicePrimaryDisablePanic() {
        if (primaryEnabled_ || primaryDisablePanicMask_ == 0u) return;
        if (!primary_.mounted()) return;
        for (uint8_t channel = 0; channel < 16u; ++channel) {
            const uint16_t mask = channelMask(channel);
            if ((primaryDisablePanicMask_ & mask) == 0u) continue;
            if (!primary_.sendControlChange(channel,
                                            kRecoveryAllNotesOffController,
                                            0u)) {
                if (++primaryDisablePanicFailures_ >=
                    kPrimaryDisablePanicAttemptLimit) {
                    primaryDisablePanicMask_ = 0;
                    ++diagnostics_.primaryDisablePanicsAbandoned;
                }
                return;
            }
            primary_.flush();
            primaryDisablePanicMask_ &= static_cast<uint16_t>(~mask);
            ++diagnostics_.primaryDisablePanicsSent;
        }
    }
    const Diagnostics& diagnostics() const { return diagnostics_; }

    // Both wires are begun regardless of the enable flags: the endpoints also
    // carry MIDI input, which the output selection must not affect.
    bool begin() override {
        const bool primaryBegun = primary_.begin();
        const bool secondaryBegun = secondary_.begin();
        observePrimaryMounted(primaryActive());
        return primaryBegun || secondaryBegun;
    }

    // Only wires that are switched on count. With the primary off and the
    // secondary on this is the secondary's open state, so the owner does not
    // wait for a USB host that is not part of the selected output.
    bool mounted() const override {
        const bool primaryMounted = primaryActive();
        observePrimaryMounted(primaryMounted);
        return primaryMounted || (secondaryEnabled_ && secondary_.mounted());
    }

    uint32_t controllerStateEpoch() const override {
        observePrimaryMounted(primaryActive());
        return primaryControllerStateEpoch_;
    }

    bool primaryStalled() const {
        return diagnostics_.primaryConsecutiveRejects >= kPrimaryStallRejects;
    }

    MidiTransportLink linkKind() const override {
        if (!primaryEnabled_ && secondaryEnabled_) return secondary_.linkKind();
        if (secondaryEnabled_ && secondary_.mounted() &&
            secondary_.linkKind() == MidiTransportLink::Unverifiable) {
            return MidiTransportLink::Unverifiable;
        }
        return primary_.linkKind();
    }

    bool sendNoteOn(uint8_t channel, uint8_t note, uint8_t velocity) override {
        return dispatch(
            [&](IMidiTransport& t) { return t.sendNoteOn(channel, note, velocity); },
            channel,
            false);
    }

    bool sendNoteOff(uint8_t channel, uint8_t note, uint8_t velocity) override {
        return dispatch(
            [&](IMidiTransport& t) { return t.sendNoteOff(channel, note, velocity); },
            channel,
            true);
    }

    bool sendControlChange(uint8_t channel,
                           uint8_t controller,
                           uint8_t value) override {
        const bool cleanupCritical = controller == 120u || controller == 123u;
        return dispatch([&](IMidiTransport& t) {
            return t.sendControlChange(channel, controller, value);
        }, channel, cleanupCritical);
    }

    bool sendTimingClock() override {
        return dispatch([](IMidiTransport& t) { return t.sendTimingClock(); }, 0, false);
    }
    bool sendStart() override {
        return dispatch([](IMidiTransport& t) { return t.sendStart(); }, 0, false);
    }
    bool sendContinue() override {
        return dispatch([](IMidiTransport& t) { return t.sendContinue(); }, 0, false);
    }
    bool sendStop() override {
        return dispatch([](IMidiTransport& t) { return t.sendStop(); }, 0, false);
    }
    bool sendSongPositionPointer(uint16_t midiBeats) override {
        return dispatch([&](IMidiTransport& t) {
            return t.sendSongPositionPointer(midiBeats);
        }, 0, false);
    }

    void flush() override {
        if (primaryEnabled_) primary_.flush();
        if (secondaryEnabled_) secondary_.flush();
    }

private:
    bool primaryActive() const { return primaryEnabled_ && primary_.mounted(); }

    void observePrimaryMounted(bool mounted) const {
        if (!primaryMountKnown_) {
            primaryMountKnown_ = true;
            lastPrimaryMounted_ = mounted;
            return;
        }
        if (mounted == lastPrimaryMounted_) return;
        lastPrimaryMounted_ = mounted;
        ++primaryControllerStateEpoch_;
    }

    static uint16_t channelMask(uint8_t channel) {
        return static_cast<uint16_t>(1u << (channel & 0x0fu));
    }

    bool recoverPrimaryCleanupDebt() {
        if (primaryCleanupDebtMask_ == 0u) return true;
        if (!primaryActive()) return false;

        for (uint8_t channel = 0; channel < 16u; ++channel) {
            const uint16_t mask = channelMask(channel);
            if ((primaryCleanupDebtMask_ & mask) == 0u) continue;
            if (!primary_.sendControlChange(channel,
                                            kRecoveryAllNotesOffController,
                                            0u)) {
                ++diagnostics_.primaryRecoveryCleanupRejects;
                return false;
            }
            primary_.flush();
            primaryCleanupDebtMask_ &= static_cast<uint16_t>(~mask);
            ++diagnostics_.primaryRecoveryCleanups;
        }
        diagnostics_.primaryConsecutiveRejects = 0;
        return true;
    }

    template <typename SendFn>
    bool dispatch(SendFn&& send, uint8_t channel, bool cleanupCritical) {
        // A switched-off primary is treated exactly like an absent one, so its
        // state can never decide the owner's answer or trigger retries.
        const bool primaryMounted = primaryActive();
        if (!primaryMounted) {
            diagnostics_.primaryConsecutiveRejects = 0;
            // Disconnect ends the stall episode, not the cleanup obligation.
            // USB must reconcile any DIN-only releases before it regains
            // authority after reconnect.
        }

        bool wasStalled = primaryStalled();
        if (primaryMounted && primaryCleanupDebtMask_ != 0u) {
            // Do not use a normal NoteOn/clock as the recovery probe while the
            // recovered USB endpoint may still hold notes that DIN already
            // released. Reconcile USB first, and only then permit application
            // traffic to make it authoritative again.
            if (!recoverPrimaryCleanupDebt()) {
                bool secondaryResult = false;
                if (secondaryEnabled_ && secondary_.mounted()) {
                    secondaryResult = send(secondary_);
                    if (!secondaryResult) ++diagnostics_.secondaryRejected;
                }
                if (secondaryResult) {
                    ++diagnostics_.secondaryOnlyDelivered;
                    if (cleanupCritical) {
                        primaryCleanupDebtMask_ |= channelMask(channel);
                    }
                }
                return secondaryResult;
            }
            wasStalled = false;
        }

        const bool primaryResult = primaryMounted ? send(primary_) : false;
        if (primaryMounted) {
            if (primaryResult) {
                diagnostics_.primaryConsecutiveRejects = 0;
            } else if (diagnostics_.primaryConsecutiveRejects <
                       kPrimaryStallRejects) {
                ++diagnostics_.primaryConsecutiveRejects;
                if (primaryStalled()) ++diagnostics_.primaryStallDemotions;
            }
        }

        const bool primaryAuthoritative =
            primaryMounted && !(wasStalled || primaryStalled());
        const bool skipSecondary = primaryAuthoritative && !primaryResult;

        bool secondaryResult = false;
        if (skipSecondary) {
            ++diagnostics_.secondarySkipped;
        } else if (secondaryEnabled_ && secondary_.mounted()) {
            secondaryResult = send(secondary_);
            if (!secondaryResult) ++diagnostics_.secondaryRejected;
        }

        if (primaryEnabled_ && !primaryResult && secondaryResult &&
            cleanupCritical) {
            // A switched-off primary already got (or is getting) its own
            // all-notes-off, so DIN-only releases leave it no debt.
            primaryCleanupDebtMask_ |= channelMask(channel);
        }

        if (primaryAuthoritative) return primaryResult;
        if (secondaryResult) ++diagnostics_.secondaryOnlyDelivered;
        return primaryResult || secondaryResult;
    }

    IMidiTransport& primary_;
    IMidiTransport& secondary_;
    Diagnostics diagnostics_{};
    uint16_t primaryCleanupDebtMask_{0};
    uint16_t primaryDisablePanicMask_{0};
    uint8_t primaryDisablePanicFailures_{0};
    bool primaryEnabled_{true};
    bool secondaryEnabled_{false};
    mutable uint32_t primaryControllerStateEpoch_{0};
    mutable bool primaryMountKnown_{false};
    mutable bool lastPrimaryMounted_{false};
};

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_TEE_MIDI_TRANSPORT_H
