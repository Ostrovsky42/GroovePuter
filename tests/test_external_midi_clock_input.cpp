#include <cassert>
#include <cmath>
#include <cstdint>

#include "src/midi/external_midi_clock_follower.h"
#include "src/midi/external_midi_clock_input.h"

namespace {
using namespace GroovePuterMidi;
using Source = TransportClockSource;
using Type = ExternalMidiTransportEventType;
using Command = ExternalTransportCommand;
constexpr auto usb = Source::UsbExternal;
constexpr auto din = Source::DinExternal;

void twoMasters(Source selected, Source other) {
    ExternalMidiClockInput input;
    ExternalMidiTransportEventQueue queue;
    ExternalMidiClockFollower follower;
    uint32_t now = UINT32_MAX - 100000u;
    unsigned invalidations = 0;
    auto receive = [&](Source port, Type type) {
        return input.push(queue, selected, true, port, type, now,
                          [&] { ++invalidations; });
    };
    // Studio uses USB directly. A USB Start or Continue invalidates its
    // stopped-device read independently of the clock selected for playback.
    assert(!receive(other, Type::Start));
    assert(!receive(other, Type::Continue));
    assert(invalidations == (other == usb ? 2u : 0u));
    assert(queue.approximateSize() == 0);
    assert(receive(selected, Type::Start));
    for (int i = 0; i < 7; ++i) {
        now += 20833u;
        assert(receive(selected, Type::Clock));
        assert(!receive(other, Type::Clock));
    }
    assert(!receive(other, Type::Stop));
    assert(input.otherPortIgnoredCount() == 10 && input.masterIgnoredCount() == 0);
    auto block = follower.processBlock(queue, selected, now);
    assert(block.command == Command::Start && block.estimate.transportRunning);
    assert(block.estimate.state == ExternalClockLockState::Locked);
    assert(block.estimate.pulseCount == 7 && follower.tracker().pulseGapCount() == 0);
    assert(std::fabs(block.estimate.sourceBpmQ16 / 65536.0 - 120.0) < 0.1);

    assert(receive(selected, Type::Stop));
    assert(!receive(other, Type::Continue));
    assert(follower.processBlock(queue, selected, now).command == Command::Stop);
    assert(receive(selected, Type::Continue));
    assert(!receive(other, Type::Stop));
    assert(follower.processBlock(queue, selected, now).command == Command::Continue);
    // The unselected clock must not prevent loss of the selected master.
    for (int i = 0; i < 30; ++i) {
        now += 12000u;
        assert(!receive(other, Type::Clock));
    }
    block = follower.processBlock(queue, selected, now);
    assert(block.command == Command::Stop && block.estimate.state == ExternalClockLockState::Lost);
    assert(block.estimate.pulseCount == 7);
}

void enableBeforeNextBlock(Source port) {
    ExternalMidiClockInput input;
    ExternalMidiTransportEventQueue queue;
    ExternalMidiClockFollower follower;
    follower.processBlock(queue, port, 1000, false);
    unsigned invalidations = 0;
    auto receivedOff = [&](Type type) {
        return input.push(queue, port, false, port, type, 1200, [&] { ++invalidations; });
    };
    // FOLLOW changes after receipt but before render. Only the pulse is for metering.
    assert(!receivedOff(Type::Start));
    assert(!receivedOff(Type::Continue));
    assert(receivedOff(Type::Clock));
    assert(invalidations == (port == usb ? 2u : 0u));
    auto block = follower.processBlock(queue, port, 1300, true);
    assert(block.command == Command::None && !block.estimate.transportRunning);
    assert(block.estimate.pulseCount == 1);
}

void switchWhileQueued(Source oldPort, Source newPort) {
    ExternalMidiClockInput input;
    ExternalMidiTransportEventQueue queue;
    ExternalMidiClockFollower follower;
    auto enqueue = [&](Source port, Type type) {
        assert(input.push(queue, port, true, port, type, 1000, [] {}));
    };
    follower.processBlock(queue, oldPort, 900);
    enqueue(oldPort, Type::Start);
    enqueue(oldPort, Type::Clock);
    enqueue(oldPort, Type::Continue);
    // Only a new clock, without a new Start, must leave the new port stopped.
    enqueue(newPort, Type::Clock);
    auto block = follower.processBlock(queue, newPort, 1000);
    assert(block.sourceChanged && block.command == Command::Stop);
    assert(!block.estimate.transportRunning && block.estimate.pulseCount == 1);

    enqueue(newPort, Type::Stop);
    enqueue(newPort, Type::Clock);
    enqueue(oldPort, Type::Start);
    enqueue(oldPort, Type::Clock);
    block = follower.processBlock(queue, oldPort, 1000);
    assert(block.sourceChanged && block.command == Command::Start);
    assert(block.estimate.transportRunning && block.estimate.pulseCount == 1);
}
}  // namespace

int main() {
    enableBeforeNextBlock(usb);
    enableBeforeNextBlock(din);
    twoMasters(usb, din);
    twoMasters(din, usb);
    switchWhileQueued(usb, din);
    switchWhileQueued(din, usb);

    ExternalMidiTransportEventQueue queue;
    ExternalMidiClockInput input;
    unsigned invalidations = 0;
    for (Source port : {usb, din}) {
        assert(!input.push(queue, Source::GroovePuterInternal, true, port, Type::Start,
                           1000, [&] { ++invalidations; }));
    }
    assert(invalidations == 1 && queue.approximateSize() == 0);
    assert(input.masterIgnoredCount() == 2 && input.otherPortIgnoredCount() == 0);
}
