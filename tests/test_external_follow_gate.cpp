#include <cassert>
#include <cstdint>

#include "src/midi/external_midi_clock_follower.h"

using namespace GroovePuterMidi;

struct TempoEngine {
    float project = 97.f;
    float effective = project;
    int restores = 0;
    float bpm() const { return effective; }
    void restoreProjectBpm() { effective = project; ++restores; }
    void setExternalClockBpm(float bpm) { effective = bpm; }
};

static void followGate(TransportClockSource source) {
    TempoEngine engine;
    ExternalMidiTransportEventQueue queue;
    ExternalMidiClockFollower follower;
    uint32_t now = 1000000;
    uint32_t ordinal = 0;

    follower.processBlock(
        queue, TransportClockSource::GroovePuterInternal, now, true);

    assert(queue.tryPushCritical(
        ExternalMidiTransportEventType::Start, now, ordinal, source));
    for (int i = 0; i < 7; ++i) {
        now += 20833u;
        assert(queue.tryPushClock(now, ++ordinal, source));
    }
    auto result = follower.processBlock(queue, source, now, true);
    assert(result.command == ExternalTransportCommand::Start);
    assert(result.estimate.transportRunning);

    result.applyTempo(engine);
    assert(engine.bpm() > 119.f && engine.bpm() < 121.f);

    // Turning Follow OFF is itself a local Stop at the next audio boundary.
    result = follower.processBlock(queue, source, now, false);
    assert(result.followChanged);
    assert(result.command == ExternalTransportCommand::Stop);
    assert(!result.estimate.transportRunning);

    result.applyTempo(engine);
    assert(engine.bpm() == 97.f && engine.restores == 1);
    engine.project = engine.effective = 112.f;

    // Clock still measures while OFF, but FA/FB cannot start the local engine.
    assert(queue.tryPushCritical(
        ExternalMidiTransportEventType::Start, now, ordinal, source));
    for (int i = 0; i < 7; ++i) {
        now += 20833u;
        assert(queue.tryPushClock(now, ++ordinal, source));
    }
    result = follower.processBlock(queue, source, now, false);
    assert(result.command == ExternalTransportCommand::None);
    assert(!result.estimate.transportRunning);
    assert(result.estimate.validTempo);
    result.applyTempo(engine);
    assert(engine.bpm() == 112.f && engine.restores == 1);

    // Enabling Follow does not auto-start from an earlier ignored FA.
    result = follower.processBlock(queue, source, now, true);
    assert(result.followChanged);
    assert(result.command == ExternalTransportCommand::None);
    assert(!result.estimate.transportRunning);

    result.applyTempo(engine);
    assert(engine.bpm() > 119.f && engine.bpm() < 121.f);

    // A new FB/FA after enabling is required.
    assert(queue.tryPushCritical(
        ExternalMidiTransportEventType::Continue, now, ordinal, source));
    result = follower.processBlock(queue, source, now, true);
    assert(result.command == ExternalTransportCommand::Continue);
    assert(result.estimate.transportRunning);

    // The old master's tempo is invalid as soon as a different port is selected.
    const auto other = source == TransportClockSource::UsbExternal
        ? TransportClockSource::DinExternal : TransportClockSource::UsbExternal;
    result = follower.processBlock(queue, other, now, true);
    result.applyTempo(engine);
    assert(!result.estimate.validTempo && engine.bpm() == 112.f && engine.restores == 2);
    engine.effective = 124.f;
    result = follower.processBlock(queue, TransportClockSource::GroovePuterInternal, now, true);
    result.applyTempo(engine);
    assert(engine.bpm() == 112.f && engine.restores == 3);
}

int main() {
    followGate(TransportClockSource::UsbExternal);
    followGate(TransportClockSource::DinExternal);
}
