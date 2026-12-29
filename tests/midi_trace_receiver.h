#pragma once

#include <cassert>
#include <cstdint>
#include <vector>

#include "src/midi/midi_transport.h"
#include "src/midi/usb_midi_packet_pacer.h"

namespace MidiTest {

enum class Message : uint8_t { On, Off, Control, Bend, Start, Clock, Continue, Position, Stop };

struct Packet {
    bool din;
    Message type;
    uint32_t micros;
    uint8_t channel = 0;
    uint16_t first = 0;
    uint8_t second = 0;

    bool operator==(const Packet& other) const {
        return din == other.din && type == other.type && micros == other.micros &&
               channel == other.channel && first == other.first && second == other.second;
    }
};

// A cable pull does not silence a receiver. A disconnected DIN wire still
// accepts local writes. Retain rejected-attempt counts separately from traffic.
struct Receiver final : IMidiTransport {
    explicit Receiver(bool din) : isDin(din) {}
    const bool isDin;
    bool cable = true, blockPanic = false, blockBend = false;
    bool blockOn = false, blockOff = false, blockStart = false, blocked = false;
    bool held[16][128]{};
    unsigned ons = 0, offs = 0, stops = 0, clocks = 0, bends = 0, attempts = 0;
    unsigned panicAttempts = 0, onAttempts = 0, offAttempts = 0;
    uint16_t panicMask = 0, bend = 8192;
    uint32_t now = 0, epoch = 0;
    GroovePuterMidi::UsbMidiPacketPacer pacer{0};
    std::vector<Packet> trace;

    bool begin() override { return true; }
    bool mounted() const override { return isDin || cable; }
    uint32_t controllerStateEpoch() const override { return epoch; }
    MidiTransportLink linkKind() const override {
        return isDin ? MidiTransportLink::Unverifiable : MidiTransportLink::Enumerated;
    }
    bool readyToSend(uint32_t us) const override {
        return !blocked && pacer.ready(us);
    }
    bool record(Message type, uint8_t ch = 0, uint16_t first = 0, uint8_t second = 0) {
        assert(readyToSend(now));
        pacer.recordAttempt(now);
        if (cable) trace.push_back({isDin, type, now, ch, first, second});
        return mounted();
    }
    bool sendNoteOn(uint8_t ch, uint8_t key, uint8_t velocity) override {
        ++onAttempts;
        if (blockOn) return false;
        if (cable) { assert(!held[ch][key]); held[ch][key] = true; ++ons; }
        return record(Message::On, ch, key, velocity);
    }
    bool sendNoteOff(uint8_t ch, uint8_t key, uint8_t velocity) override {
        ++offAttempts;
        if (blockOff) return false;
        if (cable) { held[ch][key] = false; ++offs; }
        return record(Message::Off, ch, key, velocity);
    }
    bool sendControlChange(uint8_t ch, uint8_t cc, uint8_t value) override {
        if (cc == 123) {
            assert(value == 0);
            ++panicAttempts;
            if (blockPanic) return false;
            if (cable) {
                panicMask |= 1u << ch;
                for (bool &note : held[ch]) note = false;
            }
        }
        return record(Message::Control, ch, cc, value);
    }
    bool sendPitchBend(uint8_t ch, uint16_t amount) override {
        ++attempts;
        if (blockBend) return false;
        if (cable) { ++bends; bend = amount; }
        return record(Message::Bend, ch, amount);
    }
    bool sendStop() override { if (cable) ++stops; return record(Message::Stop); }
    bool sendStart() override { return !blockStart && record(Message::Start); }
    bool sendTimingClock() override { if (cable) ++clocks; return record(Message::Clock); }
    bool sendContinue() override { return record(Message::Continue); }
    bool sendSongPositionPointer(uint16_t beats) override {
        return record(Message::Position, 0, beats);
    }
    void flush() override {}
    void silent() const {
        for (const auto& channel : held) for (bool note : channel) assert(!note);
    }
};

} // namespace MidiTest
