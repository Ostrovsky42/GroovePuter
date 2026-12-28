#include "cardputer_uart_midi_transport.h"

#if defined(ARDUINO_M5STACK_CARDPUTER)
#include <Arduino.h>
#include <HardwareSerial.h>
#endif

namespace GroovePuterMidi {
namespace {

constexpr uint8_t kStatusNoteOff = 0x80;
constexpr uint8_t kStatusNoteOn = 0x90;
constexpr uint8_t kStatusControlChange = 0xB0;
constexpr uint8_t kStatusSongPositionPointer = 0xF2;
constexpr uint8_t kStatusTimingClock = 0xF8;
constexpr uint8_t kStatusStart = 0xFA;
constexpr uint8_t kStatusContinue = 0xFB;
constexpr uint8_t kStatusStop = 0xFC;

uint8_t clampChannel(uint8_t channel) { return channel & 0x0Fu; }
uint8_t clampDataByte(uint8_t value) { return value & 0x7Fu; }

#if defined(ARDUINO_M5STACK_CARDPUTER)
// UART1 is free on Cardputer ADV: UART0 is the USB CDC console.
HardwareSerial& uart() {
    static HardwareSerial port(1);
    return port;
}
#endif

}  // namespace

bool CardputerUartMidiTransport::begin() {
    if (begun_) return true;
    core_.reset();
    deferredCount_ = 0;
    panicChannels_ = 0;
    stopPending_ = false;
    driverDepth_.reset();
#if defined(ARDUINO_M5STACK_CARDPUTER)
    // service() paces itself with availableForWrite(), which is only
    // meaningful when the driver owns a TX buffer. Sizing it explicitly keeps
    // that contract independent of the core's default, which has been zero on
    // some arduino-esp32 releases - and a zero-sized buffer reports no room
    // forever, so nothing would ever drain. Must precede begin().
    uart().setTxBufferSize(kCardputerUartMidiTxBufferBytes);
    uart().begin(static_cast<unsigned long>(kUartMidiBaud),
                 SERIAL_8N1,
                 kCardputerUartMidiRxPin,
                 kCardputerUartMidiTxPin);
    // HardwareSerial::begin returns void. Its bool conversion checks that
    // the driver was actually installed, without claiming a cable is present.
    begun_ = static_cast<bool>(uart());
#else
    // Host builds have no UART. The transport stays queue-only so the
    // ownership and routing layers above remain testable off target.
    begun_ = true;
#endif
    return begun_;
}

bool CardputerUartMidiTransport::queueChannelMessage(
    uint8_t status,
    uint8_t zeroBasedChannel,
    uint8_t data1,
    uint8_t data2,
    UartMidiPriority priority) {
    if (!begun_) return false;
    const uint8_t bytes[3] = {
        static_cast<uint8_t>(status | clampChannel(zeroBasedChannel)),
        clampDataByte(data1),
        clampDataByte(data2),
    };
    return core_.enqueue(bytes, sizeof(bytes), priority);
}

bool CardputerUartMidiTransport::sendNoteOn(uint8_t zeroBasedChannel,
                                            uint8_t note,
                                            uint8_t velocity) {
    if (panicChannels_ & (1u << clampChannel(zeroBasedChannel))) return false;
    // Musical priority: a refused NoteOn never reached the wire, so it carries
    // no cleanup obligation.
    return queueChannelMessage(kStatusNoteOn, zeroBasedChannel, note, velocity,
                               UartMidiPriority::Musical);
}

bool CardputerUartMidiTransport::sendNoteOff(uint8_t zeroBasedChannel,
                                             uint8_t note,
                                             uint8_t velocity) {
    // Critical: dropping this is what strands a sounding note.
    if (queueChannelMessage(kStatusNoteOff, zeroBasedChannel, note, velocity,
                            UartMidiPriority::Critical)) {
        return true;
    }
    // The reserve is exhausted. Nobody upstream will retry this for us, so the
    // note is remembered here and retried until the wire takes it.
    return deferNoteOff(clampChannel(zeroBasedChannel), clampDataByte(note));
}

bool CardputerUartMidiTransport::sendPitchBend(uint8_t zeroBasedChannel,
                                               uint16_t value14) {
    if (value14 > 16383u) value14 = 16383u;
    return queueChannelMessage(0xE0u, zeroBasedChannel,
                               static_cast<uint8_t>(value14 & 0x7fu),
                               static_cast<uint8_t>((value14 >> 7u) & 0x7fu),
                               UartMidiPriority::Musical);
}

bool CardputerUartMidiTransport::deferNoteOff(uint8_t channel, uint8_t note) {
    if (!begun_) return false;
    // Taking responsibility for delivery is success from the caller's point of
    // view: the message will reach the wire from service(). Reporting failure
    // here would make the owner keep the note pending and send the NoteOff a
    // second time once the queue drained - and, in DIN-only operation where
    // this endpoint is authoritative, would block the lane's next acquire.
    for (std::size_t i = 0; i < deferredCount_; ++i) {
        if (deferred_[i].channel == channel && deferred_[i].note == note) {
            return true;
        }
    }
    if (deferredCount_ >= kDeferredNoteOffCapacity) {
        // The exact note is no longer recoverable, so this is a real failure.
        // The channel-wide recovery still prevents anything being left
        // sounding.
        panicChannels_ |= static_cast<uint16_t>(1u << channel);
        return false;
    }
    deferred_[deferredCount_].channel = channel;
    deferred_[deferredCount_].note = note;
    ++deferredCount_;
    return true;
}

void CardputerUartMidiTransport::retryDeferredNoteOffs() {
    std::size_t i = 0;
    while (i < deferredCount_) {
        const uint8_t bytes[3] = {
            static_cast<uint8_t>(kStatusNoteOff | deferred_[i].channel),
            deferred_[i].note,
            0,
        };
        if (!core_.enqueue(bytes, sizeof(bytes), UartMidiPriority::Critical)) {
            // Still no room; keep it and try again on the next service().
            ++i;
            continue;
        }
        deferred_[i] = deferred_[deferredCount_ - 1];
        --deferredCount_;
    }
}

void CardputerUartMidiTransport::retryChannelPanics() {
    if (panicChannels_ == 0) return;
    for (uint8_t channel = 0; channel < 16; ++channel) {
        const uint16_t mask = static_cast<uint16_t>(1u << channel);
        if ((panicChannels_ & mask) == 0) continue;
        const uint8_t bytes[3] = {
            static_cast<uint8_t>(kStatusControlChange | channel), 123, 0,
        };
        if (!core_.enqueue(bytes, sizeof(bytes), UartMidiPriority::Critical)) {
            return;
        }
        panicChannels_ &= static_cast<uint16_t>(~mask);
    }
}

bool CardputerUartMidiTransport::sendControlChange(uint8_t zeroBasedChannel,
                                                   uint8_t controller,
                                                   uint8_t value) {
    if (queueChannelMessage(kStatusControlChange, zeroBasedChannel,
                            controller, value, UartMidiPriority::Critical)) return true;
    // A successful USB write can mask a full DIN queue. Retain CC123 locally,
    // just like a deferred NoteOff, until service() has room to send it.
    if (!begun_ || controller != 123 || value != 0) return false;
    requestChannelPanics(static_cast<uint16_t>(1u << clampChannel(zeroBasedChannel)));
    return true;
}

bool CardputerUartMidiTransport::sendTimingClock() {
    return begun_ && core_.enqueueRealtime(kStatusTimingClock);
}

bool CardputerUartMidiTransport::sendStart() {
    return begun_ && core_.enqueueRealtime(kStatusStart);
}

bool CardputerUartMidiTransport::sendContinue() {
    return begun_ && core_.enqueueRealtime(kStatusContinue);
}

bool CardputerUartMidiTransport::sendStop() {
    return begun_ && core_.enqueueRealtime(kStatusStop);
}

bool CardputerUartMidiTransport::sendSongPositionPointer(uint16_t midiBeats) {
    if (!begun_) return false;
    const uint16_t beats = midiBeats & 0x3FFFu;
    const uint8_t bytes[3] = {
        kStatusSongPositionPointer,
        static_cast<uint8_t>(beats & 0x7Fu),
        static_cast<uint8_t>((beats >> 7) & 0x7Fu),
    };
    return core_.enqueue(bytes, sizeof(bytes), UartMidiPriority::Critical);
}

void CardputerUartMidiTransport::service() {
    if (!begun_) return;
    // Recovery first: a NoteOff that lost the race for the reserve must reach
    // the wire ahead of new musical traffic, otherwise a saturated link keeps
    // deferring it indefinitely.
    if (stopPending_ && core_.enqueueRealtime(kStatusStop)) stopPending_ = false;
    retryDeferredNoteOffs();
    retryChannelPanics();
    if (core_.empty()) return;
#if defined(ARDUINO_M5STACK_CARDPUTER)
    core_.drain(
        [this](const uint8_t* data, std::size_t length) -> std::size_t {
            // Never offer more than the driver can take without blocking:
            // write() blocks once its own buffer is full, and blocking here
            // would stall the dispatcher on a 320 us-per-byte wire. Also keep
            // the driver shallow, so the core's realtime lane (Clock) is never
            // more than kUartMidiDriverDepthBytes of wire time behind.
            const uint32_t nowUs = micros();
            const int room = uart().availableForWrite();
            if (room <= 0) return 0;
            std::size_t writable = static_cast<std::size_t>(room);
            const std::size_t depthRoom = driverDepth_.room(nowUs);
            if (writable > depthRoom) writable = depthRoom;
            if (writable > length) writable = length;
            if (writable == 0) return 0;
            const std::size_t written = uart().write(data, writable);
            driverDepth_.commit(written, nowUs);
            return written;
        },
        kCardputerUartMidiDrainBudget);
#else
    core_.drain(
        [](const uint8_t*, std::size_t length) -> std::size_t { return length; },
        kCardputerUartMidiDrainBudget);
#endif
}

bool CardputerUartMidiTransport::readByte(uint8_t& out) {
    if (!begun_) return false;
#if defined(ARDUINO_M5STACK_CARDPUTER)
    if (uart().available() <= 0) return false;
    const int value = uart().read();
    if (value < 0) return false;
    out = static_cast<uint8_t>(value);
    return true;
#else
    (void)out;
    return false;
#endif
}

CardputerUartMidiTransport& cardputerUartMidiTransport() {
    static CardputerUartMidiTransport transport;
    return transport;
}

}  // namespace GroovePuterMidi
