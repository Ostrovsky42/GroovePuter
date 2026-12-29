#include <cassert>
#include <cstdio>

#include "midi_trace_receiver.h"
#include "src/midi/dx_output_bench.h"
#include "src/midi/scheduled_musical_event_queue.h"
#include "src/midi/midi_out_destination.h"
#include "src/midi/midi_pattern_startup_routes.h"
#include "src/midi/tee_midi_transport.h"
#include "src/midi/usb_midi_output.h"
#include "src/platform/cardputer_uart_midi_transport.h"

namespace {
using namespace GroovePuterMidi;
using namespace MidiTest;
using Port = MidiOutDestination;
using Source = MusicalEventSource;
using Type = MusicalEventType;
using Target = MusicalEventTarget;
using Trace = std::vector<Packet>;

constexpr MusicalEvent play(Type type, uint8_t key = 60, uint8_t velocity = 0) {
    return {type, Source::PatternPlayer, Target::Dx, 0, key, velocity};
}

struct Legacy {
    Receiver usb{false}, din{true};
    TeeMidiTransport wire{usb, din};
    UsbMidiOutput output{wire};
    explicit Legacy(Port port) {
        MidiOutputRouteProjection routes{};
        routes.patternDx = {true, 9};
        midiPatternStartupRouteRuntime().publish(routes, {});
        wire.setPrimaryEnabled(midiOutUsesUsb(port));
        wire.setSecondaryEnabled(midiOutUsesDin(port));
        assert(output.begin());
        output.pollConnection();
    }
    void time(uint32_t us) { usb.now = din.now = us; }
};

// Existing USB, DIN and USB+DIN presets must keep their identical wire channel.
void healthyLegacyTraces() {
    for (auto port : {Port::Usb, Port::Din, Port::UsbAndDin}) {
        Legacy r(port);
        r.time(10);
        assert(r.wire.sendStart());
        r.time(20);
        r.output.handleMusicalEvent(play(Type::NoteOn, 60, 87));
        r.time(30);
        assert(r.wire.sendTimingClock());
        r.time(40);
        r.output.handleMusicalEvent(play(Type::NoteOff, 60, 32));
        r.time(50);
        assert(r.wire.sendStop());
        for (auto* rx : {&r.usb, &r.din}) {
            const bool d = rx->isDin;
            const Trace expected = {
                {d, Message::Start, 10}, {d, Message::On, 20, 9, 60, 87},
                {d, Message::Clock, 30}, {d, Message::Off, 40, 9, 60, 32},
                {d, Message::Stop, 50}};
            const bool enabled = d ? port != Port::Usb : port != Port::Din;
            assert(rx->trace == (enabled ? expected : Trace{}));
            rx->silent();
        }
    }
}

using Sync = MidiTransportEventType;

constexpr MusicalEvent live(Type type, uint8_t note = 60, uint8_t velocity = 0) {
    return {type, Source::PerformanceKeyboard, Target::Dx, 0, note, velocity};
}

struct Rig {
    Receiver usb{false}, din{true};
    DxOutputBench bench{usb, din};
    explicit Rig(bool computer = true) { bench.setComputerRole(computer); }
    void event(MusicalEvent e, uint32_t id = 1, uint32_t generation = 0) {
        bench.handleMusicalEvent(e, id, generation);
    }
    void tick(uint32_t us) {
        usb.now = din.now = us;
        bench.service(us);
    }
    void silent() const {
        usb.silent();
        din.silent();
        assert(!bench.usb().voiceCount() && !bench.din().voiceCount());
        assert(!bench.usb().ownedChannels() && !bench.din().ownedChannels());
        assert(!usb.panicAttempts && !din.panicAttempts);
    }
};

void controlSetup() {
    Rig r;
    r.bench.transport(Sync::Start);
    r.tick(10);
    r.event(play(Type::NoteOn, 60, 87));
    r.tick(20);
    r.bench.transport(Sync::Clock);
    r.tick(30);
    r.bench.transport(Sync::Continue);
    r.bench.songPosition(5);
    r.tick(35);
    r.event(play(Type::NoteOff, 60, 32));
    r.tick(40);
    r.bench.transport(Sync::Stop);
    r.tick(50);
    assert((r.usb.trace == Trace{{false, Message::On, 20, 2, 60, 87},
                                 {false, Message::Off, 40, 2, 60, 32}}));
    assert((r.din.trace == Trace{{true, Message::Start, 10},
                                 {true, Message::On, 20, 9, 60, 87},
                                 {true, Message::Clock, 30},
                                 {true, Message::Off, 40, 9, 60, 32},
                                 {true, Message::Stop, 50}}));
    r.silent();
}

void refusedAttackHasNoRelease() {
    for (bool refuseUsb : {false, true}) {
        Rig r;
        Receiver& bad = refuseUsb ? r.usb : r.din;
        Receiver& good = refuseUsb ? r.din : r.usb;
        bad.blockOn = true;
        r.event(play(Type::NoteOn, 60, 87));
        r.tick(10);
        assert(bad.onAttempts == 1 && !bad.ons && good.ons == 1);
        assert((refuseUsb ? r.bench.usb() : r.bench.din()).diagnostics().droppedAttacks == 1);
        bad.blockOn = false;
        r.event(play(Type::NoteOff));
        r.tick(20);
        assert(!bad.offAttempts && good.offs == 1);
        r.silent();
    }
}

void selectiveMuteAndIdentity() {
    Rig r;
    r.event(play(Type::NoteOn, 60, 87));
    r.tick(10);
    r.event(live(Type::NoteOn, 60, 100));
    r.tick(20);
    assert(r.din.ons == 1 && r.usb.ons == 1);
    assert(r.bench.din().ownerCount(9, 60) == 2 && r.bench.usb().ownerCount(2, 60) == 1);
    r.bench.mutePlay(true, 1);
    r.tick(30);
    assert(r.usb.offs == 1 && !r.din.offs && r.din.held[9][60]);
    r.event(live(Type::NoteOff), 2);
    r.tick(40);
    assert(!r.din.offs);
    r.event(live(Type::NoteOff));
    r.tick(50);
    assert(r.din.offs == 1);
    r.silent();
}

// Both gestures can be queued while a packet interval is still running.
// A single accepted write must bind *all* owners before the next mute.
void simultaneousOwnersOnPacedWire() {
    Rig r;
    DxOutputRoutes routes;
    routes.usb.live = true;
    assert(r.bench.stageRoutes(routes) && r.bench.applyRoutes(false, false));
    r.usb.pacer = UsbMidiPacketPacer{100};
    r.event(play(Type::NoteOn, 60, 87));
    r.event(live(Type::NoteOn, 60, 90));
    r.tick(10);
    assert(r.bench.usb().ownerCount(2, 60) == 2);
    r.bench.mutePlay(true, 1);
    r.tick(110);
    assert(r.usb.ons == 1 && !r.usb.offAttempts && r.usb.held[2][60]);
    r.event(live(Type::NoteOff));
    r.tick(210);
    r.silent();
}

void releaseWhileClockQueueFull() {
    Rig r;
    r.event(play(Type::NoteOn, 60, 87));
    r.tick(10);
    r.event(play(Type::NoteOff));
    for (int i = 0; i < 8; ++i) r.bench.transport(Sync::Clock);
    r.tick(20);
    assert(r.din.offs == 1 && r.din.clocks > 0);
    assert(r.din.offs + r.din.clocks <= DxOutputBench::kWriteBudget);
    r.tick(30);
    r.tick(40);
    assert(r.din.clocks == 8);
    r.silent();
}

void orderedRestartAndRefusedStart() {
    Rig r;
    r.bench.stop();
    r.bench.transport(Sync::Start);
    r.bench.transport(Sync::Clock);
    r.event(play(Type::NoteOn, 60, 99), 1, 1);
    r.din.blockStart = true;
    r.tick(10);
    assert((r.din.trace == Trace{{true, Message::Stop, 10}}));
    assert(r.usb.held[2][60]);
    r.tick(20);
    assert(r.din.trace.size() == 1);
    r.din.blockStart = false;
    r.tick(30);
    assert((r.din.trace == Trace{{true, Message::Stop, 10}, {true, Message::Start, 30},
                                 {true, Message::Clock, 30}, {true, Message::On, 30, 9, 60, 99}}));
    r.bench.stop();
    r.tick(40);
    r.silent();
}

void independentReleaseRetries() {
    for (bool refuseUsb : {false, true}) {
        Rig r;
        Receiver& bad = refuseUsb ? r.usb : r.din;
        Receiver& good = refuseUsb ? r.din : r.usb;
        const uint32_t start = UINT32_MAX - 3000;
        r.event(play(Type::NoteOn, 60, 87));
        r.tick(start - 100);
        bad.blockOff = true;
        r.event(play(Type::NoteOff));
        r.tick(start);
        assert(bad.offAttempts == 1 && good.offs == 1);
        r.event(play(Type::NoteOn, 60, 88), 2);
        r.event(play(Type::NoteOn, 64, 90), 3);
        r.tick(start + 4999);
        assert(bad.onAttempts == 2 && bad.ons == 2 && bad.offAttempts == 1);
        assert(good.ons == 3 && good.offs == 1);
        r.tick(start + 5000);
        r.tick(start + 14999);
        assert(bad.offAttempts == 2);
        r.tick(start + 15000);
        r.tick(start + 34999);
        assert(bad.offAttempts == 3);
        bad.blockOff = false;
        r.tick(start + 35000);
        assert(bad.offs == 1 && bad.ons == 3 && good.offs == 1);
        r.event(play(Type::NoteOff), 2);
        r.event(play(Type::NoteOff, 64), 3);
        r.tick(start + 36000);
        r.silent();
    }
}

void independentPoolAndWorkLimit() {
    Rig r;
    for (uint8_t i = 0; i < DxOutputBench::kVoiceCapacity; ++i)
        r.event(live(Type::NoteOn, 30+i, 80), i);
    r.tick(10);
    assert(r.din.ons && r.din.ons <= DxOutputBench::kWriteBudget);
    for (uint32_t i = 0; i < 40; ++i) r.tick(20+i);
    r.event(play(Type::NoteOn, 100, 100));
    r.tick(100);
    assert(r.usb.held[2][100] && !r.din.held[9][100]);
    assert(!r.bench.usb().diagnostics().droppedAttacks);
    assert(r.bench.din().diagnostics().droppedAttacks == 1);
    r.bench.stop();
    for (uint32_t i = 0; i < 40; ++i) r.tick(200+i);
    r.silent();
}

void pacedUsbDoesNotDelayDin() {
    Rig control(false), r;
    r.usb.pacer = UsbMidiPacketPacer{2000};
    for (auto* rig : {&control, &r}) {
        rig->bench.transport(Sync::Start);
        rig->tick(0);
        for (uint32_t i = 0; i < 48; ++i) {
            rig->bench.transport(Sync::Clock);
            rig->event(play(Type::NoteOn, 60 + (i % 4), 90), i);
            rig->tick(i * 1000 + 1);
            rig->event(play(Type::NoteOff, 60 + (i % 4)), i);
            rig->tick(i * 1000 + 500);
        }
        rig->bench.stop();
        rig->tick(51000);
        rig->tick(54000);
        rig->silent();
    }
    assert(control.usb.trace.empty());
    assert(r.din.trace == control.din.trace && r.din.clocks == 48 && r.din.ons == 48);
    assert(r.usb.ons > 0 && r.usb.ons < 48 && !r.usb.clocks);
    assert((r.usb.trace[1] == Packet{false, Message::Off, 2001, 2, 60}));
}

void unplugAndReconnect() {
    for (int mode = 0; mode < 3; ++mode) {
        Rig r;
        r.event(play(Type::NoteOn, 60, 90));
        r.tick(10);
        auto old = r.bench.usb().session();
        r.usb.blocked = true;
        r.event(play(Type::NoteOn, 64, 99), 2);
        r.event(play(Type::NoteOff));
        r.tick(20);
        if (mode == 0) r.usb.cable = false;
        if (mode == 1) r.bench.closeUsbSession();
        if (mode == 2) ++r.usb.epoch; // disconnected and back between service calls
        r.tick(30);
        assert(r.bench.usb().session() != old && r.bench.usb().checkOutput());
        assert(!r.bench.usb().voiceCount() && r.din.held[9][64]);
        assert(r.usb.held[2][60]); // Unreachable hardware may still be sounding.
        r.usb.held[2][60] = false; // Operator silences that receiver separately.
        r.usb.cable = true;
        r.usb.blocked = false;
        r.tick(40);
        r.event(play(Type::NoteOff, 64), 2);
        r.tick(50);
        assert(r.usb.ons == 1 && !r.usb.offAttempts && r.bench.usb().checkOutput());
        r.event(play(Type::NoteOn, 67, 91), 3);
        r.tick(60);
        assert(r.usb.held[2][67] && r.din.held[9][67]);
        r.bench.stop();
        r.tick(70);
        r.silent();
    }
}

void stagedRouteChange() {
    Rig r;
    r.event(play(Type::NoteOn, 60, 111));
    r.tick(10);
    r.usb.blocked = true;
    r.event(play(Type::NoteOn, 65, 112), 2);
    r.tick(20);
    DxOutputRoutes next;
    next.usb.channel = 16;
    assert(!r.bench.stageRoutes(next));
    next.usb.channel = 4;
    next.usb.transpose = -12;
    assert(r.bench.stageRoutes(next));
    assert(!r.bench.stageRoutes({}));
    assert(!r.bench.applyRoutes(true, false));
    assert(!r.bench.stageRoutes({}));
    assert(r.bench.applyRoutes(true, true));
    r.usb.blocked = false;
    r.tick(30);
    assert((r.usb.trace.back() == Packet{false, Message::Off, 30, 2, 60}));
    assert(r.usb.ons == 1 && r.din.ons == 2 && !r.din.offs);
    r.event(play(Type::NoteOn, 67, 98), 3);
    r.tick(40);
    assert(r.usb.held[4][55] && r.din.held[9][67]);
    next.din.live = false;
    assert(r.bench.stageRoutes(next));
    assert(r.bench.applyRoutes(false, false));
    r.tick(50);
    assert(r.usb.held[4][55] && r.din.held[9][67]);
    r.event(play(Type::NoteOff, 67), 3);
    r.tick(60);
    assert((r.usb.trace.back() == Packet{false, Message::Off, 60, 4, 55}));
    r.bench.stop();
    r.tick(70);
    r.silent();
}

void generationBarrier() {
    Rig r;
    ScheduledMusicalEventQueue queue;
    assert(queue.tryPush(play(Type::NoteOn, 60, 87), 1, 0));
    ScheduledMusicalEvent stale{};
    assert(queue.tryPop(stale));
    r.usb.blocked = true;
    r.event(stale.event, stale.publicationSequence, stale.generation);
    r.tick(10);
    assert(queue.tryPush(play(Type::AllNotesOff), 1, 1));
    assert(queue.takePendingAllNotesOffMask() == queue.kDxMask);
    auto generation = queue.generationFor(Target::Dx);
    r.bench.mutePlay(true, generation);
    r.bench.mutePlay(false, generation);
    r.event(stale.event, stale.publicationSequence, stale.generation);
    r.usb.blocked = false;
    r.tick(20);
    assert(!r.usb.ons && r.din.ons == 1 && r.din.offs == 1);
    r.event(play(Type::NoteOn, 60, 88), 1, generation);
    r.tick(30);
    r.event(play(Type::NoteOff), 1, stale.generation);
    r.tick(40);
    assert(r.usb.held[2][60] && r.din.held[9][60]);
    r.bench.stop();
    r.event(play(Type::NoteOn, 70, 88), 2, generation);
    r.tick(50);
    assert(r.usb.ons == 1 && r.din.ons == 2);
    r.silent();
}

void allowedMessagesAndClockSource() {
    Rig r;
    DxOutputRoutes routes;
    routes.usb.sync = true;
    assert(r.bench.stageRoutes(routes) && r.bench.applyRoutes(false, false));
    r.event(live(Type::ControlChange, 26, 1));
    r.event(live(Type::PitchBend));
    auto answer = live(Type::NoteOn, 60, 80);
    answer.flags = kMusicalEventAnswerFollowDx;
    r.event(answer);
    answer.flags = kMusicalEventWireChannel | kMusicalEventLoopLane;
    r.event(answer);
    answer.flags = 0;
    answer.target = Target::SynthA;
    r.event(answer);
    r.bench.songPosition(20000);
    r.bench.transport(Sync::Continue);
    r.tick(5);
    assert((r.usb.trace == Trace{{false, Message::Position, 5, 0, 16383},
                                 {false, Message::Continue, 5}}));
    assert(r.din.trace.empty());
    r.bench.transport(Sync::Clock);
    for (auto source : {TransportClockSource::DinExternal, TransportClockSource::UsbExternal}) {
        r.bench.setClockSource(source);
        r.bench.transport(Sync::Start);
        r.bench.transport(Sync::Clock);
        r.bench.songPosition(10);
        r.bench.transport(Sync::Continue);
        r.bench.transport(Sync::Stop);
        r.tick(20);
    }
    assert(r.usb.trace.size() == 2 && r.din.trace.empty());
    r.silent();
}

void actualUartReserveAndRealtime() {
    Receiver usb{false};
    CardputerUartMidiTransport uart;
    assert(uart.begin());
    DxOutputBench bench(usb, uart);
    bench.handleMusicalEvent(play(Type::NoteOn, 60, 90), 1, 0);
    bench.service(0);
    assert(uart.pendingBytes() == 3 && !usb.ons);
    while (uart.sendNoteOn(0, 64, 99)) {}
    assert(uart.pendingBytes() == 207);
    bench.handleMusicalEvent(play(Type::NoteOff), 1, 0);
    bench.transport(Sync::Clock);
    bench.service(10);
    assert(uart.pendingBytes() == 211 && !uart.deferredNoteOffs());
    assert(!bench.din().voiceCount() && !uart.diagnostics().droppedRealtime);
}

} // namespace

int main() {
    healthyLegacyTraces();
    controlSetup();
    refusedAttackHasNoRelease();
    selectiveMuteAndIdentity();
    simultaneousOwnersOnPacedWire();
    releaseWhileClockQueueFull();
    orderedRestartAndRefusedStart();
    independentReleaseRetries();
    independentPoolAndWorkLimit();
    pacedUsbDoesNotDelayDin();
    unplugAndReconnect();
    stagedRouteChange();
    generationBarrier();
    allowedMessagesAndClockSource();
    actualUartReserveAndRealtime();
    std::printf("DX split bench PASS (%zu bytes, legacy USB/DIN/USB+DIN preserved)\n",
                sizeof(DxOutputBench));
}
