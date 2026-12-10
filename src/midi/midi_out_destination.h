#pragma once
#ifndef GROOVEPUTER_MIDI_OUT_DESTINATION_H
#define GROOVEPUTER_MIDI_OUT_DESTINATION_H

#include <cstdint>

#include "midi_realtime_word.h"

namespace GroovePuterMidi {

// PROJECT -> MIDI OUT. Which physical wires carry the outgoing stream (notes,
// clock, transport). Both wires always carry the same stream from one musical
// owner; this only gates them. MIDI input is not affected.
//
// The numeric values are the project file encoding ("midiOutDest").
enum class MidiOutDestination : uint8_t {
    Usb = 0,
    Din = 1,
    UsbAndDin = 2,
};

constexpr uint8_t kMidiOutDestinationCount = 3;
constexpr MidiOutDestination kDefaultMidiOutDestination =
    MidiOutDestination::UsbAndDin;

// Anything that is not a known value (missing key, corrupt file, a future
// value) falls back to the default, so an old project keeps both wires.
constexpr MidiOutDestination midiOutDestinationFromStored(int value) {
    return value >= 0 && value < static_cast<int>(kMidiOutDestinationCount)
        ? static_cast<MidiOutDestination>(value)
        : kDefaultMidiOutDestination;
}

constexpr bool midiOutUsesUsb(MidiOutDestination destination) {
    return destination != MidiOutDestination::Din;
}

constexpr bool midiOutUsesDin(MidiOutDestination destination) {
    return destination != MidiOutDestination::Usb;
}

// UI cycle order: USB -> DIN -> USB+DIN -> USB.
constexpr MidiOutDestination nextMidiOutDestination(
    MidiOutDestination destination) {
    return destination == MidiOutDestination::Usb ? MidiOutDestination::Din
        : destination == MidiOutDestination::Din ? MidiOutDestination::UsbAndDin
                                                 : MidiOutDestination::Usb;
}

constexpr MidiOutDestination previousMidiOutDestination(
    MidiOutDestination destination) {
    return destination == MidiOutDestination::Usb ? MidiOutDestination::UsbAndDin
        : destination == MidiOutDestination::Din ? MidiOutDestination::Usb
                                                 : MidiOutDestination::Din;
}

inline const char* midiOutDestinationName(MidiOutDestination destination) {
    switch (destination) {
        case MidiOutDestination::Usb: return "USB";
        case MidiOutDestination::Din: return "DIN";
        case MidiOutDestination::UsbAndDin: break;
    }
    return "USB+DIN";
}

// Destination switch without a second writer. UI or scene code calls
// request(). Only the MIDI dispatcher calls takeChange() and markApplied(), so
// the DIN ring, the USB endpoint and the tee's wire flags keep a single owner.
// The two words are the only state shared between tasks; each holds kNone or
// destination + 1.
class MidiOutDestinationRequest {
public:
    static constexpr uint32_t kNone = 0u;

    // Any task. The last request wins.
    void request(MidiOutDestination destination) {
        request_.storeRelease(encode(destination));
    }

    // Dispatcher only. True when a request differs from the state last applied,
    // and `destination` then holds the requested state. Equal states are not a
    // change, so repeating a request never sends the all-notes-off again.
    bool takeChange(MidiOutDestination& destination) {
        const uint32_t requested = request_.loadAcquire();
        if (requested == kNone || requested == applied_.loadAcquire()) {
            return false;
        }
        destination = decode(requested);
        return true;
    }

    // Dispatcher only, after the change has taken effect on the wires.
    void markApplied(MidiOutDestination destination) {
        applied_.storeRelease(encode(destination));
    }

    // Any task: the state the dispatcher last applied. Before the first apply
    // the caller's fallback is returned, so readers never see a state that is
    // not on the wire.
    MidiOutDestination appliedOr(MidiOutDestination fallback) const {
        const uint32_t applied = applied_.loadAcquire();
        return applied == kNone ? fallback : decode(applied);
    }

private:
    static uint32_t encode(MidiOutDestination destination) {
        return static_cast<uint32_t>(destination) + 1u;
    }
    static MidiOutDestination decode(uint32_t word) {
        return midiOutDestinationFromStored(static_cast<int>(word) - 1);
    }

    MidiRealtimeWord request_;
    MidiRealtimeWord applied_;
};

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_MIDI_OUT_DESTINATION_H
