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
    // Bound retries while the primary is switched off. Channels still owed
    // cleanup at this point must be reconciled when the output returns.
    static constexpr uint8_t kPrimaryDisablePanicAttemptLimit = 32;

    struct Diagnostics {
        uint32_t primaryClockAccepted{0};
        uint32_t secondaryRejected{0};
        uint32_t secondaryOnlyDelivered{0};
        uint32_t secondarySkipped{0};
        uint32_t primaryConsecutiveRejects{0};
        uint32_t primaryStallDemotions{0};
        uint32_t primaryRecoveryCleanups{0};
        uint32_t primaryRecoveryCleanupRejects{0};
        uint32_t primaryDisablePanicsSent{0};
        uint32_t primaryDisablePanicsAbandoned{0};
        // Clock/Continue that reached no wire because every live wire was held.
        uint32_t realtimeHeldSkips{0};
    };

    TeeMidiTransport(IMidiTransport& primary, IMidiTransport& secondary)
        : primary_(primary), secondary_(secondary) {}

    // Wire switches. Single writer: the task that also calls dispatch (the
    // MIDI dispatcher). `runtimeSwitch` is false only at boot, before anything
    // has been sent. A runtime switch makes the change safe while playing:
    //  - off: the wire gets Stop (0xFC) and then All Notes Off on all 16
    //    channels, so a follower stops and nothing is left sounding. For the
    //    primary the tee queues these (servicePrimaryDisablePanic()); the
    //    secondary's owner queues its own (CardputerUartMidiTransport).
    //  - on: the wire gets no Clock and no Continue until GroovePuter's next
    //    Start reaches it. A follower that was stopped (or never started) must
    //    not be made to run from an unknown position; Stop and SPP still pass.
    void setSecondaryEnabled(bool enabled, bool runtimeSwitch = false) {
        if (enabled == secondaryEnabled_) return;
        // Pending controls belong to the old destination. On re-enable
        // the receiver also needs the levels it missed while switched off.
        ++primaryControllerStateEpoch_;
        if (enabled) secondaryRealtimeHeld_ = runtimeSwitch;
        secondaryEnabled_ = enabled;
    }
    bool secondaryEnabled() const { return secondaryEnabled_; }

    void setPrimaryEnabled(bool enabled, bool runtimeSwitch = false) {
        if (enabled == primaryEnabled_) return;
        ++primaryControllerStateEpoch_;
        primaryEnabled_ = enabled;
        if (!enabled) {
            // Every channel, not only the owner's: the owner's NoteOffs will no
            // longer reach this wire. The panic supersedes any cleanup debt.
            primaryDisableStopPending_ = runtimeSwitch;
            primaryDisablePanicMask_ = runtimeSwitch ? 0xffffu : 0u;
            primaryDisablePanicFailures_ = 0;
            primaryCleanupDebtMask_ = 0;
            diagnostics_.primaryConsecutiveRejects = 0;
            primaryProbation_ = false;
            return;
        }
        primaryRealtimeHeld_ = runtimeSwitch;
        // The host may not be reading the port. Until it takes one message the
        // primary is offered everything but decides nothing, so switching it on
        // cannot silence a secondary that is already playing.
        primaryProbation_ = runtimeSwitch;
        // Back on before the panic finished: the existing debt path reconciles
        // the remaining channels on USB before any application traffic, and an
        // undelivered Stop is tried once ahead of it.
        primaryCleanupDebtMask_ |= primaryDisablePanicMask_;
        primaryStopDebt_ = primaryStopDebt_ || primaryDisableStopPending_;
        primaryDisablePanicMask_ = 0;
        primaryDisableStopPending_ = false;
        primaryDisablePanicFailures_ = 0;
    }
    bool primaryEnabled() const { return primaryEnabled_; }
    uint16_t primaryDisablePanicPending() const {
        return primaryDisablePanicMask_;
    }
    bool primaryDisableStopPending() const { return primaryDisableStopPending_; }
    bool primaryRealtimeHeld() const { return primaryRealtimeHeld_; }
    // Switched on at runtime and has not accepted a message yet.
    bool primaryOnProbation() const { return primaryProbation_; }
    bool secondaryRealtimeHeld() const { return secondaryRealtimeHeld_; }

    // Call periodically while the primary is off. One message per call - Stop
    // first, then CC123 per channel - so a pass never holds the dispatcher in
    // the USB packet pacer for more than one packet; the caller sets the
    // cadence. After kPrimaryDisablePanicAttemptLimit refusals stop trying
    // while disabled and reconcile any remaining channels on re-enable.
    // While the primary is unmounted nothing is attempted; the panic is sent
    // on remount.
    void servicePrimaryDisablePanic() {
        if (primaryEnabled_) return;
        if (!primaryDisableStopPending_ && primaryDisablePanicMask_ == 0u) return;
        if (!primary_.mounted()) return;
        bool sent = false;
        if (primaryDisableStopPending_) {
            sent = primary_.sendStop();
            if (sent) primaryDisableStopPending_ = false;
        } else {
            uint8_t channel = 0;
            while ((primaryDisablePanicMask_ & channelMask(channel)) == 0u) ++channel;
            sent = primary_.sendControlChange(channel,
                                              kRecoveryAllNotesOffController, 0u);
            if (sent) {
                primaryDisablePanicMask_ &=
                    static_cast<uint16_t>(~channelMask(channel));
            }
        }
        if (sent) {
            primary_.flush();
            ++diagnostics_.primaryDisablePanicsSent;
            return;
        }
        if (++primaryDisablePanicFailures_ >= kPrimaryDisablePanicAttemptLimit) {
            primaryCleanupDebtMask_ |= primaryDisablePanicMask_;
            primaryStopDebt_ = primaryStopDebt_ || primaryDisableStopPending_;
            primaryDisablePanicMask_ = 0;
            primaryDisableStopPending_ = false;
            ++diagnostics_.primaryDisablePanicsAbandoned;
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

    // A NoteOff delivered to DIN during a USB outage may be the last event
    // in the song. Drain one USB packet per idle pass without waking DIN.
    bool servicePendingCleanup() override {
        if ((!primaryStopDebt_ && !primaryCleanupDebtMask_) || !primaryActive())
            return true;
        if (primaryStopDebt_) {
            offerPendingStop();
            return true;
        }
        return recoverPrimaryCleanupDebt(true);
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
        const bool accepted = dispatch(
            [&](IMidiTransport& t) { return t.sendNoteOn(channel, note, velocity); },
            channel, false);
        if (accepted && note < 128) dinOnlyNotes_[note] &= ~channelMask(channel);
        return accepted;
    }

    bool sendPatternNoteOn(uint8_t channel, uint8_t note, uint8_t velocity) override {
        if (channel >= 16 || note >= 128) return false;
        bool usbAccepted = false;
        const bool accepted = dispatch<true>([&](IMidiTransport& t) {
            const bool sent = t.sendNoteOn(channel, note, velocity);
            if (&t == &primary_) usbAccepted = sent;
            return sent;
        }, channel, false);
        // This also covers a disconnected USB port or an outstanding USB
        // cleanup that prevents the dispatcher from offering it this note.
        if (accepted) {
            if (usbAccepted) dinOnlyNotes_[note] &= ~channelMask(channel);
            else dinOnlyNotes_[note] |= channelMask(channel);
        }
        return accepted;
    }

    bool sendNoteOff(uint8_t channel, uint8_t note, uint8_t velocity) override {
        if (note < 128 && (dinOnlyNotes_[note] & channelMask(channel))) {
            // USB never received this attack. Its FIFO must not delay the
            // release or trigger CC123 on a channel with other USB owners.
            // Disabling DIN already schedules Stop and a local panic.
            if (secondaryEnabled_ && (!secondary_.mounted() ||
                    !secondary_.sendNoteOff(channel, note, velocity))) {
                ++diagnostics_.secondaryRejected;
                return false;
            }
            dinOnlyNotes_[note] &= ~channelMask(channel);
            return true;
        }
        return dispatch(
            [&](IMidiTransport& t) { return t.sendNoteOff(channel, note, velocity); },
            channel,
            true);
    }

    bool sendPitchBend(uint8_t channel, uint16_t value14) override {
        return dispatch([&](IMidiTransport& t) {
            return t.sendPitchBend(channel, value14);
        }, channel, false);
    }

    bool sendControlChange(uint8_t channel,
                           uint8_t controller,
                           uint8_t value) override {
        const bool cleanupCritical = controller == 120u || controller == 123u;
        return dispatch([&](IMidiTransport& t) {
            return t.sendControlChange(channel, controller, value);
        }, channel, cleanupCritical);
    }

    // A wire switched on while running is held (see setPrimaryEnabled): Clock
    // and Continue are not sent to it, and the send is decided as if that wire
    // were absent for this one message. A held wire is neutral: it neither
    // succeeds nor fails, so it cannot reset or advance the primary's stall
    // counter, keep USB authoritative, or count as secondary-only delivery.
    // Start releases the hold on the wire it reaches.
    bool sendTimingClock() override {
        return dispatch([&](IMidiTransport& t) {
            const bool accepted = t.sendTimingClock();
            if (accepted && &t == &primary_) ++diagnostics_.primaryClockAccepted;
            return accepted;
        }, 0, false, primaryRealtimeHeld_, secondaryRealtimeHeld_);
    }
    bool sendStart() override {
        return dispatch([&](IMidiTransport& t) {
            if (!t.sendStart()) return false;
            releaseRealtimeHold(t);
            return true;
        }, 0, false);
    }
    bool sendContinue() override {
        return dispatch([](IMidiTransport& t) { return t.sendContinue(); },
                        0, false, primaryRealtimeHeld_, secondaryRealtimeHeld_);
    }

    // True when Clock/Continue would reach no wire only because every wire that
    // could take it is held. The owner counts that as held, not as sent or
    // dropped, and does not retry it.
    bool realtimeHeldOnEveryLiveWire() const {
        const bool primaryLive = primaryActive();
        const bool secondaryLive = secondaryEnabled_ && secondary_.mounted();
        const bool anyFree = (primaryLive && !primaryRealtimeHeld_) ||
                             (secondaryLive && !secondaryRealtimeHeld_);
        const bool anyHeld = (primaryLive && primaryRealtimeHeld_) ||
                             (secondaryLive && secondaryRealtimeHeld_);
        return anyHeld && !anyFree;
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
    void releaseRealtimeHold(const IMidiTransport& t) {
        if (&t == &primary_) primaryRealtimeHeld_ = false;
        else secondaryRealtimeHeld_ = false;
    }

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

    void offerPendingStop() {
        // One courtesy attempt on re-enable. A refused Stop must not hold
        // every channel's cleanup behind it.
        primaryStopDebt_ = false;
        if (primary_.sendStop()) primary_.flush();
    }

    bool recoverPrimaryCleanupDebt(bool singlePacket = false) {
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
            if (singlePacket && primaryCleanupDebtMask_ != 0u) return true;
        }
        diagnostics_.primaryConsecutiveRejects = 0;
        return true;
    }

    void countPrimaryReject() {
        if (primaryStalled()) return;
        ++diagnostics_.primaryConsecutiveRejects;
        if (primaryStalled()) ++diagnostics_.primaryStallDemotions;
    }

    // `holdPrimary` / `holdSecondary`: this message is not for that wire (its
    // realtime is held). A held wire is left out of the decision - no send, no
    // authority - as if it were absent for this message, except that its stall
    // episode is not ended the way a real unmount ends it. A held message also
    // never clears the primary's reject counter; see below for when it advances.
    template <bool allowDinFallback = false, typename SendFn>
    bool dispatch(SendFn&& send, uint8_t channel, bool cleanupCritical,
                  bool holdPrimary = false, bool holdSecondary = false) {
        // A switched-off primary is treated exactly like an absent one, so its
        // state can never decide the owner's answer or trigger retries.
        const bool primaryMounted = primaryActive();
        if (!primaryMounted) {
            diagnostics_.primaryConsecutiveRejects = 0;
            // Disconnect ends the stall episode, not the cleanup obligation.
            // USB must reconcile any DIN-only releases before it regains
            // authority after reconnect.
        }
        const bool primaryLive = primaryMounted && !holdPrimary;
        const bool secondaryLive =
            secondaryEnabled_ && !holdSecondary && secondary_.mounted();
        if (!primaryLive && !secondaryLive &&
            ((primaryMounted && holdPrimary) ||
             (secondaryEnabled_ && holdSecondary && secondary_.mounted()))) {
            // Only held wires: nothing to send, nothing failed.
            ++diagnostics_.realtimeHeldSkips;
            return true;
        }
        if (primaryLive && primaryStopDebt_) offerPendingStop();
        if (primaryMounted && holdPrimary && secondaryLive &&
            diagnostics_.primaryConsecutiveRejects > 0u) {
            // The primary's last answer was a refusal. Without the hold this
            // Clock would have been refused too, and Clock is what makes the
            // stall threshold a matter of about a second. The owner does not
            // retry a refused NoteOn, so notes alone could take minutes. If
            // USB has in fact recovered, the next message it accepts clears the
            // counter, and nothing is lost: a stalled primary is still offered
            // every message.
            countPrimaryReject();
        }

        bool wasStalled = primaryStalled();
        if (primaryLive && primaryCleanupDebtMask_ != 0u) {
            // Do not use a normal NoteOn/clock as the recovery probe while the
            // recovered USB endpoint may still hold notes that DIN already
            // released. Reconcile USB first, and only then permit application
            // traffic to make it authoritative again.
            if (!recoverPrimaryCleanupDebt()) {
                bool secondaryResult = false;
                if (secondaryLive) {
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
        // Accepted cleanup does not end probation: 16 CC123 can fit into the
        // endpoint buffer of a host that never reads.
        const bool onProbation = primaryProbation_;

        const bool primaryResult = primaryLive ? send(primary_) : false;
        if (primaryLive) {
            if (primaryResult) {
                diagnostics_.primaryConsecutiveRejects = 0;
                primaryProbation_ = false;
            } else {
                countPrimaryReject();
            }
        }

        // A USB port enabled mid-song can fill its FIFO before the host
        // reads a single packet. Until USB accepts Start, its refusals must
        // not veto an already running DIN output. Accept DIN exactly once
        // and record missed USB releases through the normal debt path.
        const bool keepDinRunning = primaryRealtimeHeld_ && secondaryLive &&
                                    !secondaryRealtimeHeld_;
        const bool primaryAuthoritative = primaryLive && !keepDinRunning &&
            !(onProbation || wasStalled || primaryStalled());
        // Retried sends (including SMF) preserve the USB-authoritative
        // contract. A sequencer attack would otherwise be lost forever
        // when USB accepts each Clock but rejects the adjacent notes.
        const bool skipSecondary = primaryAuthoritative && !primaryResult &&
                                   !allowDinFallback;

        bool secondaryResult = false;
        if (skipSecondary) {
            ++diagnostics_.secondarySkipped;
        } else if (secondaryLive) {
            secondaryResult = send(secondary_);
            if (!secondaryResult) ++diagnostics_.secondaryRejected;
        }

        if (primaryEnabled_ && !holdPrimary && !primaryResult &&
            secondaryResult && cleanupCritical) {
            // A switched-off primary already got (or is getting) its own
            // all-notes-off, so DIN-only releases leave it no debt.
            primaryCleanupDebtMask_ |= channelMask(channel);
        }

        if (primaryAuthoritative && !allowDinFallback) return primaryResult;
        // Secondary-only means the primary could have taken it and did not; a
        // held primary was never asked.
        if (!primaryResult && secondaryResult && !(primaryMounted && holdPrimary)) {
            ++diagnostics_.secondaryOnlyDelivered;
        }
        return primaryResult || secondaryResult;
    }

    IMidiTransport& primary_;
    IMidiTransport& secondary_;
    Diagnostics diagnostics_{};
    // One bit per (pitch, channel) for pattern attacks accepted only by DIN.
    // The existing owner table still decides when the final Off is due.
    uint16_t dinOnlyNotes_[128]{};
    uint16_t primaryCleanupDebtMask_{0};
    uint16_t primaryDisablePanicMask_{0};
    uint8_t primaryDisablePanicFailures_{0};
    bool primaryDisableStopPending_{false};
    bool primaryStopDebt_{false};
    bool primaryRealtimeHeld_{false};
    bool secondaryRealtimeHeld_{false};
    bool primaryProbation_{false};
    bool primaryEnabled_{true};
    bool secondaryEnabled_{false};
    mutable uint32_t primaryControllerStateEpoch_{0};
    mutable bool primaryMountKnown_{false};
    mutable bool lastPrimaryMounted_{false};
};

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_TEE_MIDI_TRANSPORT_H
