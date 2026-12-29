#include <cassert>
#include <cstdint>
#include <vector>

#include "src/midi/tee_midi_transport.h"

using GroovePuterMidi::TeeMidiTransport;

namespace {

struct Message {
    uint8_t status;
    uint8_t d1;
    uint8_t d2;
};

class FakeTransport final : public IMidiTransport {
public:
    explicit FakeTransport(MidiTransportLink link = MidiTransportLink::Enumerated)
        : link_(link) {}

    bool begin() override {
        begun = true;
        return beginResult;
    }
    bool mounted() const override { return mountedFlag; }
    MidiTransportLink linkKind() const override { return link_; }

    bool sendNoteOn(uint8_t c, uint8_t n, uint8_t v) override {
        return record(0x90, c, n, v);
    }
    bool sendNoteOff(uint8_t c, uint8_t n, uint8_t v) override {
        return record(0x80, c, n, v);
    }
    bool sendControlChange(uint8_t c, uint8_t cc, uint8_t v) override {
        return record(0xB0, c, cc, v);
    }
    bool sendPitchBend(uint8_t c, uint16_t bend) override {
        assert(bend <= 16383u);
        return record(0xE0, c, bend & 127u, bend >> 7u);
    }
    bool sendTimingClock() override { return record(0xF8, 0, 0, 0); }
    bool sendStart() override { return record(0xFA, 0, 0, 0); }
    bool sendStop() override { return record(0xFC, 0, 0, 0); }
    bool sendContinue() override { return record(0xFB, 0, 0, 0); }
    void flush() override { ++flushes; }

    bool mountedFlag{true};
    bool beginResult{true};
    bool accept{true};
    bool begun{false};
    unsigned flushes{0};
    unsigned attempts{0};
    std::vector<Message> sent;

private:
    bool record(uint8_t status, uint8_t c, uint8_t d1, uint8_t d2) {
        ++attempts;
        if (!accept) return false;
        sent.push_back(Message{static_cast<uint8_t>(status | c), d1, d2});
        return true;
    }
    MidiTransportLink link_;
};

void onlyAcceptedPrimaryClocksCountAsUsb() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    assert(tee.sendTimingClock());
    assert(tee.diagnostics().primaryClockAccepted == 1);
    usb.accept = false;
    assert(!tee.sendTimingClock());
    tee.setPrimaryEnabled(false);
    assert(tee.sendTimingClock());
    assert(tee.diagnostics().primaryClockAccepted == 1);
    assert(din.sent.size() == 2);
}

void secondaryIsSilentUntilEnabled() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);

    assert(!tee.secondaryEnabled());
    assert(tee.sendNoteOn(0, 60, 100));
    assert(usb.sent.size() == 1);
    assert(din.sent.empty());
}

void bothWiresReceiveIdenticalTraffic() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);

    assert(tee.sendNoteOn(3, 64, 100));
    assert(tee.sendNoteOff(3, 64, 0));
    assert(usb.sent.size() == 2 && din.sent.size() == 2);
    for (std::size_t i = 0; i < usb.sent.size(); ++i) {
        assert(usb.sent[i].status == din.sent[i].status);
        assert(usb.sent[i].d1 == din.sent[i].d1);
        assert(usb.sent[i].d2 == din.sent[i].d2);
    }
}

void pitchBendFollowsSelectedWiresAndPrimaryBackpressure() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    assert(tee.sendPitchBend(15, 0));
    assert(usb.sent.size() == 1 && din.sent.empty());
    tee.setSecondaryEnabled(true);
    usb.accept = false;
    assert(!tee.sendPitchBend(7, 0x2345));
    assert(din.sent.empty());
    usb.accept = true;
    assert(tee.sendPitchBend(7, 0x2345));
    for (const auto* wire : {&usb, &din}) {
        const auto& bend = wire->sent.back();
        assert(bend.status == 0xE7 && bend.d1 == 0x45 && bend.d2 == 0x46);
    }
    tee.setPrimaryEnabled(false);
    assert(tee.sendPitchBend(8, 16383));
    assert(usb.sent.size() == 2 && din.sent.size() == 2);
    assert(din.sent.back().status == 0xE8 && din.sent.back().d2 == 127);
    tee.setSecondaryEnabled(false);
    assert(!tee.sendPitchBend(8, 8192));
    assert(usb.sent.size() == 2 && din.sent.size() == 2);
}

void secondaryRejectionIsCountedNotEscalated() {
    // Escalating here would make the SMF path retry a note USB already
    // delivered, putting a duplicate on the wire instead of recovering.
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    din.accept = false;

    assert(tee.sendNoteOn(0, 60, 100));
    assert(tee.diagnostics().secondaryRejected == 1);
    assert(usb.sent.size() == 1);
}

void usbBackpressureStillReportsFailure() {
    // The authoritative answer stays USB while a host is attached, so existing
    // retry and cleanup policy is unchanged.
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    usb.accept = false;

    assert(!tee.sendNoteOn(0, 60, 100));

    // And the secondary must NOT have sent it. The owner records this call as
    // "never sent", so a note on the DIN wire here would have no owner and
    // therefore never receive its NoteOff. An earlier version did send it, and
    // this assertion pinned that bug as contract.
    assert(din.sent.empty());
    assert(tee.diagnostics().secondarySkipped == 1);
}

void aSingleUsbRejectLeavesNothingSoundingOnTheSecondary() {
    // Transient backpressure, far below the stall threshold, followed by a
    // successful retry: exactly one NoteOn must exist on each wire.
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);

    usb.accept = false;
    assert(!tee.sendNoteOn(0, 60, 100));
    assert(din.sent.empty());

    usb.accept = true;
    assert(tee.sendNoteOn(0, 60, 100));
    assert(usb.sent.size() == 1);
    assert(din.sent.size() == 1);

    assert(tee.sendNoteOff(0, 60, 0));
    assert(usb.sent.size() == 2);
    assert(din.sent.size() == 2);
}

void smfStyleRetriesDoNotStackDuplicatesOnTheSecondary() {
    // The SMF path retries a refused send up to 24 times. Every refusal must
    // leave the secondary untouched, or those retries become duplicate NoteOn
    // messages on the DIN wire.
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);

    usb.accept = false;
    for (int attempt = 0; attempt < 24; ++attempt) {
        assert(!tee.sendNoteOn(0, 60, 100));
    }
    assert(din.sent.empty());

    usb.accept = true;
    assert(tee.sendNoteOn(0, 60, 100));
    assert(din.sent.size() == 1);
}

void dinRunsStandaloneWithNoUsbHost() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    usb.mountedFlag = false;

    assert(tee.mounted());
    assert(tee.sendNoteOn(0, 60, 100));
    assert(usb.sent.empty());
    assert(din.sent.size() == 1);
    assert(tee.diagnostics().secondaryOnlyDelivered == 1);
}

void unmountedEverywhereReportsUnmounted() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    usb.mountedFlag = false;
    din.mountedFlag = false;
    tee.setSecondaryEnabled(true);
    assert(!tee.mounted());
    assert(!tee.sendNoteOn(0, 60, 100));
}

void linkKindDegradesToTheLeastVerifiableActiveWire() {
    // A UI must not claim a verified connection when part of the stream is
    // going out on a wire that cannot report anything.
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);

    assert(tee.linkKind() == MidiTransportLink::Enumerated);
    tee.setSecondaryEnabled(true);
    assert(tee.linkKind() == MidiTransportLink::Unverifiable);
    din.mountedFlag = false;
    assert(tee.linkKind() == MidiTransportLink::Enumerated);
}

void realtimeAndRecoveryAlsoTee() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);

    assert(tee.sendTimingClock());
    assert(tee.sendStart());
    assert(tee.sendStop());
    assert(tee.sendControlChange(0, 123, 0));
    assert(usb.sent.size() == 4 && din.sent.size() == 4);
    assert(din.sent[3].status == 0xB0 && din.sent[3].d1 == 123);
}

void beginSucceedsIfEitherWireStarts() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    usb.beginResult = false;
    assert(tee.begin());
    // Both must be offered begin() regardless, or a later enable would find an
    // unopened port.
    assert(usb.begun && din.begun);
}

void flushFollowsTheEnableFlag() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.flush();
    assert(usb.flushes == 1 && din.flushes == 0);
    tee.setSecondaryEnabled(true);
    tee.flush();
    assert(usb.flushes == 2 && din.flushes == 1);
}


// --- stalled primary must not silence the secondary ----------------------
//
// Reproduces the hardware failure: USB plugged into a computer with no open
// MIDI port. The device stays mounted, the TX FIFO fills after about sixteen
// packets, and every later write is refused. With "mounted" treated as
// "authoritative" that dead wire vetoed the live one and DIN went silent.

void aStalledPrimaryLosesAuthorityAndTheSecondaryKeepsPlaying() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);

    // The FIFO takes a few packets, then refuses everything.
    for (int i = 0; i < 16; ++i) assert(tee.sendNoteOn(0, 60, 100));
    usb.accept = false;

    bool sawFailure = false;
    for (unsigned i = 0; i < TeeMidiTransport::kPrimaryStallRejects; ++i) {
        if (!tee.sendNoteOn(0, 61, 100)) sawFailure = true;
    }
    // Normal backpressure must still be reported while below the threshold,
    // otherwise the caller's retry policy silently changes meaning.
    assert(sawFailure);
    assert(tee.primaryStalled());

    // Past the threshold the live wire wins.
    assert(tee.sendNoteOn(0, 62, 100));
    assert(tee.diagnostics().primaryStallDemotions == 1);
    assert(!din.sent.empty());
}

void aRecoveredPrimaryRegainsAuthority() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    usb.accept = false;

    for (unsigned i = 0; i <= TeeMidiTransport::kPrimaryStallRejects; ++i) {
        tee.sendNoteOn(0, 60, 100);
    }
    assert(tee.primaryStalled());

    // Traffic must keep being offered while stalled, which is how the host
    // opening its port is noticed at all.
    const std::size_t before = usb.sent.size();
    usb.accept = true;
    assert(tee.sendNoteOn(0, 60, 100));
    assert(usb.sent.size() == before + 1);
    assert(!tee.primaryStalled());

    // Authoritative again: a fresh USB rejection is reported as failure.
    usb.accept = false;
    assert(!tee.sendNoteOn(0, 60, 100));
}

void transientBackpressureDoesNotDemoteThePrimary() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);

    for (unsigned i = 0; i < TeeMidiTransport::kPrimaryStallRejects * 4; ++i) {
        usb.accept = (i % 8) != 0;   // occasional refusal, always recovering
        tee.sendNoteOn(0, 60, 100);
    }
    assert(!tee.primaryStalled());
    assert(tee.diagnostics().primaryStallDemotions == 0);
}

void unmountingThePrimaryClearsTheStallCounter() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    usb.accept = false;
    for (unsigned i = 0; i <= TeeMidiTransport::kPrimaryStallRejects; ++i) {
        tee.sendNoteOn(0, 60, 100);
    }
    assert(tee.primaryStalled());

    usb.mountedFlag = false;
    tee.sendNoteOn(0, 60, 100);
    assert(!tee.primaryStalled());
}

// --- PROJECT -> MIDI OUT: switching wires off ---------------------------

bool isAllNotesOff(const Message& m, uint8_t channel) {
    return m.status == static_cast<uint8_t>(0xB0 | channel) && m.d1 == 123 &&
           m.d2 == 0;
}

void aSwitchedOffPrimaryReceivesNothing() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    tee.setPrimaryEnabled(false, false);
    assert(!tee.primaryEnabled());

    assert(tee.sendNoteOn(2, 60, 100));
    assert(tee.sendNoteOff(2, 60, 0));
    assert(tee.sendControlChange(2, 74, 10));
    assert(tee.sendTimingClock());
    assert(tee.sendStart());
    assert(tee.sendStop());
    tee.flush();
    assert(usb.attempts == 0 && usb.sent.empty() && usb.flushes == 0);
    assert(din.sent.size() == 6 && din.flushes == 1);
}

void aSwitchedOffSecondaryReceivesNothing() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    tee.setSecondaryEnabled(false);

    assert(tee.sendNoteOn(2, 60, 100));
    assert(tee.sendNoteOff(2, 60, 0));
    assert(tee.sendTimingClock());
    tee.flush();
    assert(din.attempts == 0 && din.sent.empty() && din.flushes == 0);
    assert(usb.sent.size() == 3);
}

void usbOnlyAnswersExactlyLikeUsb() {
    // USB-only must behave as before DIN existed: USB's answer is the answer.
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(false);
    assert(tee.mounted());
    usb.accept = false;
    assert(!tee.sendNoteOn(0, 60, 100));
    usb.accept = true;
    assert(tee.sendNoteOn(0, 60, 100));
    usb.mountedFlag = false;
    assert(!tee.mounted());  // no host: the owner waits, as before
    assert(!tee.sendNoteOn(0, 61, 100));
    assert(tee.linkKind() == MidiTransportLink::Enumerated);
}

void dinOnlyDoesNotWaitForAUsbHost() {
    // No USB host at all: DIN-only output is mounted and accepts traffic, so
    // the owner reports READY and SMF does not park in USB WAIT.
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    usb.mountedFlag = false;
    tee.setSecondaryEnabled(true);
    tee.setPrimaryEnabled(false, false);
    assert(tee.mounted());
    assert(tee.linkKind() == MidiTransportLink::Unverifiable);
    for (int i = 0; i < 200; ++i) {
        assert(tee.sendNoteOn(0, 60, 100));
        assert(tee.sendNoteOff(0, 60, 0));
    }
    assert(din.sent.size() == 400);
    assert(usb.attempts == 0);
}

void dinOnlyIgnoresAHostThatDoesNotRead() {
    // A mounted host that never reads the endpoint must not reach the owner
    // while USB is switched off: no failures, no stall, no retries.
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    tee.setPrimaryEnabled(false, false);
    usb.accept = false;
    for (uint32_t i = 0; i < TeeMidiTransport::kPrimaryStallRejects * 2; ++i) {
        assert(tee.sendNoteOn(0, 60, 100));
        assert(tee.sendNoteOff(0, 60, 0));
    }
    assert(usb.attempts == 0);
    assert(!tee.primaryStalled());
    assert(tee.diagnostics().primaryConsecutiveRejects == 0);
}

void dinOnlyReleasesLeaveNoUsbDebt() {
    // USB got its own all-notes-off when it was switched off, so NoteOffs that
    // only DIN carried must not replay as cleanup when USB comes back.
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    tee.setPrimaryEnabled(false, false);
    assert(tee.sendNoteOn(4, 60, 100));
    assert(tee.sendNoteOff(4, 60, 0));
    assert(tee.sendControlChange(4, 123, 0));
    tee.setPrimaryEnabled(true);
    assert(tee.sendNoteOn(4, 62, 100));
    assert(usb.sent.size() == 1 && usb.sent[0].status == 0x94);
}

// Drains the switched-off primary's queue: one message per call.
void serviceUntilIdle(TeeMidiTransport& tee, int maxCalls = 64) {
    for (int i = 0; i < maxCalls; ++i) tee.servicePrimaryDisablePanic();
}

void switchingThePrimaryOffSendsStopThenAllNotesOff() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    assert(tee.sendStart());
    assert(tee.sendNoteOn(7, 60, 100));  // running, and sounding on USB
    usb.sent.clear();

    tee.setPrimaryEnabled(false, true);
    assert(tee.primaryDisableStopPending());
    assert(tee.primaryDisablePanicPending() == 0xffffu);
    // One message per call, so a pass costs at most one paced USB packet.
    tee.servicePrimaryDisablePanic();
    assert(usb.sent.size() == 1 && usb.sent[0].status == 0xFC);
    tee.servicePrimaryDisablePanic();
    assert(usb.sent.size() == 2 && isAllNotesOff(usb.sent[1], 0));
    serviceUntilIdle(tee);
    assert(tee.primaryDisablePanicPending() == 0 && !tee.primaryDisableStopPending());
    assert(usb.sent.size() == 17);
    for (uint8_t ch = 0; ch < 16; ++ch) assert(isAllNotesOff(usb.sent[1 + ch], ch));
    assert(tee.diagnostics().primaryDisablePanicsSent == 17);

    // Nothing more, and the note's NoteOff now goes to DIN only.
    tee.servicePrimaryDisablePanic();
    assert(tee.sendNoteOff(7, 60, 0));
    assert(usb.sent.size() == 17);
    assert(din.sent.back().status == 0x87);
}

void bootTimeSwitchSendsNothing() {
    // Before anything has played, switching a wire needs no cleanup and must
    // not hold clock.
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setPrimaryEnabled(false);
    assert(!tee.primaryDisableStopPending());
    assert(tee.primaryDisablePanicPending() == 0);
    serviceUntilIdle(tee);
    assert(usb.attempts == 0);
    tee.setSecondaryEnabled(true);
    assert(!tee.secondaryRealtimeHeld());
    assert(tee.sendTimingClock());
    assert(din.sent.size() == 1 && din.sent[0].status == 0xF8);
}

void aRefusedPrimaryPanicIsBoundedNotEndless() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    tee.setPrimaryEnabled(false, true);
    usb.accept = false;
    for (uint8_t i = 0; i < TeeMidiTransport::kPrimaryDisablePanicAttemptLimit; ++i) {
        assert(tee.primaryDisablePanicPending() != 0);
        tee.servicePrimaryDisablePanic();
    }
    assert(tee.primaryDisablePanicPending() == 0 && !tee.primaryDisableStopPending());
    assert(tee.diagnostics().primaryDisablePanicsAbandoned == 1);
    const unsigned attempts = usb.attempts;
    assert(attempts == TeeMidiTransport::kPrimaryDisablePanicAttemptLimit);
    for (int i = 0; i < 100; ++i) tee.servicePrimaryDisablePanic();
    assert(usb.attempts == attempts);
    // DIN keeps playing throughout.
    assert(tee.sendNoteOn(0, 60, 100));
}

void anUnmountedPrimaryPanicWaitsForRemount() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    tee.setPrimaryEnabled(false, true);
    usb.mountedFlag = false;
    for (int i = 0; i < 100; ++i) tee.servicePrimaryDisablePanic();
    assert(usb.attempts == 0);
    assert(tee.primaryDisablePanicPending() == 0xffffu);
    usb.mountedFlag = true;
    serviceUntilIdle(tee);
    assert(usb.sent.size() == 17);
}

void reEnablingBeforeThePanicFinishesReconcilesUsbFirst() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    tee.setPrimaryEnabled(false, true);
    usb.accept = false;
    tee.servicePrimaryDisablePanic();  // Stop refused, everything pending
    usb.accept = true;
    tee.setPrimaryEnabled(true, true);
    assert(tee.primaryDisablePanicPending() == 0 && !tee.primaryDisableStopPending());
    assert(tee.sendNoteOn(3, 60, 100));
    // Stop (one attempt), then the remaining CC123 debt, then the note.
    assert(usb.sent.size() == 18);
    assert(usb.sent[0].status == 0xFC);
    for (uint8_t ch = 0; ch < 16; ++ch) assert(isAllNotesOff(usb.sent[1 + ch], ch));
    assert(usb.sent[17].status == 0x93);
}

void switchingAWireBackOnInvalidatesControllerLevels() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    const uint32_t start = tee.controllerStateEpoch();
    tee.setSecondaryEnabled(false);
    tee.setSecondaryEnabled(true);
    const uint32_t afterDin = tee.controllerStateEpoch();
    assert(afterDin != start);
    tee.setPrimaryEnabled(false, true);
    (void)tee.controllerStateEpoch();
    tee.setPrimaryEnabled(true, true);
    assert(tee.controllerStateEpoch() != afterDin);
}

// Choice for a wire switched on during playback: hold Clock and Continue until
// GroovePuter's next Start. SPP+Continue would need the exact song position at
// the moment of the switch, which the pattern transport does not publish; a
// follower would run from a guessed position. Holding keeps it stopped (it got
// Stop when the wire went off, or never started) until a Start that is
// unambiguous, while notes reach the wire at once.
void aWireSwitchedOnWhilePlayingWaitsForStart() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    assert(tee.sendStart());
    assert(tee.sendTimingClock());
    tee.setSecondaryEnabled(true, true);  // DIN on, mid-song
    assert(tee.secondaryRealtimeHeld());

    assert(tee.sendTimingClock());
    assert(tee.sendContinue());
    assert(tee.sendNoteOn(0, 60, 100));
    assert(tee.sendStop());
    // DIN: the note and the Stop, no Clock, no Continue.
    assert(din.sent.size() == 2);
    assert(din.sent[0].status == 0x90 && din.sent[1].status == 0xFC);
    // USB is unaffected.
    assert(usb.sent.size() == 6);
    assert(tee.diagnostics().secondaryRejected == 0);

    assert(tee.sendStart());
    assert(!tee.secondaryRealtimeHeld());
    assert(tee.sendTimingClock());
    assert(din.sent.size() == 4);
    assert(din.sent[2].status == 0xFA && din.sent[3].status == 0xF8);
}

void aPrimarySwitchedOnWhilePlayingWaitsForStart() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    tee.setPrimaryEnabled(false, false);
    assert(tee.sendStart());
    tee.setPrimaryEnabled(true, true);  // USB back on, mid-song
    assert(tee.primaryRealtimeHeld());
    assert(!tee.realtimeHeldOnEveryLiveWire());  // DIN still takes clock
    const uint32_t secondaryOnlyBefore = tee.diagnostics().secondaryOnlyDelivered;
    for (int i = 0; i < 100; ++i) assert(tee.sendTimingClock());
    assert(usb.attempts == 0 && usb.sent.empty());
    assert(din.sent.size() == 101);
    // A held primary was never asked, so DIN delivery is not "secondary only".
    assert(tee.diagnostics().secondaryOnlyDelivered == secondaryOnlyBefore);
    assert(tee.diagnostics().realtimeHeldSkips == 0);
    // A Start refused by USB keeps the hold; an accepted one releases it.
    // USB has not taken anything yet, so its refusal does not make DIN miss it.
    usb.accept = false;
    const std::size_t dinBefore = din.sent.size();
    assert(tee.sendStart());
    assert(din.sent.size() == dinBefore + 1);
    assert(tee.primaryRealtimeHeld());
    usb.accept = true;
    assert(tee.sendStart());
    assert(!tee.primaryRealtimeHeld());
    assert(tee.sendTimingClock());
    assert(usb.sent.size() == 2 && usb.sent[1].status == 0xF8);
}

void heldClockContinuesAStallEpisodeButNeverStartsOrEndsOne() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    tee.setPrimaryEnabled(false, false);
    tee.setPrimaryEnabled(true, true);
    assert(tee.sendNoteOn(0, 60, 100));  // USB took it but still awaits Start.
    assert(!tee.primaryOnProbation());

    // Last answer was "accepted": held Clock does not count against USB.
    for (int i = 0; i < 100; ++i) assert(tee.sendTimingClock());
    assert(tee.diagnostics().primaryConsecutiveRejects == 0);

    // Last answer was a refusal: held Clock stands in for the Clock that USB
    // would have refused, so demotion takes about a second, not 64 notes.
    usb.accept = false;
    assert(tee.sendNoteOn(0, 61, 100));
    assert(din.sent.back().d1 == 61 && usb.sent.back().d1 == 60);
    for (unsigned i = 1; i < TeeMidiTransport::kPrimaryStallRejects; ++i) {
        assert(!tee.primaryStalled());
        assert(tee.sendTimingClock());
    }
    assert(tee.primaryStalled());
    assert(tee.diagnostics().primaryStallDemotions == 1);
    assert(tee.sendNoteOn(0, 62, 100));  // DIN plays alone

    // Held Clock is no proof of recovery; an accepted message is.
    usb.accept = true;
    const unsigned attempts = usb.attempts;
    for (int i = 0; i < 100; ++i) assert(tee.sendTimingClock());
    assert(tee.primaryStalled());
    assert(tee.diagnostics().primaryStallDemotions == 1);
    assert(usb.attempts == attempts);
    const std::size_t dinBefore = din.sent.size();
    assert(tee.sendNoteOn(0, 63, 100));
    assert(!tee.primaryStalled());
    assert(usb.sent.back().status == 0x90);
    assert(din.sent.size() == dinBefore + 1 && din.sent.back().status == 0x90);
}

void aHeldClockWithoutALiveSecondaryDoesNotCount() {
    // Both wires held: Clock goes nowhere and says nothing about USB.
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setPrimaryEnabled(false, false);
    tee.setPrimaryEnabled(true, true);
    tee.setSecondaryEnabled(true, true);
    assert(tee.sendNoteOn(0, 60, 100));
    usb.accept = false;
    assert(!tee.sendNoteOn(0, 61, 100));
    for (int i = 0; i < 100; ++i) assert(tee.sendTimingClock());
    assert(tee.diagnostics().primaryConsecutiveRejects == 1);
    assert(tee.diagnostics().realtimeHeldSkips == 100);
    // Unplugging USB ends the episode even if only held messages follow.
    usb.mountedFlag = false;
    assert(tee.sendTimingClock());
    assert(tee.diagnostics().primaryConsecutiveRejects == 0);
}

void aNonReadingUsbSwitchedOnMidSongNeverSilencesDin() {
    // DIN-only, USB attached to a host that never reads; the user switches to
    // USB+DIN during playback. The owner sends no NoteOff for a refused NoteOn,
    // so here it sends one only when the NoteOn was accepted. USB has taken
    // nothing since the switch, so no note is lost at all.
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    tee.setPrimaryEnabled(false, false);
    assert(tee.sendStart());
    assert(tee.sendNoteOn(0, 59, 100));  // sounding on DIN across the switch
    usb.accept = false;
    tee.setPrimaryEnabled(true, true);  // USB+DIN mid-song
    assert(tee.primaryOnProbation());
    const std::size_t dinBefore = din.sent.size();
    assert(tee.sendNoteOff(0, 59, 0));
    assert(din.sent.size() == dinBefore + 1 && din.sent.back().status == 0x80);

    unsigned notesOnDin = 0;
    for (int note = 0; note < 200; ++note) {
        for (int tick = 0; tick < 24; ++tick) assert(tee.sendTimingClock());
        if (!tee.sendNoteOn(0, 60, 100)) continue;
        assert(din.sent.back().status == 0x90);
        ++notesOnDin;
        assert(tee.sendNoteOff(0, 60, 0));
        assert(din.sent.back().status == 0x80);
    }
    assert(notesOnDin == 200);
    assert(usb.sent.empty());
}

void aHealthyUsbSwitchedOnMidSongGetsTheFirstNote() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    tee.setPrimaryEnabled(false, false);
    assert(tee.sendStart());
    tee.setPrimaryEnabled(true, true);
    assert(tee.sendNoteOn(2, 60, 100));
    assert(usb.sent.size() == 1 && usb.sent[0].status == 0x92);
    assert(din.sent.back().status == 0x92);
    assert(!tee.primaryOnProbation());
    // Accepting one packet is no proof the host drains the FIFO. DIN keeps
    // playing, and USB owes a cleanup for the release it missed.
    usb.accept = false;
    assert(tee.sendNoteOff(2, 60, 0));
    assert(din.sent.back().status == 0x82);
    assert(tee.sendNoteOn(2, 61, 100));
    assert(din.sent.back().status == 0x92 && din.sent.back().d1 == 61);
    usb.accept = true;
    assert(tee.sendStart());
    assert(usb.sent.size() == 3 && isAllNotesOff(usb.sent[1], 2));
    assert(usb.sent[2].status == 0xFA);
    assert(!tee.primaryRealtimeHeld());
    // After Start the normal primary retry semantics are restored.
    usb.accept = false;
    const std::size_t dinBefore = din.sent.size();
    assert(!tee.sendNoteOn(2, 62, 100));
    assert(din.sent.size() == dinBefore);
}

void aPrimaryEnabledAtBootIsAuthoritativeAtOnce() {
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    tee.setPrimaryEnabled(false, false);
    tee.setPrimaryEnabled(true, false);
    assert(!tee.primaryOnProbation() && !tee.primaryRealtimeHeld());
    usb.accept = false;
    assert(!tee.sendNoteOn(0, 60, 100));
    assert(din.sent.empty());
    assert(tee.diagnostics().secondarySkipped == 1);
}

void startReachesDinAfterAFullCircleWithANonReadingUsb() {
    // USB's switch-off panic gave up, then MIDI OUT went USB+DIN -> USB -> DIN
    // -> USB+DIN while stopped: both wires are held, and the only Start of the
    // next Play must not be lost to USB's refusals.
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    usb.accept = false;
    tee.setSecondaryEnabled(false, true);  // USB
    tee.setSecondaryEnabled(true, true);   // DIN
    tee.setPrimaryEnabled(false, true);
    for (int i = 0; i < 64; ++i) tee.servicePrimaryDisablePanic();
    assert(tee.diagnostics().primaryDisablePanicsAbandoned > 0);
    assert(tee.primaryDisablePanicPending() == 0);
    tee.setPrimaryEnabled(true, true);     // USB+DIN
    assert(tee.realtimeHeldOnEveryLiveWire());

    assert(tee.sendStart());  // first attempt: no retry needed
    assert(!tee.secondaryRealtimeHeld());
    for (int i = 0; i < 960; ++i) assert(tee.sendTimingClock());
    assert(din.sent.size() == 961);
    assert(din.sent[0].status == 0xFA);
    assert(usb.sent.empty());
}

void heldDinOnlyClockIsNeitherSentNorSecondaryOnly() {
    // DIN-only with DIN held: Clock reaches nothing. It is reported as handled
    // (the owner must not retry) and counted as a held skip, not as delivery.
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    tee.setPrimaryEnabled(false, false);
    tee.setSecondaryEnabled(true, true);
    assert(tee.realtimeHeldOnEveryLiveWire());
    assert(tee.sendTimingClock());
    assert(tee.sendContinue());
    assert(din.sent.empty() && din.attempts == 0);
    assert(tee.diagnostics().realtimeHeldSkips == 2);
    assert(tee.diagnostics().secondaryOnlyDelivered == 0);
    assert(tee.sendStart());
    assert(!tee.realtimeHeldOnEveryLiveWire());
    assert(tee.sendTimingClock());
    assert(din.sent.size() == 2);
}

void noLiveWireIsStillAFailureNotAHold() {
    // USB-only without a host: nothing is held, so Clock is a real drop.
    FakeTransport usb;
    FakeTransport din(MidiTransportLink::Unverifiable);
    TeeMidiTransport tee(usb, din);
    usb.mountedFlag = false;
    assert(!tee.realtimeHeldOnEveryLiveWire());
    assert(!tee.sendTimingClock());
    assert(tee.diagnostics().realtimeHeldSkips == 0);
}

}  // namespace

int main() {
    onlyAcceptedPrimaryClocksCountAsUsb();
    secondaryIsSilentUntilEnabled();
    bothWiresReceiveIdenticalTraffic();
    pitchBendFollowsSelectedWiresAndPrimaryBackpressure();
    secondaryRejectionIsCountedNotEscalated();
    usbBackpressureStillReportsFailure();
    aSingleUsbRejectLeavesNothingSoundingOnTheSecondary();
    smfStyleRetriesDoNotStackDuplicatesOnTheSecondary();
    dinRunsStandaloneWithNoUsbHost();
    unmountedEverywhereReportsUnmounted();
    linkKindDegradesToTheLeastVerifiableActiveWire();
    realtimeAndRecoveryAlsoTee();
    beginSucceedsIfEitherWireStarts();
    flushFollowsTheEnableFlag();
    aStalledPrimaryLosesAuthorityAndTheSecondaryKeepsPlaying();
    aRecoveredPrimaryRegainsAuthority();
    transientBackpressureDoesNotDemoteThePrimary();
    unmountingThePrimaryClearsTheStallCounter();
    aSwitchedOffPrimaryReceivesNothing();
    aSwitchedOffSecondaryReceivesNothing();
    usbOnlyAnswersExactlyLikeUsb();
    dinOnlyDoesNotWaitForAUsbHost();
    dinOnlyIgnoresAHostThatDoesNotRead();
    dinOnlyReleasesLeaveNoUsbDebt();
    switchingThePrimaryOffSendsStopThenAllNotesOff();
    bootTimeSwitchSendsNothing();
    aRefusedPrimaryPanicIsBoundedNotEndless();
    anUnmountedPrimaryPanicWaitsForRemount();
    reEnablingBeforeThePanicFinishesReconcilesUsbFirst();
    switchingAWireBackOnInvalidatesControllerLevels();
    aWireSwitchedOnWhilePlayingWaitsForStart();
    aPrimarySwitchedOnWhilePlayingWaitsForStart();
    heldClockContinuesAStallEpisodeButNeverStartsOrEndsOne();
    aHeldClockWithoutALiveSecondaryDoesNotCount();
    aNonReadingUsbSwitchedOnMidSongNeverSilencesDin();
    aHealthyUsbSwitchedOnMidSongGetsTheFirstNote();
    aPrimaryEnabledAtBootIsAuthoritativeAtOnce();
    startReachesDinAfterAFullCircleWithANonReadingUsb();
    heldDinOnlyClockIsNeitherSentNorSecondaryOnly();
    noLiveWireIsStillAFailureNotAHold();
    return 0;
}
