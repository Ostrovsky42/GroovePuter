#pragma once
#ifndef GROOVEPUTER_CARDPUTER_UART_MIDI_TRANSPORT_H
#define GROOVEPUTER_CARDPUTER_UART_MIDI_TRANSPORT_H

#include <cstddef>
#include <cstdint>

#include "src/midi/midi_transport.h"
#include "src/midi/uart_midi_transport_core.h"

namespace GroovePuterMidi {

// DIN MIDI output over the Cardputer ADV Grove UART, as proven by the SAM2695
// H0 smoke test: GPIO1 RX, GPIO2 TX, 31250 baud, 8N1.
//
// The link is write-only in the sense that matters here. There is no
// acknowledgement, so `mounted()` reports only that the port was opened and
// `linkKind()` is Unverifiable; nothing downstream may render this endpoint as
// connected.
//
// The M5Stack Unit MIDI in SEPARATE mode drives the onboard SAM2695 and the
// DIN OUT jack from the same TX line. They are one endpoint with two
// consumers, not two endpoints: no routing can address them separately, and
// the local synth will audibly play whatever is sent to DIN OUT.
constexpr int kCardputerUartMidiRxPin = 1;
constexpr int kCardputerUartMidiTxPin = 2;

// Bounded work per drain call. At 320 us per byte this is about 10 ms of wire
// time, so a saturated link cannot starve the dispatcher.
constexpr std::size_t kCardputerUartMidiDrainBudget = 32;

// Explicit driver TX buffer. service() paces itself with availableForWrite(),
// which reports nothing usable when the driver has no buffer of its own.
constexpr std::size_t kCardputerUartMidiTxBufferBytes = 256;

class CardputerUartMidiTransport final : public IMidiTransport {
public:
    bool begin() override;
    bool mounted() const override { return begun_; }

    MidiTransportLink linkKind() const override {
        return MidiTransportLink::Unverifiable;
    }

    bool sendNoteOn(uint8_t zeroBasedChannel,
                    uint8_t note,
                    uint8_t velocity) override;
    bool sendNoteOff(uint8_t zeroBasedChannel,
                     uint8_t note,
                     uint8_t velocity) override;
    bool sendPitchBend(uint8_t zeroBasedChannel, uint16_t value14) override;
    bool sendControlChange(uint8_t zeroBasedChannel,
                           uint8_t controller,
                           uint8_t value) override;

    bool sendTimingClock() override;
    bool sendStart() override;
    bool sendContinue() override;
    bool sendStop() override;
    bool sendSongPositionPointer(uint16_t midiBeats) override;

    // Queue only. The wire is drained by service(), never by the musical path.
    void flush() override {}

    // Moves queued bytes to the UART as far as the driver accepts them. Call
    // from the dispatcher loop, not from the audio callback.
    void service();

    // Next received DIN byte, if any. Non-blocking; call from the dispatcher.
    bool readByte(uint8_t& out);

    const UartMidiDiagnostics& diagnostics() const {
        return core_.diagnostics();
    }
    std::size_t pendingBytes() const { return core_.pendingBytes(); }

    // Deferred NoteOff bookkeeping, exposed for diagnostics and tests.
    std::size_t deferredNoteOffs() const { return deferredCount_; }
    uint16_t channelsAwaitingPanic() const { return panicChannels_; }
    // Channel-wide all-notes-off for every channel in `mask`. Queued and retried by
    // service() until the ring takes it, so a full ring cannot drop it.
    void requestChannelPanics(uint16_t mask) { panicChannels_ |= mask; }
    // Realtime Stop (0xFC), retried by service() until the realtime lane takes
    // it. Used when PROJECT -> MIDI OUT switches DIN off, so a follower on this
    // wire stops instead of waiting for clock forever.
    void requestStop() { stopPending_ = true; }
    bool stopPending() const { return stopPending_; }

private:
    bool queueChannelMessage(uint8_t status,
                             uint8_t zeroBasedChannel,
                             uint8_t data1,
                             uint8_t data2,
                             UartMidiPriority priority);

    bool deferNoteOff(uint8_t channel, uint8_t note);
    void retryDeferredNoteOffs();
    void retryChannelPanics();

    // A DIN wire carries about 1040 three-byte messages per second, well below
    // what dense pattern and SMF material emits, so the queue does saturate.
    // The tee deliberately hides this endpoint's rejections from the musical
    // owner - escalating them would make the SMF path resend notes the USB
    // wire already delivered - which means a dropped NoteOff has no owner to
    // retry it and would strand a sounding note on the synth.
    //
    // This endpoint therefore owns its own recovery: a rejected NoteOff is
    // remembered and retried from service() until the wire takes it.
    static constexpr std::size_t kDeferredNoteOffCapacity = 64;

    struct DeferredNoteOff {
        uint8_t channel;
        uint8_t note;
    };

    UartMidiTransportCore core_;
    DeferredNoteOff deferred_[kDeferredNoteOffCapacity]{};
    std::size_t deferredCount_{0};
    // Set when the deferred table itself overflows. The exact note is no
    // longer recoverable, so the channel gets the same terminal all-notes-off
    // treatment the SMF cleanup path already uses.
    uint16_t panicChannels_{0};
    bool stopPending_{false};
    bool begun_{false};
    // Bounds what sits in the UART driver ahead of the next Clock byte; see
    // kUartMidiDriverDepthBytes.
    UartMidiWireDepthLimiter driverDepth_{};
};

// Process-wide DIN endpoint transport. Declared here so the dispatcher and the
// diagnostics surface share one instance.
CardputerUartMidiTransport& cardputerUartMidiTransport();

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_CARDPUTER_UART_MIDI_TRANSPORT_H
