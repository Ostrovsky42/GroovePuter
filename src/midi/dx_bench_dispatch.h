#pragma once
#ifndef GROOVEPUTER_DX_BENCH_DISPATCH_H
#define GROOVEPUTER_DX_BENCH_DISPATCH_H

#include "dx_output_bench.h"
#include "midi_out_destination.h"

namespace GroovePuterMidi {

// Only the dedicated test build instantiates this adapter. Its legacy tee is
// disabled on both wires. Normal firmware retains all existing destinations.
class DxBenchDispatch {
    using Source = MusicalEventSource;
    using Type = MusicalEventType;
    using Sync = MidiTransportEventType;
public:
    DxBenchDispatch(IMidiTransport& usb, IMidiTransport& din) : bench_(usb, din) {}

    void configure(const MidiOutputSettings& settings, bool computer,
                   MidiOutDestination destination) {
        const bool armed = settings.enabled && computer &&
            settings.profile == MidiDeviceProfile::SeqtrakNative &&
            destination == MidiOutDestination::UsbAndDin;
        if (active_ && !armed) transport(Sync::Stop);
        // A wiring change must drain releases even when no longer armed.
        bench_.setComputerRole(computer);
        if (live_ && !settings.liveEnabled) panic(false);
        active_ = armed;
        live_ = settings.liveEnabled;
    }
    bool active() const { return active_; }
    bool checkOutput() const { return bench_.usb().checkOutput() || bench_.din().checkOutput(); }
    void setClockSource(TransportClockSource source) { bench_.setClockSource(source); }
    void service(uint32_t now) { bench_.service(now); }

    void transport(Sync type) {
        if (!active_) return;
        if (type == Sync::Stop) {
            ++playGeneration_;
            ++liveGeneration_;
            count_ = 0;
        }
        bench_.transport(type);
    }

    void songPosition(uint16_t beats) {
        if (active_) bench_.songPosition(beats);
    }

    // The dispatcher has already checked queue generations before delivery.
    // Independently advance the affected lane on a queue barrier or panic.
    void panic(bool play) {
        for (int i = count_ - 1; i >= 0; --i)
            if ((presses_[i].source == Source::PatternPlayer) == play) erase(i);
        const auto source = play ? Source::PatternPlayer : Source::PerformanceKeyboard;
        auto& generation = play ? playGeneration_ : liveGeneration_;
        bench_.handleMusicalEvent({Type::AllNotesOff, source, MusicalEventTarget::Dx},
                                  0, ++generation);
    }

    void event(const MusicalEvent& e) {
        const bool play = e.source == Source::PatternPlayer;
        if (!active_ || e.target != MusicalEventTarget::Dx ||
            (!play && (!live_ || (e.source != Source::PerformanceKeyboard &&
                                 e.source != Source::PerformanceKeyboardPoly))) ||
            (e.flags & (kMusicalEventWireChannel | kMusicalEventAnswerFollowDx |
                        kMusicalEventLoopLane))) return;
        if (e.type == Type::AllNotesOff) return panic(play);
        const uint32_t generation = play ? playGeneration_ : liveGeneration_;
        if (e.type == Type::NoteOn && e.velocity) {
            if (count_ == kSlots) {
                ++overflow_;
                return;
            }
            presses_[count_++] = {++serial_, e.source, e.channel, e.note};
            bench_.handleMusicalEvent(e, serial_, generation);
        } else if (e.type == Type::NoteOff || e.type == Type::NoteOn) {
            // The producer numbers On and Off separately. Resolve an Off by
            // the original key in FIFO order, never by its publication id.
            for (uint8_t i = 0; i < count_; ++i) {
                const auto& press = presses_[i];
                if (press.source != e.source || press.channel != e.channel ||
                    press.note != e.note) continue;
                bench_.handleMusicalEvent(e, press.id, generation);
                erase(i);
                break;
            }
        }
    }

    uint32_t droppedPresses() const { return overflow_; }

private:
    struct Press {
        uint32_t id;
        Source source;
        uint8_t channel;
        uint8_t note;
    };
    void erase(uint8_t i) {
        --count_;
        for (; i < count_; ++i) presses_[i] = presses_[i + 1];
    }
    static constexpr uint8_t kSlots = 2 * DxOutputBench::kVoiceCapacity;
    DxOutputBench bench_;
    Press presses_[kSlots]{};
    uint32_t serial_ = 0, playGeneration_ = 0, liveGeneration_ = 0, overflow_ = 0;
    uint8_t count_ = 0;
    bool active_ = false, live_ = false;
};
static_assert(sizeof(DxBenchDispatch) <= 3072, "DX bench with key tracking must fit 3 KiB");
}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_DX_BENCH_DISPATCH_H
