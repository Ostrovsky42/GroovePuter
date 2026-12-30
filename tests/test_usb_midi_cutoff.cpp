// Synth CCs on A, B and DX through UsbMidiOutput. Host-only: a recording transport
// stands in for USB and captures the controller and value of every CC.
#include <cassert>
#include <cstdint>
#include <vector>

#include "src/midi/synth_cc_layers.h"
#include "src/midi/tee_midi_transport.h"
#include "src/midi/midi_pattern_startup_routes.h"
#include "src/midi/usb_midi_output.h"
#include "src/output/output_ownership.h"

namespace {

struct Cc {
    uint8_t channel;
    uint8_t controller;
    uint8_t value;
};

class RecordingTransport final : public IMidiTransport {
public:
    bool begin() override { return true; }
    bool mounted() const override { return mountedFlag; }
    MidiTransportLink linkKind() const override { return MidiTransportLink::Enumerated; }
    bool sendNoteOn(uint8_t c, uint8_t n, uint8_t) override {
        if (!mountedFlag || refuseAll) return false;
        notes.push_back({c, n, 0});
        return true;
    }
    bool sendNoteOff(uint8_t c, uint8_t n, uint8_t) override {
        if (!mountedFlag || refuseAll) return false;
        notesOff.push_back({c, n, 0});
        return true;
    }
    bool sendControlChange(uint8_t c, uint8_t cc, uint8_t v) override {
        if (!mountedFlag || refuseAll || refuseCc > 0) {
            if (refuseCc > 0) --refuseCc;
            return false;
        }
        ccs.push_back({c, cc, v});
        return true;
    }
    bool sendTimingClock() override { return true; }
    bool sendStart() override { return true; }
    bool sendContinue() override { return true; }
    bool sendStop() override { return true; }
    bool sendSongPositionPointer(uint16_t) override { return true; }
    void flush() override {}

    int countCc(uint8_t controller, uint8_t value) const {
        int count = 0;
        for (const Cc& sent : ccs) {
            if (sent.controller == controller && sent.value == value) ++count;
        }
        return count;
    }

    bool mountedFlag{true};
    bool refuseAll{false};
    int refuseCc{0};
    std::vector<Cc> ccs;
    std::vector<Cc> notes;
    std::vector<Cc> notesOff;
};

MusicalEvent cc(uint8_t controller, uint8_t value,
                MusicalEventTarget target = MusicalEventTarget::SynthA) {
    return MusicalEvent{MusicalEventType::ControlChange,
                        MusicalEventSource::PerformanceKeyboard,
                        target, 0, controller, value, 0};
}

// Route: live Synth A on zero-based channel 7 (MIDI channel 8).
UsbMidiRouteConfig route() { return UsbMidiRouteConfig{7, 7, 8, true, true}; }

void testEncodesCutoffOnSynthAChannel8() {
    RecordingTransport usb;
    UsbMidiOutput out(usb, route());
    assert(out.begin());
    out.pollConnection();
    out.handleMusicalEvent(cc(74, 64));
    out.handleMusicalEvent(cc(74, 110));
    out.handleMusicalEvent(cc(74, 0));
    out.handleMusicalEvent(cc(74, 127));
    assert(usb.ccs.size() == 4);
    assert(usb.ccs[0].channel == 7 && usb.ccs[0].controller == 74 && usb.ccs[0].value == 64);
    assert(usb.ccs[1].value == 110);   // B7 4A 6E
    assert(usb.ccs[2].value == 0);     // B7 4A 00
    assert(usb.ccs[3].value == 127);   // B7 4A 7F
}

void testClampsOutOfRangeValues() {
    RecordingTransport usb;
    UsbMidiOutput out(usb, route());
    assert(out.begin());
    out.pollConnection();
    out.handleMusicalEvent(cc(74, 200));
    assert(usb.ccs.size() == 1 && usb.ccs[0].value == 127);
}

void testDeduplicatesUnchangedValue() {
    RecordingTransport usb;
    UsbMidiOutput out(usb, route());
    assert(out.begin());
    out.pollConnection();
    out.handleMusicalEvent(cc(74, 90));
    out.handleMusicalEvent(cc(74, 90));
    out.handleMusicalEvent(cc(74, 90));
    assert(usb.ccs.size() == 1);
    out.handleMusicalEvent(cc(74, 91));
    assert(usb.ccs.size() == 2 && usb.ccs[1].value == 91);
}

void testOnlyCutoffOnSynthsReachesTheWire() {
    RecordingTransport usb;
    UsbMidiOutput out(usb, route());
    assert(out.begin());
    out.pollConnection();
    out.handleMusicalEvent(cc(5, 60));                         // portamento: not in scope
    out.handleMusicalEvent(cc(74, 60, MusicalEventTarget::Drums));   // drums: no CC74
    assert(usb.ccs.empty());
}

void testDoesNotTouchNoteOwnership() {
    RecordingTransport usb;
    UsbMidiOutput out(usb, route());
    assert(out.begin());
    out.pollConnection();
    out.handleMusicalEvent(MusicalEvent{MusicalEventType::NoteOn,
                                        MusicalEventSource::PerformanceKeyboard,
                                        MusicalEventTarget::SynthA, 0, 60, 100, 0});
    out.handleMusicalEvent(cc(74, 80));
    out.handleMusicalEvent(cc(74, 81));
    assert(usb.notes.size() == 1);
    assert(usb.notesOff.empty());   // a CC never releases or retriggers a held note
}

void testRefusedCcIsRetriedByTheNextEvent() {
    RecordingTransport usb;
    UsbMidiOutput out(usb, route());
    assert(out.begin());
    out.pollConnection();
    usb.refuseCc = 1;
    out.handleMusicalEvent(cc(74, 70));
    assert(usb.ccs.empty());        // refused: not recorded as sent
    out.handleMusicalEvent(cc(74, 70));
    assert(usb.ccs.size() == 1 && usb.ccs[0].value == 70);
}

void testNothingWhileUnmountedAndResendAfterReconnect() {
    RecordingTransport usb;
    UsbMidiOutput out(usb, route());
    assert(out.begin());
    out.pollConnection();
    out.handleMusicalEvent(cc(74, 100));
    assert(usb.ccs.size() == 1);
    usb.mountedFlag = false;
    out.pollConnection();
    out.handleMusicalEvent(cc(74, 101));
    assert(usb.ccs.size() == 1);    // no CC while the output is down
    usb.mountedFlag = true;
    out.pollConnection();
    out.handleMusicalEvent(cc(74, 100));
    assert(usb.ccs.size() == 2 && usb.ccs[1].value == 100);  // receiver state unknown: resend
}

void testUsbReconnectInvalidatesCcKnowledgeWhenDinKeepsTeeMounted() {
    RecordingTransport usb;
    RecordingTransport din;
    GroovePuterMidi::TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    UsbMidiOutput out(tee, route());
    assert(out.begin());
    out.pollConnection();

    out.handleMusicalEvent(MusicalEvent{MusicalEventType::NoteOn,
                                        MusicalEventSource::PatternPlayer,
                                        MusicalEventTarget::SynthA,
                                        0, 60, 100, 0});
    out.handleMusicalEvent(cc(74, 40));
    assert(usb.countCc(74, 40) == 1 && din.countCc(74, 40) == 1);

    // DIN keeps TeeMidiTransport::mounted() true while USB is absent. A new
    // level can therefore be delivered to DIN and remembered by the shared
    // output even though USB did not receive it.
    usb.mountedFlag = false;
    out.pollConnection();
    out.handleMusicalEvent(cc(74, 70));
    assert(usb.countCc(74, 70) == 0 && din.countCc(74, 70) == 1);
    assert(out.cutoffDelivered(0, 74, 70));

    usb.mountedFlag = true;
    out.pollConnection();
    assert(out.wireOwnerCount(7, 60) == 1);
    assert(!out.cutoffDelivered(0, 74, 70));
    out.handleMusicalEvent(cc(74, 70));
    assert(usb.countCc(74, 70) == 1);
}

void testSynthBUsesItsOwnChannelAndDedupe() {
    RecordingTransport usb;
    UsbMidiOutput out(usb, route());
    assert(out.begin());
    out.pollConnection();
    out.handleMusicalEvent(cc(74, 64));
    out.handleMusicalEvent(cc(74, 90, MusicalEventTarget::SynthB));
    out.handleMusicalEvent(cc(74, 90, MusicalEventTarget::SynthB));   // same value: no resend
    assert(usb.ccs.size() == 2);
    assert(usb.ccs[0].channel == 7 && usb.ccs[0].value == 64);        // SYNTH A: CH8
    assert(usb.ccs[1].channel == 8 && usb.ccs[1].value == 90);        // SYNTH B: CH9
    out.handleMusicalEvent(cc(74, 64));                              // A unchanged since its last send
    assert(usb.ccs.size() == 2);
}

void testVendorControlsNeedTheSeqtrakProfile() {
    // EQ HI / LO (CC20 / CC21) are Yamaha-only: without a bound SEQTRAK profile
    // they never reach the wire, even though the table knows them.
    RecordingTransport usb;
    UsbMidiOutput out(usb, route());
    assert(out.begin());
    out.pollConnection();
    out.handleMusicalEvent(cc(20, 80));
    out.handleMusicalEvent(cc(21, 50));
    assert(usb.ccs.empty());
}

}  // namespace

void testCutoffFollowsTrackOutputMode() {
    RecordingTransport usb;
    UsbMidiOutput out(usb, route());
    assert(out.begin());
    out.pollConnection();
    GroovePuterOutput::setMode(GroovePuterOutput::Track::SynthA, GroovePuterOutput::Mode::Internal);
    out.handleMusicalEvent(cc(74, 40));
    assert(usb.ccs.empty());        // INTERNAL: the external synth must not hear CC74
    GroovePuterOutput::setMode(GroovePuterOutput::Track::SynthA, GroovePuterOutput::Mode::Midi);
    out.handleMusicalEvent(cc(74, 40));
    assert(usb.ccs.size() == 1 && usb.ccs[0].value == 40);  // back to MIDI: sent
}

namespace {
void testDeliveredMeansOnTheWire() {
    RecordingTransport usb;
    UsbMidiOutput out(usb, route());
    assert(out.begin());
    out.pollConnection();
    usb.refuseCc = 1;
    out.handleMusicalEvent(cc(74, 50));
    assert(!out.cutoffDelivered(0, 74, 50));    // refused: not on the wire
    out.handleMusicalEvent(cc(74, 50));
    assert(out.cutoffDelivered(0, 74, 50));     // the level check's retry lands it
    assert(!out.cutoffDelivered(0, 74, 51));    // another value is not delivered
    usb.mountedFlag = false;
    out.pollConnection();
    usb.mountedFlag = true;
    out.pollConnection();
    assert(!out.cutoffDelivered(0, 74, 50));    // reconnect: the held value must be resent
}

}  // namespace

namespace {
void testChannelConstantsMatchTheRoute() {
    // The dispatcher's route is UsbMidiRouteConfig{7, 7, 8, true, true}; the UI
    // label and the CC go to the same channels only while these agree.
    UsbMidiRouteConfig r = route();
    assert(r.performanceSynthAChannel == GroovePuterMidi::kSynthAChannel);
    assert(r.performanceSynthBChannel == GroovePuterMidi::kSynthBChannel);
}

}  // namespace

namespace {
void testAllowedControllersOnlyAndPanRange() {
    RecordingTransport usb;
    UsbMidiOutput out(usb, route());
    assert(out.begin());
    out.pollConnection();
    // The eight PERFORM synth controls (kControllers): CUTOFF, REVERB, DELAY, RESO,
    // VOLUME, ATTACK, RELEASE, PAN.
    const uint8_t allowed[] = {74, 91, 94, 71, 7, 73, 75, 10};
    for (uint8_t number : allowed) out.handleMusicalEvent(cc(number, 64));
    assert(usb.ccs.size() == 8);            // every documented synth control reaches the wire
    // Not allowed: portamento, arpeggiator, DX-only, master effect parameters,
    // chorus (93) and the modulation wheel (1), which the SEQTRAK tables do not list.
    const uint8_t refused[] = {5, 65, 27, 116, 102, 93, 1};
    for (uint8_t number : refused) out.handleMusicalEvent(cc(number, 64));
    assert(usb.ccs.size() == 8);
    // PAN has a usable range of 1..127: zero is sent as 1, and delivery agrees.
    out.handleMusicalEvent(cc(10, 0));
    assert(usb.ccs.size() == 9 && usb.ccs[8].controller == 10 && usb.ccs[8].value == 1);
    assert(out.cutoffDelivered(0, 10, 0));
}

// The sequenced track and the live DX keyboard can have different destinations.
// A CC on the DX editor must stay with sequenced notes, even with PERFORM off.
void bindDx(GroovePuterMidi::MidiDeviceProfile profile, bool live) {
    using namespace GroovePuterMidi;
    MidiOutputRouteProjection pattern{};
    const int8_t channel = dxPatternChannel(profile);
    if (channel >= 0) pattern.patternDx = {true, static_cast<uint8_t>(channel)};
    MidiPerformanceRouteProjection performance{};
    performance.complete = true;
    performance.synthA = {live, 7};
    performance.synthB = {live, 8};
    performance.dx = {live, 14};
    performance.vendorSpecificControls = profile == MidiDeviceProfile::SeqtrakNative;
    midiPatternStartupRouteRuntime().publish(pattern, performance);
}

void testDxFollowsOnlyTheSequencedRoute() {
    using namespace GroovePuterMidi;
    using Profile = MidiDeviceProfile;
    RecordingTransport usb;
    UsbMidiOutput out(usb, route());
    MusicalEvent dx = cc(74, 70, MusicalEventTarget::Dx);
    dx.source = MusicalEventSource::PatternPlayer;
    assert(out.begin());
    out.handleMusicalEvent(dx);  // no startup routes bound
    assert(usb.ccs.empty());

    bindDx(Profile::SeqtrakNative, false);
    assert(out.begin());
    usb.refuseCc = 1;
    out.handleMusicalEvent(dx);
    assert(!out.cutoffDelivered(2, 74, 70));
    out.handleMusicalEvent(dx);
    out.handleMusicalEvent(dx);
    assert(usb.ccs.size() == 1 && usb.ccs.back().channel == 9);
    assert(out.cutoffDelivered(2, 74, 70));
    assert(!out.cutoffDelivered(1, 74, 70));
    assert(!out.cutoffDelivered(3, 74, 70));
    dx.note = 20;
    dx.velocity = 111;
    out.handleMusicalEvent(dx);
    assert(usb.ccs.size() == 2 && usb.ccs.back().value == 88);  // Yamaha EQ

    bindDx(Profile::Reaper, true);
    assert(out.begin());
    out.handleMusicalEvent(dx);  // Yamaha-only EQ
    out.handleMusicalEvent(cc(74, 70, MusicalEventTarget::Dx));  // PERFORM
    assert(usb.ccs.size() == 2);
    dx.note = 74;
    dx.velocity = 70;
    out.handleMusicalEvent(dx);
    assert(usb.ccs.size() == 3 && usb.ccs.back().channel == 2);
    out.setEnabled(false);
    dx.velocity = 48;
    out.handleMusicalEvent(dx);
    assert(!out.cutoffDelivered(2, 74, 48));
    out.setEnabled(true);
    bindDx(Profile::GeneralMidi, true);
    assert(out.begin());
    assert(out.patternRouteView().dxChannel < 0);
    out.handleMusicalEvent(dx);
    assert(!out.cutoffDelivered(2, 74, 48) && usb.ccs.size() == 3);
}

#ifdef GROOVEPUTER_TILT
void testTiltOnThreeSynthRoutes() {
    using namespace GroovePuterMidi;
    using namespace GroovePuterTilt;
    using GroovePuterPerformance::MacroCc::Link;
    constexpr uint8_t dx = kDxControlVoice;
    bindDx(MidiDeviceProfile::SeqtrakNative, true);
    RecordingTransport usb;
    UsbMidiOutput out(usb, route());
    assert(out.begin());
    out.pollConnection();
    CutoffVoice voices[kCutoffVoiceCount]{};
    uint16_t pending[kCutoffVoiceCount]{};
    const uint8_t base[] = {40, 60, 80};
    for (uint8_t v = 0; v < kCutoffVoiceCount; ++v) voices[v].manual(base[v]);
    auto deliver = [&](const SynthCcLayers& pass, uint8_t v) {
        CutoffVoice::Level levels[kControllerCount];
        const auto n = pass.apply(out, v, voices[v], levels, pending[v]);
        for (uint8_t i = 0; i < n; ++i)
            out.sendSynthController(v, levels[i].index, levels[i].value);
        return n;
    };

    // A new sample between voices belongs to the next pass.
    gWord.storeRelease(packOffsets(true, 10, 0, TiltTarget::All));
    const SynthCcLayers all;
    gWord.storeRelease(packOffsets(true, -12, 0, TiltTarget::Dx));
    for (uint8_t v = 0; v < kCutoffVoiceCount; ++v) {
        assert(deliver(all, v) == 1);
        assert(usb.ccs.size() == v + 1u && usb.ccs.back().channel == 7 + v);
        assert(out.cutoffDelivered(v, 74, base[v] + 10));
        assert(layerWireValue(v, 0) == base[v] + 10 && voices[v].value() == base[v]);
    }
    const SynthCcLayers onlyDx;
    gWord.storeRelease(0);
    for (uint8_t v = 0; v < kCutoffVoiceCount; ++v) deliver(onlyDx, v);
    assert(out.cutoffDelivered(0, 74, 40) && out.cutoffDelivered(1, 74, 60));
    assert(out.cutoffDelivered(dx, 74, 68) && usb.ccs.back().channel == 9);

    // A base edited under TILT survives switching to a different controller.
    // The old CC is now owed solely by the pending return, even if refused.
    voices[dx].manual(92);
    voices[dx].select(3);
    voices[dx].manual(55);
    deliver(onlyDx, dx);
    assert(out.cutoffDelivered(dx, 74, 80) && out.cutoffDelivered(dx, 71, 55));
    const SynthCcLayers off;
    usb.refuseCc = 1;
    deliver(off, dx);
    assert(pending[dx] && layerWireValue(dx, 0) == 80);
    usb.mountedFlag = false;
    out.pollConnection();
    deliver(off, dx);
    assert(pending[dx] && layerWireValue(dx, 0) == -1 && layerWireValue(0, 0) == -1);
    usb.mountedFlag = true;
    out.pollConnection();
    deliver(off, dx);
    assert(out.cutoffDelivered(dx, 74, 92) && layerWireValue(dx, 0) == 92);
    assert(deliver(off, dx) == 2 && !pending[dx]);
    assert(deliver(off, dx) == 1);

    // Y+Z on the same CC add up. CC LINK ALL still means A and B only.
    SynthCcLayers mixed;
    mixed.link = Link::All;
    mixed.macros.tension = 100;
    mixed.axes[0] = 8; // PAN
    mixed.axes[1] = mixed.axes[2] = 2; // REVERB
    mixed.tilt = packOffsets(true, -63, 25, TiltTarget::Dx, 15);
    deliver(mixed, 0);
    assert(out.cutoffDelivered(0, 74, 64));
    deliver(mixed, dx);
    assert(out.cutoffDelivered(dx, 74, 92) && out.cutoffDelivered(dx, 71, 55));
    assert(out.cutoffDelivered(dx, 10, 1) && out.cutoffDelivered(dx, 91, 40));
    deliver(off, dx);
    assert(out.cutoffDelivered(dx, 10, 64) && out.cutoffDelivered(dx, 91, 0));

    // Only the sequenced DX route is eligible. No fallback to live DX (CH15).
    bindDx(MidiDeviceProfile::Reaper, false);
    assert(out.begin());
    deliver(onlyDx, dx);
    assert(out.cutoffDelivered(dx, 74, 80) && usb.ccs.back().channel == 2);
    out.setEnabled(false);
    assert(deliver(all, dx) == 0);
    out.setEnabled(true);
    bindDx(MidiDeviceProfile::GeneralMidi, true);
    assert(out.begin());
    const auto before = usb.ccs.size();
    assert(deliver(all, dx) == 0 && usb.ccs.size() == before && layerWireValue(dx, 0) == -1);
    deliver(all, 0);
    deliver(all, 1);
    assert(out.cutoffDelivered(0, 74, 50) && out.cutoffDelivered(1, 74, 70));

    // Releasing the gesture reveals the current sweep point, not its start.
    bindDx(MidiDeviceProfile::SeqtrakNative, true);
    assert(out.begin());
    voices[dx].select(0);
    CutoffTransportView view{true, true, 1, 0.0};
    assert(voices[dx].startSweep(112, view, false, 4));
    view.bar = 2;
    voices[dx].tick(view);
    deliver(all, dx);
    assert(voices[dx].value() == 102 && out.cutoffDelivered(dx, 74, 112));
    deliver(off, dx);
    assert(voices[dx].sweeping() && out.cutoffDelivered(dx, 74, 102));
    view.bar = 4;
    voices[dx].tick(view);
    deliver(off, dx);
    assert(!voices[dx].sweeping() && out.cutoffDelivered(dx, 74, 112));
}
#endif

void testThreeEditorsAndDxSweep() {
    using namespace GroovePuterMidi;
    using Request = CutoffRequest;
    bindDx(MidiDeviceProfile::SeqtrakNative, true);
    RecordingTransport usb, din;
    TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    UsbMidiOutput out(tee, route());
    assert(out.begin());
    CutoffVoiceControl voices[kCutoffVoiceCount]{};
    CutoffTransportView view{true, true, 1, 0.0};
    auto deliver = [&](uint8_t voice) {
        auto& control = voices[voice].control;
        control.tick(view);
        gCutoffControl[voice].publishKnobs(control);
        CutoffVoice::Level levels[2];
        const uint8_t count = control.levels(levels);
        for (uint8_t i = 0; i < count; ++i)
            out.sendSynthController(voice, levels[i].index, levels[i].value);
    };
    auto edit = [&](uint8_t voice, Request::Op op, uint8_t value, uint8_t index) {
        auto& channel = gCutoffControl[voice];
        channel.request(op, value, index);
        voices[voice].apply(channel.loadRequest(), view);
        deliver(voice);
    };

    for (uint8_t v = 0; v < kCutoffVoiceCount; ++v) {
        edit(v, Request::kManual, 60, 0);
        assert(usb.ccs.size() == v + 1u && usb.ccs.back().channel == 7 + v);
        assert(out.cutoffDelivered(v, 74, 60));
    }
    // Rapid cursor moves are local. An edit includes its own CC index, without
    // a preceding select request. Only DX gains a RESO value.
    constexpr uint8_t dx = kDxControlVoice;
    edit(dx, Request::kManual, 75, 3);
    assert(gCutoffControl[dx].knobValue(0) == 60 && gCutoffControl[dx].knobValue(3) == 75);
    assert(gCutoffControl[0].knobValue(3) < 0 && gCutoffControl[1].knobValue(3) < 0);
    assert(usb.ccs.size() == 4 && usb.ccs.back().controller == 71 && usb.ccs.back().channel == 9);

    // Start the sweep on CUTOFF after editing RESO. Editing RESO again
    // during the ramp must not redirect or cancel it.
    edit(dx, Request::kStartSweep, 100, 0);
    assert(voices[dx].control.sweeping() && voices[dx].control.owner() == 0);
    edit(dx, Request::kManual, 76, 3);
    assert(out.cutoffDelivered(dx, 71, 76) && voices[dx].control.sweeping());
    view.bar = 2.0;
    deliver(dx);
    assert(out.cutoffDelivered(dx, 74, 80));
    view.bar = 4.0;
    deliver(dx);
    assert(out.cutoffDelivered(dx, 74, 100) && !voices[dx].control.sweeping());
    deliver(dx);
    out.sendSynthController(kCutoffVoiceCount, 0, 20);
    out.sendSynthController(dx, kControllerCount, 20);
    assert(usb.ccs.size() == 7 && din.ccs.size() == usb.ccs.size());
    for (size_t i = 3; i < usb.ccs.size(); ++i) {
        assert(usb.ccs[i].channel == 9 && din.ccs[i].channel == 9);
        assert(usb.ccs[i].controller == din.ccs[i].controller && usb.ccs[i].value == din.ccs[i].value);
    }
    usb.mountedFlag = false;
    out.pollConnection();
    usb.mountedFlag = true;
    out.pollConnection();
    assert(!out.cutoffDelivered(dx, 74, 100));
    deliver(dx);
    assert(usb.countCc(74, 100) == 2 && usb.countCc(71, 76) == 2);
}

}  // namespace

int main() {
    testVendorControlsNeedTheSeqtrakProfile();
    testEncodesCutoffOnSynthAChannel8();
    testClampsOutOfRangeValues();
    testDeduplicatesUnchangedValue();
    testOnlyCutoffOnSynthsReachesTheWire();
    testSynthBUsesItsOwnChannelAndDedupe();
    testCutoffFollowsTrackOutputMode();
    testDeliveredMeansOnTheWire();
    testAllowedControllersOnlyAndPanRange();
    testChannelConstantsMatchTheRoute();
    testDoesNotTouchNoteOwnership();
    testRefusedCcIsRetriedByTheNextEvent();
    testNothingWhileUnmountedAndResendAfterReconnect();
    testUsbReconnectInvalidatesCcKnowledgeWhenDinKeepsTeeMounted();
    testDxFollowsOnlyTheSequencedRoute();
    testThreeEditorsAndDxSweep();
#ifdef GROOVEPUTER_TILT
    testTiltOnThreeSynthRoutes();
#endif
    return 0;
}
