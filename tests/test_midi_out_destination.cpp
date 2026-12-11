// PROJECT -> MIDI OUT: the destination is requested from UI/scene code and
// applied only by the dispatcher. These checks cover the stored encoding, the
// UI cycle and the request state machine that decides whether the
// all-notes-off recovery runs, and that readers only see applied state.
#include <cassert>
#include <cstring>

#include "src/midi/midi_out_destination.h"

using GroovePuterMidi::MidiOutDestination;
using GroovePuterMidi::MidiOutDestinationRequest;

namespace {

void storedEncodingFallsBackToBothWires() {
    using GroovePuterMidi::midiOutDestinationFromStored;
    assert(midiOutDestinationFromStored(0) == MidiOutDestination::Usb);
    assert(midiOutDestinationFromStored(1) == MidiOutDestination::Din);
    assert(midiOutDestinationFromStored(2) == MidiOutDestination::UsbAndDin);
    assert(midiOutDestinationFromStored(-1) == MidiOutDestination::UsbAndDin);
    assert(midiOutDestinationFromStored(3) == MidiOutDestination::UsbAndDin);
    assert(midiOutDestinationFromStored(255) == MidiOutDestination::UsbAndDin);
    assert(GroovePuterMidi::kDefaultMidiOutDestination ==
           MidiOutDestination::UsbAndDin);
}

void wireGatesAndNames() {
    using namespace GroovePuterMidi;
    assert(midiOutUsesUsb(MidiOutDestination::Usb));
    assert(!midiOutUsesDin(MidiOutDestination::Usb));
    assert(!midiOutUsesUsb(MidiOutDestination::Din));
    assert(midiOutUsesDin(MidiOutDestination::Din));
    assert(midiOutUsesUsb(MidiOutDestination::UsbAndDin));
    assert(midiOutUsesDin(MidiOutDestination::UsbAndDin));
    assert(std::strcmp(midiOutDestinationName(MidiOutDestination::Usb), "USB") == 0);
    assert(std::strcmp(midiOutDestinationName(MidiOutDestination::Din), "DIN") == 0);
    assert(std::strcmp(midiOutDestinationName(MidiOutDestination::UsbAndDin),
                       "USB+DIN") == 0);
}

void uiCycleVisitsEveryValue() {
    using namespace GroovePuterMidi;
    assert(nextMidiOutDestination(MidiOutDestination::Usb) == MidiOutDestination::Din);
    assert(nextMidiOutDestination(MidiOutDestination::Din) == MidiOutDestination::UsbAndDin);
    assert(nextMidiOutDestination(MidiOutDestination::UsbAndDin) == MidiOutDestination::Usb);
    for (uint8_t i = 0; i < kMidiOutDestinationCount; ++i) {
        const auto d = static_cast<MidiOutDestination>(i);
        assert(previousMidiOutDestination(nextMidiOutDestination(d)) == d);
    }
}

void requestStateMachine() {
    {
        MidiOutDestinationRequest req;
        MidiOutDestination d = MidiOutDestination::Usb;
        assert(!req.takeChange(d));  // never requested
        assert(req.appliedOr(MidiOutDestination::UsbAndDin) ==
               MidiOutDestination::UsbAndDin);  // fallback before any apply
    }
    {
        MidiOutDestinationRequest req;
        MidiOutDestination d = MidiOutDestination::UsbAndDin;
        req.request(MidiOutDestination::Usb);
        assert(req.takeChange(d) && d == MidiOutDestination::Usb);
        req.markApplied(d);
        assert(req.appliedOr(MidiOutDestination::Din) == MidiOutDestination::Usb);
        assert(!req.takeChange(d));  // repeating is no change
        req.request(MidiOutDestination::Usb);
        assert(!req.takeChange(d));
    }
    {
        // Several requests before the dispatcher runs: the last one wins, and
        // only one change is applied.
        MidiOutDestinationRequest req;
        MidiOutDestination d = MidiOutDestination::Usb;
        req.request(MidiOutDestination::Din);
        req.request(MidiOutDestination::Usb);
        req.request(MidiOutDestination::UsbAndDin);
        assert(req.takeChange(d) && d == MidiOutDestination::UsbAndDin);
        req.markApplied(d);
        assert(!req.takeChange(d));
    }
    {
        // A request that lands while the dispatcher is between take and mark is
        // not lost: the next pass applies it.
        MidiOutDestinationRequest req;
        MidiOutDestination d = MidiOutDestination::Usb;
        req.request(MidiOutDestination::Din);
        assert(req.takeChange(d) && d == MidiOutDestination::Din);
        req.request(MidiOutDestination::Usb);
        req.markApplied(MidiOutDestination::Din);
        assert(req.takeChange(d) && d == MidiOutDestination::Usb);
        req.markApplied(d);
        assert(req.appliedOr(MidiOutDestination::Din) == MidiOutDestination::Usb);
    }
}

}  // namespace

int main() {
    storedEncodingFallsBackToBothWires();
    wireGatesAndNames();
    uiCycleVisitsEveryValue();
    requestStateMachine();
    return 0;
}
