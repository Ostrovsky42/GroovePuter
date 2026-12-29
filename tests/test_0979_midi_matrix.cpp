// Host receivers preserve their sounding notes across a cable pull. DIN accepts
// local writes even with the cable out. Run with run_0979_midi_matrix.sh.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>

#include "midi_trace_receiver.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/audio_config.h"
#include "src/audio/pattern_paging.h"
#include "src/dsp/miniacid_engine.h"
#include "src/input/musical_event_queue.h"
#include "src/input/performance_keyboard.h"
#include "src/midi/dx_output_bench.h"
#include "src/midi/external_midi_clock_follower.h"
#include "src/midi/midi_control_event_queue.h"
#include "src/midi/midi_out_destination.h"
#include "src/midi/midi_pattern_startup_routes.h"
#include "src/midi/tee_midi_transport.h"
#include "src/midi/usb_midi_output.h"
#include "src/output/output_scene_persistence.h"
#include "src/platform/cardputer_uart_midi_transport.h"

SerialMock Serial;
SDMock SD;

namespace {
using namespace GroovePuterMidi;
using Port = MidiOutDestination;
using Type = MusicalEventType;
using Source = MusicalEventSource;
using Target = MusicalEventTarget;

using MidiTest::Receiver;

struct Rig {
    Receiver usb{false}, din{true};
    TeeMidiTransport wire{usb, din};
    UsbMidiOutput output{wire};
    MusicalEventRouter router;
    PerformanceKeyboard keys{router};

    explicit Rig(Port port) {
        wire.setPrimaryEnabled(midiOutUsesUsb(port));
        wire.setSecondaryEnabled(midiOutUsesDin(port));
        assert(output.begin());
        output.pollConnection();
        keys.setTarget(Target::SynthA);
        keys.setVoiceMode(PerformanceVoiceMode::Poly);
        assert(router.addSink(output));
        assert(output.status() == (port == Port::Usb ? UsbMidiStatus::Ready : UsbMidiStatus::Open));
    }
    void bend(uint16_t amount) {
        router.route({Type::PitchBend, Source::PerformanceKeyboard, Target::SynthA,
                      0, 0, 0, 0, amount});
    }
    void silent() const {
        assert(output.wireOwnedChannelMask() == 0);
        usb.silent();
        din.silent();
    }
};

// Production SEQTRAK routing mirrors one stream to USB and DIN. A project can
// suppress A/B at the producer even when global INT + MIDI is enabled.
void seqtrakProjectRoutesSurviveDxMute() {
    using namespace GroovePuterOutput;
    const auto previousRoutes = midiPatternStartupRouteRuntime();
    const PersistedOutputModes previousModes{true, true, {
        persistedModeValue(Track::SynthA), persistedModeValue(Track::SynthB),
        persistedModeValue(Track::Drums)}};
    auto settings = makeDefaultMidiOutputSettings(MidiDeviceProfile::SeqtrakNative);
    settings.enabled = true;
    publishMidiPatternStartupRoutes(settings);

    for (Mode mode : {Mode::Internal, Mode::Layer}) {
        Rig r(Port::UsbAndDin);
        MusicalEventQueue pattern;
        SceneStorageSdl storage;
        MiniAcid engine{kSampleRate, &storage};
        engine.init();
        engine.setSongMode(false);
        engine.setBpm(120.0f);
        const auto raw = static_cast<uint8_t>(mode);
        const PersistedOutputModes project{true, true, {raw, raw, 0}};
        assert(project.commit());
        for (int track = 2; track < 10; ++track) engine.setTrackMuted(track, true);
        auto& manager = engine.sceneManager();
        auto& dx = manager.currentScene().dx;
        dx = {};
        for (int step = 0; step < 2; ++step) {
            manager.setSynthStep(0, step, 48 + step, false, false);
            manager.setSynthStep(1, step, 60 + step, false, false);
            dx.patterns[0].steps[step] = {72, 87, 24};
        }
        assert(engine.rebuildPatternRuntimeEventBank());
        engine.setPatternEventQueue(&pattern);
        pattern.setPhaseReader([](void* context) {
            return static_cast<MiniAcid*>(context)->transportPhaseSteps();
        }, &engine);
        engine.start();
        (void)pattern.takePendingAllNotesOffMask();
        unsigned block = 0;
        auto render = [&]() {
            int16_t audio[kBlockFrames]{};
            pattern.beginMidiRenderBlock(++block, kBlockFrames, engine.transportPhaseSteps(),
                                         engine.bpm(), kSampleRate, engine.isPlaying(), false);
            engine.generateAudioBuffer(audio, kBlockFrames);
            pattern.endMidiRenderBlock();
            ScheduledMusicalEvent event{};
            while (pattern.tryPop(event)) {
                assert(scheduledMusicalEventFrameIsValid(event, kBlockFrames));
                assert(scheduledMusicalEventGenerationIsCurrent(
                    event, pattern.generationFor(event.event.target)));
                if (mode == Mode::Internal && event.event.type == Type::NoteOn)
                    assert(event.event.target == Target::Dx);
                r.router.route(event.event);
            }
        };
        render();
        const bool layer = mode == Mode::Layer;
        for (auto* receiver : {&r.usb, &r.din}) {
            assert(receiver->held[7][48] == layer && receiver->held[8][60] == layer);
            assert(receiver->held[9][72] && receiver->ons == (layer ? 3u : 1u));
        }

        engine.setTrackMuted(10, true);
        assert(pattern.takePendingAllNotesOffMask() == pattern.kDxMask);
        r.router.route({Type::AllNotesOff, Source::PatternPlayer, Target::Dx});
        for (auto* receiver : {&r.usb, &r.din}) {
            assert(!receiver->held[9][72] && receiver->offs == 1);
            assert(receiver->held[7][48] == layer && receiver->held[8][60] == layer);
        }
        // At 120 BPM the second sixteenth begins after 1/8 second.
        while (block * kBlockFrames <= kSampleRate / 8) render();
        for (auto* receiver : {&r.usb, &r.din}) {
            assert(receiver->held[7][49] == layer && receiver->held[8][61] == layer);
            assert(!receiver->held[9][72] && receiver->ons == (layer ? 5u : 1u));
        }
        assert(pattern.droppedCount() == 0);
        engine.stop();
        const auto mask = pattern.takePendingAllNotesOffMask();
        if (mask & pattern.kSynthAMask)
            r.router.route({Type::AllNotesOff, Source::PatternPlayer, Target::SynthA});
        if (mask & pattern.kSynthBMask)
            r.router.route({Type::AllNotesOff, Source::PatternPlayer, Target::SynthB});
        r.silent();
        engine.setPatternEventQueue(nullptr);
    }
    assert(previousModes.commit());
    midiPatternStartupRouteRuntime() = previousRoutes;
}

// A real DX step, its engine mute barrier, and the PERFORM control queue.
// This rig has exclusive outputs: there is no tee or second UsbMidiOutput.
void dxStepAndHeldKey() {
    Receiver usb{false}, din{true};
    DxOutputBench bench(usb, din);
    bench.setComputerRole(true);
    auto service = [&](uint32_t us) {
        usb.now = din.now = us;
        bench.service(us);
    };
    MusicalEventQueue pattern;
    SceneStorageSdl storage;
    constexpr float rate = 22050.0f;
    MiniAcid engine{rate, &storage};
    engine.init();
    engine.setSongMode(false);
    engine.setBpm(120.0f);
    for (int track = 0; track < 10; ++track) engine.setTrackMuted(track, true);
    engine.sceneManager().currentScene().dx.patterns[0].steps[0] = {60, 87, 24};
    engine.setPatternEventQueue(&pattern);
    pattern.setPhaseReader([](void* context) {
        return static_cast<MiniAcid*>(context)->transportPhaseSteps();
    }, &engine);
    engine.start();
    constexpr int frames = 128;
    int16_t audio[frames]{};
    pattern.beginMidiRenderBlock(1, frames, engine.transportPhaseSteps(),
                                 engine.bpm(), rate, true);
    engine.generateAudioBuffer(audio, frames);
    pattern.endMidiRenderBlock();

    (void)pattern.takePendingAllNotesOffMask();
    bench.mutePlay(false, pattern.generationFor(Target::Dx));
    ScheduledMidiTransportEvent transport{};
    while (pattern.transportQueue().tryPop(transport)) bench.transport(transport.type);
    // DX PLAY is monophonic. The Off has a publication number of its
    // own, so carry the instance of the matching On across the gate.
    uint32_t press = 0;
    ScheduledMusicalEvent step{};
    while (pattern.tryPop(step)) {
        if (step.event.target != Target::Dx) continue;
        if (step.event.type == Type::NoteOn) press = step.publicationSequence;
        bench.handleMusicalEvent(step.event, press, step.generation);
    }
    service(10);
    assert(din.clocks == 1 && !usb.clocks);
    assert(usb.held[2][60] && din.held[9][60] && usb.ons == 1 && din.ons == 1);

    struct LiveQueue final : IMusicalEventSink {
        MidiControlEventQueue queue;
        void handleMusicalEvent(const MusicalEvent& event) override {
            assert(queue.tryPush(event));
        }
    } live;
    MusicalEventRouter router;
    PerformanceKeyboard keys{router};
    keys.setTarget(Target::Dx);
    assert(router.addSink(live));
    auto drainKey = [&] {
        MusicalEvent key{};
        while (live.queue.tryPop(key)) bench.handleMusicalEvent(key, 1, 0);
    };
    assert(keys.externalNoteOn(60, 95));
    drainKey();
    service(20);
    assert(bench.din().ownerCount(9, 60) == 2 && din.ons == 1);
    engine.setTrackMuted(10, true);
    assert(pattern.takePendingAllNotesOffMask() & pattern.kDxMask);
    bench.mutePlay(true, pattern.generationFor(Target::Dx));
    service(30);
    assert(usb.offs == 1 && !din.offs && din.held[9][60]);
    assert(keys.externalNoteOff(60));
    drainKey();
    service(40);
    assert(din.offs == 1 && !usb.panicAttempts && !din.panicAttempts);
    usb.silent();
    din.silent();
    assert(!bench.usb().voiceCount() && !bench.din().voiceCount());
    engine.setPatternEventQueue(nullptr);
}

void chordAndPedal(Port port) {
    Rig r(port);
    for (uint8_t key : {60, 64, 67}) assert(r.keys.externalNoteOn(key, 96));
    assert(r.keys.externalSustain(true));
    assert(r.keys.externalSustainDown());
    for (auto bend : {0, 8192, 16383, 8192}) {
        r.bend(bend);
        if (midiOutUsesUsb(port)) assert(r.usb.bend == bend);
        if (midiOutUsesDin(port)) assert(r.din.bend == bend);
    }
    for (uint8_t key : {60, 64, 67}) assert(r.keys.externalNoteOff(key));
    assert(r.keys.externalSustain(false));
    for (auto* receiver : {&r.usb, &r.din}) {
        bool enabled = receiver->isDin ? midiOutUsesDin(port) : midiOutUsesUsb(port);
        assert(receiver->ons == (enabled ? 3u : 0u));
        assert(receiver->offs == receiver->ons);
        assert(receiver->bends == (enabled ? 4u : 0u));
    }
    r.silent();
    // PERFORM maps the pedal to a temporary ARP latch, not a CC64 echo.
    r.keys.setArpeggiatorEnabled(true);
    assert(r.keys.externalSustain(true) && r.keys.latchEnabled());
    for (uint8_t key : {60, 64, 67}) assert(r.keys.externalNoteOn(key, 96));
    r.keys.service(1000);
    for (uint8_t key : {60, 64, 67}) assert(r.keys.externalNoteOff(key));
    r.keys.service(126000);
    assert(r.keys.externalSustain(false) && !r.keys.latchEnabled());
    r.keys.panic();
    r.silent();
}

void clockStopsChord(Port port, bool lost) {
    Rig r(port);
    ExternalMidiTransportEventQueue queue;
    ExternalMidiClockFollower follower;
    constexpr auto source = TransportClockSource::SeqtrakExternal;
    uint32_t now = UINT32_MAX - 200000;
    using Command = ExternalTransportCommand;
    using Event = ExternalMidiTransportEventType;
    assert(queue.tryPushCritical(Event::Start, now, 0));
    for (unsigned i = 1; i <= 7; ++i) assert(queue.tryPushClock(now += 20833, i));
    const auto started = follower.processBlock(queue, source, now, true);
    assert(started.command == Command::Start);

    // Use the audio engine's real Pattern queue for the onset and pause.
    SceneStorageSdl storage;
    MusicalEventQueue pattern;
    constexpr int frames = 512;
    constexpr float rate = 22050.0f;
    MiniAcid engine{rate, &storage};
    engine.init();
    engine.setSongMode(false);
    engine.setBpm(120.0f);
    assert(engine.makePhrase(0, true));
    auto& melody = engine.currentPhraseBuffer(0);
    melody = {};
    melody.lengthTicks = PhraseRuntime::kTicksPerBar;
    for (uint8_t key : {60, 64, 67}) {
        auto& note = melody.events[melody.count++];
        note.durationSubticks = 96 * PhraseRuntime::kSubticksPerTick;
        note.note = key;
        note.velocity = note.probability = 100;
    }
    engine.setPatternEventQueue(&pattern);
    pattern.setPhaseReader([](void* context) {
        return static_cast<MiniAcid*>(context)->transportPhaseSteps();
    }, &engine);
    engine.start();
    engine.advanceStartPhase(started.startPhaseSteps);
    int16_t audio[frames]{};
    pattern.beginMidiRenderBlock(1, frames, engine.transportPhaseSteps(),
                                 engine.bpm(), rate, engine.isPlaying(), false, true);
    engine.generateAudioBuffer(audio, frames);
    pattern.endMidiRenderBlock();
    ScheduledMusicalEvent event{};
    while (pattern.tryPop(event)) {
        if (event.event.target == Target::SynthA) r.router.route(event.event);
    }
    assert(r.usb.ons + r.din.ons == (port == Port::UsbAndDin ? 6u : 3u));
    if (lost) now += 1500000;
    else assert(queue.tryPushCritical(Event::Stop, ++now, 7));
    auto stopped = follower.processBlock(queue, source, now, true);
    assert(stopped.command == Command::Stop && !stopped.estimate.transportRunning);
    if (lost) assert(stopped.estimate.state == ExternalClockLockState::Lost);
    // As in the Cardputer audio task, pause between render blocks. Dispatch
    // the resulting scoped panic only if the queue actually requested it.
    (void)pattern.takePendingAllNotesOffMask();
    engine.pauseTransport();
    const auto mask = pattern.takePendingAllNotesOffMask();
    assert(mask & ScheduledMusicalEventQueue::kSynthAMask);
    r.router.route({Type::AllNotesOff, Source::PatternPlayer, Target::SynthA});
    r.silent();
    assert(queue.tryPushClock(now += 20833, 8));
    assert(follower.processBlock(queue, source, now, true).command == Command::None);
    assert(queue.tryPushCritical(Event::Start, ++now, 8));
    assert(queue.tryPushClock(now += 20833, 9));
    assert(follower.processBlock(queue, source, now, true).command == Command::Start);
    for (unsigned i = 0; i < 512; ++i) queue.tryPushClock(now += 20833, 10 + i);
    assert(queue.approximateSize() == queue.kCapacity - queue.kCriticalReserve);
    assert(queue.droppedClockCount() > 0 && queue.tryPushCritical(Event::Stop, ++now, 522));
    assert(follower.processBlock(queue, source, now, true).command == Command::Stop);
    assert(queue.approximateSize() == 0);
}

void switchAndRetry() {
    Rig r(Port::UsbAndDin);
    assert(r.output.handleSmfNoteOn(1, 60, 90));
    r.wire.setPrimaryEnabled(false, true);
    r.output.pollConnection();
    for (int i = 0; i < 20; ++i) r.wire.servicePrimaryDisablePanic();
    assert(r.usb.stops == 1 && r.usb.panicMask == 0xffff);
    assert(r.output.handleSmfNoteOff(1, 60));
    r.silent();
    r.wire.setPrimaryEnabled(true, true);
    assert(r.wire.sendTimingClock());
    assert(!r.usb.clocks && r.din.clocks == 1);
    assert(r.wire.sendStart() && r.wire.sendTimingClock());
    assert(r.usb.clocks == 1 && r.din.clocks == 2);
    r.usb.blockBend = true;
    r.bend(3000);
    for (int i = 0; i < 100; ++i) r.output.servicePitchBendRetries();
    assert(r.usb.attempts == 1u + UsbMidiOutput::kPitchBendRetryLimit);
    r.usb.blockBend = false;
    r.bend(8192);
    assert(r.usb.bend == 8192 && r.din.bend == 8192);
}

void refusedPortSwitch() {
    Rig r(Port::UsbAndDin);
    assert(r.output.handleSmfNoteOn(1, 60, 90));
    r.usb.blockPanic = true;
    r.wire.setPrimaryEnabled(false, true);
    for (int i = 0; i < 200; ++i) r.wire.servicePrimaryDisablePanic();
    assert(r.usb.panicAttempts == TeeMidiTransport::kPrimaryDisablePanicAttemptLimit);
    assert(r.output.handleSmfNoteOff(1, 60));
    r.din.silent();
    assert(r.usb.held[1][60]);
    r.usb.blockPanic = false;
    r.wire.setPrimaryEnabled(true, true);
    assert(r.output.handleSmfNoteOn(1, 64, 90));
    assert(!r.usb.held[1][60] && r.usb.held[1][64]);
    assert(r.output.handleSmfNoteOff(1, 64));
    r.silent();
}

void reconnect(Port port) {
    Rig r(port);
    assert(r.output.handleSmfNoteOn(1, 60, 90));
    r.usb.cable = false;
    r.output.pollConnection();
    assert(r.output.handleSmfNoteOff(1, 60));
    r.usb.blockPanic = true;
    r.usb.cable = true;
    r.output.pollConnection();
    // A receiver may accept the next NoteOn despite refusing the panic.
    const bool dinContinues = port == Port::UsbAndDin;
    assert(r.output.handleSmfNoteOn(1, 64, 90) == dinContinues);
    assert(r.usb.ons == 1 && r.din.ons == (dinContinues ? 2u : 0u));
    if (dinContinues) assert(r.output.handleSmfNoteOff(1, 64));
    r.usb.blockPanic = false;
    assert(r.output.handleSmfNoteOn(1, 67, 90));
    assert((r.usb.panicMask & 2u) && !r.usb.held[1][60] && r.usb.held[1][67]);
    assert(r.output.handleSmfNoteOff(1, 67));
    r.silent();
}

void dinPanicUnderPressure() {
    CardputerUartMidiTransport din;
    assert(!din.sendControlChange(3, 123, 0));
    assert(din.begin());
    for (int i = 0; i < 1024 && din.sendControlChange(1, 1, 50); ++i) {}
    assert(din.diagnostics().droppedCritical > 0);
    const auto queued = din.diagnostics().messagesQueued;
    assert(din.sendControlChange(3, 123, 0));
    assert(din.channelsAwaitingPanic() == 8);
    for (int i = 0; i < 256 && din.pendingBytes() != 0; ++i) din.service();
    assert(din.diagnostics().messagesQueued == queued + 1);
    assert(!din.channelsAwaitingPanic() && !din.pendingBytes());
}

void missedDinRelease(Port port) {
    Rig r(port);
    assert(r.output.handleSmfNoteOn(12, 71, 100));
    r.din.cable = false;
    r.output.pollConnection();
    assert(r.output.status() == UsbMidiStatus::Open);
    assert(r.output.handleSmfNoteOff(12, 71));
    assert(r.output.wireOwnedChannelMask() == 0 && r.din.held[12][71]);
    r.din.cable = true;
    r.output.panicLiveOutputs();
    r.silent();
}
} // namespace

int main() {
    assert(PatternPagingService::setProjectName("p79-midi"));
    seqtrakProjectRoutesSurviveDxMute();
    for (Port port : {Port::Usb, Port::Din, Port::UsbAndDin}) {
        chordAndPedal(port);
        clockStopsChord(port, false);
        clockStopsChord(port, true);
    }
    dxStepAndHeldKey();
    switchAndRetry();
    refusedPortSwitch();
    dinPanicUnderPressure();
    reconnect(Port::UsbAndDin);
    reconnect(Port::Usb);
    missedDinRelease(Port::Din);
    missedDinRelease(Port::UsbAndDin);
    std::puts("MIDI output matrix: PASS");
}
