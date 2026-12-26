#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "midi_input_parser.h"
#include "midi_input_queue.h"
#include "midi_io_state.h"

namespace GroovePuterMidi {
// BLE-MIDI's 13-bit timestamp is a sender clock, unrelated to micros(). Keep
// arrival order and use the local capture time for the existing latency path.
// Validate the entire packet before publishing anything (no orphan attack if
// the final release is truncated). Running status is local to one packet.
template<class Emit>
bool decodeBleMidi(const uint8_t* bytes, size_t length, uint32_t generation,
                   uint32_t arrivalUs, Emit emit) {
    if (!bytes || length < 3 || (bytes[0] & 0xc0) != 0x80 || bytes[1] < 128) return false;
    MidiInputParser parser;
    parser.reset({InputSource::Ble, generation});
    for (int pass = 0; pass < 2; ++pass) {
        uint8_t status = 0;
        for (size_t i = 1; i < length;) {
            if (bytes[i] >= 128) {
                ++i;  // timestamp low (including rollover)
                if (i == length) return false;
                if (bytes[i] >= 0xf8) { ++i; continue; } // no BLE clock or transport
                if (bytes[i] >= 0xf0) return false; // SysEx and system common unsupported
                if (bytes[i] >= 128) status = bytes[i++];
            }
            if (!status) return false;
            const uint8_t type = status >> 4;
            const size_t count = type == 12 || type == 13 ? 1 : 2;
            if (length - i < count || bytes[i] >= 128 ||
                (count == 2 && bytes[i+1] >= 128)) return false;
            if (pass && count == 2) {
                const uint8_t packet[4]{type, status, bytes[i], bytes[i+1]};
                auto parsed = parser.usbPacket(packet, arrivalUs);
                if (parsed.hasInput) emit(parsed.input);
            }
            i += count;
        }
    }
    return true;
}

class BleMidiInbox {
public:
    static constexpr size_t kMaxSize = 64, kCapacity = 8;
    // Low bit means online. A discontinuity always bumps generation, even if
    // disconnect/reconnect occurs between two MIDI task passes.
    uint32_t session() const { return state_.load(std::memory_order_acquire); }
    void link(bool up) {
        auto previous = session();
        while (!state_.compare_exchange_weak(previous, ((previous+2u)&~1u) | uint32_t(up))) {}
    }
    // Single NimBLE host task producer. Never call the router, allocate or block.
    bool receive(const uint8_t* data, size_t n, uint32_t us) {
        const auto epoch = session();
        if (!(epoch&1u)) return false;
        const auto head = head_.load(std::memory_order_relaxed);
        if (!data || !n || n>kMaxSize || head-tail_.load(std::memory_order_acquire)>=kCapacity) {
            ++drops;
            state_.fetch_add(2); // recover BLE owners only, even when a release was lost
            return false;
        }
        auto& slot = slots_[head%kCapacity];
        slot.epoch=epoch; slot.us=us; slot.size=uint8_t(n);
        std::memcpy(slot.bytes,data,n);
        head_.store(head+1,std::memory_order_release);
        ++packets;
        return true;
    }
    // MIDI task only. Bound work and avoid flooding the shared queue on bursts.
    void drain(MidiIoState& io, MidiInputQueue& queue) {
        auto tail = tail_.load(std::memory_order_relaxed);
        for (unsigned i=0; i<4 && tail!=head_.load(std::memory_order_acquire); ++i) {
            auto& slot = slots_[tail%kCapacity];
            if (slot.epoch==session()) {
                if (queue.approximateSize()>MidiInputQueue::kCapacity-kMaxSize/2) break;
                const bool ok=decodeBleMidi(slot.bytes,slot.size,slot.epoch,slot.us,
                    [&](const MidiInputEvent& e) { if (!queue.tryPush(e)) ++drops; });
                if (!ok) { ++malformed; state_.fetch_add(2); }
            }
            tail_.store(++tail,std::memory_order_release);
        }
        io.setBleSession(session());
    }
    std::atomic<uint32_t> packets{0}, drops{0}, malformed{0};
private:
    struct Packet { uint32_t epoch, us; uint8_t size, bytes[kMaxSize]; };
    Packet slots_[kCapacity]{};
    std::atomic<uint32_t> head_{0}, tail_{0}, state_{0};
};
}
