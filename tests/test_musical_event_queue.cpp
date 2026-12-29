#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <vector>

#include "src/dsp/pattern_drum_event_tap.h"
#include "src/input/musical_event_queue.h"

namespace {

struct FakeSequencerPhase {
    float phaseSteps{0.0f};
};

float readPhase(void* context) {
    return static_cast<FakeSequencerPhase*>(context)->phaseSteps;
}

MusicalEvent event(MusicalEventType type,
                   MusicalEventTarget target,
                   uint8_t note) {
    return MusicalEvent{
        type,
        MusicalEventSource::PatternPlayer,
        target,
        0,
        note,
        100,
    };
}

void testRenderPhaseBecomesFrameOffset() {
    MusicalEventQueue queue;
    FakeSequencerPhase phase{};
    queue.setPhaseReader(readPhase, &phase);

    static_assert(MusicalEventQueue::kStorageSize == 128);
    static_assert(MusicalEventQueue::kCapacity == 127);

    constexpr float sampleRate = 22050.0f;
    constexpr float bpm = 120.0f;
    constexpr float samplesPerStep = (sampleRate * 60.0f) / (bpm * 4.0f);

    queue.beginMidiRenderBlock(9, 512, 0.0f, bpm, sampleRate, true);
    phase.phaseSteps = 33.0f / samplesPerStep;
    assert(queue.tryPush(event(MusicalEventType::NoteOn,
                               MusicalEventTarget::SynthA, 36)));
    phase.phaseSteps = 97.0f / samplesPerStep;
    assert(queue.tryPush(event(MusicalEventType::NoteOff,
                               MusicalEventTarget::SynthA, 36)));
    queue.endMidiRenderBlock();

    ScheduledMusicalEvent first{};
    ScheduledMusicalEvent second{};
    assert(queue.tryPop(first));
    assert(queue.tryPop(second));
    assert(first.blockSequence == 9);
    assert(first.frameOffset == 32);
    assert(second.frameOffset == 96);
    assert(first.publicationSequence < second.publicationSequence);
    assert(!queue.tryPop(first));
}

void testPatternClockDispatchAt97Bpm() {
    // Match AudioTask's Q32.32 phase and MiniAcid's advance-before-trigger
    // loop. Feed the real note and Clock publishers for one minute.
    constexpr uint32_t rate = 22050, frames = 512, bpm = 97;
    constexpr uint64_t step = 24ULL << 32;
    constexpr uint64_t inc = (bpm * 96ULL << 32) / (60 * rate);
    auto phaseAt = [](uint64_t sample) {
        return static_cast<float>(static_cast<double>(sample * inc % (16 * step)) / step);
    };
    FakeSequencerPhase phase{};
    MusicalEventQueue queue;
    queue.setPhaseReader(readPhase, &phase);
    std::vector<ScheduledMusicalEvent> notes;
    std::vector<ScheduledMidiTransportEvent> clocks;
    for (uint32_t at = 0; at < 60 * rate; at += frames) {
        const uint32_t length = std::min(frames, 60 * rate - at);
        queue.beginMidiRenderBlock(at / frames, length, phaseAt(at), bpm, rate, true);
        for (uint64_t i = at; i < at + length; ++i) {
            if (i && i * inc / step == (i + 1) * inc / step) continue;
            phase.phaseSteps = phaseAt(i + 1);
            assert(queue.tryPush(event(MusicalEventType::NoteOn, MusicalEventTarget::Drums, 60)));
        }
        queue.endMidiRenderBlock();
        ScheduledMusicalEvent note{};
        while (queue.tryPop(note)) notes.push_back(note);
        ScheduledMidiTransportEvent pulse{};
        while (queue.transportQueue().tryPop(pulse)) {
            if (pulse.type == MidiTransportEventType::Clock) clocks.push_back(pulse);
        }
    }
    assert(notes.size() == 4 * bpm);
    assert(clocks.size() == 24 * bpm);
    unsigned roundedLater = 0;
    for (unsigned i = 0; i < notes.size(); ++i) {
        const auto& note = notes[i];
        const auto& clock = clocks[6 * i];
        const auto offset = (clock.blockSequence * frames + clock.frameOffset) -
                            (note.blockSequence * frames + note.frameOffset);
        assert(offset <= 1);
        if (clock.blockSequence != note.blockSequence) continue;
        if (offset == 1) ++roundedLater;
        assert(scheduledMidiTransportEventBeforeMusical(clock, note) ||
               midiClockRoundsPastPatternEvent(clock, note));
    }
    assert(roundedLater > 0);
}

void testPatternDrumTapUsesCurrentRenderPhase() {
    MusicalEventQueue queue;
    PatternEventQueueHandle handle;
    handle = &queue;
    FakeSequencerPhase phase{};
    queue.setPhaseReader(readPhase, &phase);

    constexpr float sampleRate = 22050.0f;
    constexpr float bpm = 120.0f;
    constexpr float samplesPerStep = (sampleRate * 60.0f) / (bpm * 4.0f);
    queue.beginMidiRenderBlock(14, 512, 0.0f, bpm, sampleRate, true);
    phase.phaseSteps = 121.0f / samplesPerStep;
    publishPatternDrumTrigger(7, 93);
    queue.endMidiRenderBlock();

    ScheduledMusicalEvent scheduled{};
    assert(queue.tryPop(scheduled));
    assert(scheduled.event.type == MusicalEventType::NoteOn);
    assert(scheduled.event.source == MusicalEventSource::PatternPlayer);
    assert(scheduled.event.target == MusicalEventTarget::Drums);
    assert(scheduled.event.channel == 7);
    assert(scheduled.event.note == 60);
    assert(scheduled.event.velocity == 93);
    assert(scheduled.blockSequence == 14);
    assert(scheduled.frameOffset == 120);
    handle = nullptr;
}

void testPatternLifecycleAlsoInvalidatesDrums() {
    MusicalEventQueue queue;
    PatternEventQueueHandle handle;
    handle = &queue;

    // MiniAcid's existing publishPatternAllNotesOff_() sequence ends on SynthB.
    // The handle couples that final barrier to Pattern Drums without requiring a
    // second lifecycle path in the engine.
    assert(!handle->tryPush(MusicalEvent{
        MusicalEventType::AllNotesOff,
        MusicalEventSource::PatternPlayer,
        MusicalEventTarget::SynthB,
        0,
        0,
        0,
    }));
    assert(queue.generationFor(MusicalEventTarget::SynthB) == 1);
    assert(queue.generationFor(MusicalEventTarget::Drums) == 1);
    assert(queue.takePendingAllNotesOffMask() ==
           static_cast<uint8_t>(MusicalEventQueue::kSynthBMask |
                                MusicalEventQueue::kDrumsMask));
    handle = nullptr;
}

void testForcedTransportStartMapsToFrameZero() {
    MusicalEventQueue queue;
    FakeSequencerPhase phase{};
    queue.setPhaseReader(readPhase, &phase);

    constexpr float sampleRate = 22050.0f;
    constexpr float bpm = 100.0f;
    constexpr float samplesPerStep = (sampleRate * 60.0f) / (bpm * 4.0f);

    const float forcedStartPhase = 15.0f + (23.0f / 24.0f);
    queue.beginMidiRenderBlock(
        3, 512, forcedStartPhase, bpm, sampleRate, true);
    phase.phaseSteps = 1.0f / samplesPerStep;
    assert(queue.tryPush(event(MusicalEventType::NoteOn,
                               MusicalEventTarget::SynthA, 48)));
    queue.endMidiRenderBlock();

    ScheduledMusicalEvent scheduled{};
    assert(queue.tryPop(scheduled));
    assert(scheduled.blockSequence == 3);
    assert(scheduled.frameOffset == 0);
}

// MIDI IN Start: the engine begins `lead` steps into the bar
// (MiniAcid::advanceStartPhase). The downbeat ticks run on sample zero, so
// they stay on frame zero; later events are measured from `lead`, not 0.
void testAdvancedTransportStartKeepsDownbeatAndShiftsGrid() {
    MusicalEventQueue queue;
    FakeSequencerPhase phase{};
    queue.setPhaseReader(readPhase, &phase);

    constexpr float sampleRate = 22050.0f;
    constexpr float bpm = 128.0f;
    constexpr float samplesPerStep = (sampleRate * 60.0f) / (bpm * 4.0f);
    constexpr float lead = 0.25f;

    const float forcedStartPhase = 15.0f + (23.0f / 24.0f);
    queue.beginMidiRenderBlock(
        4, 512, forcedStartPhase, bpm, sampleRate, true, true, true, lead);
    // The real engine fires the skipped ticks one by one on sample zero, so
    // the downbeat is published at a phase *below* the start phase.
    phase.phaseSteps = 0.2f / 24.0f;
    assert(queue.tryPush(event(MusicalEventType::NoteOn,
                               MusicalEventTarget::SynthA, 48)));
    phase.phaseSteps = lead + 0.1f;
    assert(queue.tryPush(event(MusicalEventType::NoteOn,
                               MusicalEventTarget::SynthA, 50)));
    queue.endMidiRenderBlock();

    ScheduledMusicalEvent downbeat{};
    assert(queue.tryPop(downbeat));
    assert(downbeat.frameOffset == 0);
    ScheduledMusicalEvent later{};
    assert(queue.tryPop(later));
    const long expected = std::lround(0.1f * samplesPerStep) - 1L;
    assert(std::labs(static_cast<long>(later.frameOffset) - expected) <= 1);
}

void testExternalStartWhilePlayingCreatesNewEpoch() {
    MusicalEventQueue queue;
    auto& timeline = GroovePuterMidi::projectTransportTimeline();
    timeline.resetPublisher();
    queue.beginMidiRenderBlock(3, 512, 12.f, 120.f, 22050.f, true, false);
    queue.endMidiRenderBlock();
    const auto first = timeline.snapshot();
    // No intervening stopped block when DIN Start and its first F8 arrive
    // together while the USB transport was already playing.
    queue.beginExternalTransportEpoch();
    queue.beginMidiRenderBlock(4, 512, 15.f + 23.f / 24.f, 100.f, 22050.f,
                               true, false, true, 0.25f);
    queue.endMidiRenderBlock();
    const auto restart = timeline.snapshot();
    assert(restart.transportEpoch == first.transportEpoch + 1);
    assert(restart.barCounter == 0 && std::fabs(restart.phaseSteps() - 0.25) < 0.001);
    queue.beginMidiRenderBlock(5, 512, 0.5f, 100.f, 22050.f, true, false);
    queue.endMidiRenderBlock();
    assert(timeline.snapshot().transportEpoch == restart.transportEpoch);
}

void testExternalMasterSuppressesOnlyOutboundTransport() {
    MusicalEventQueue queue;
    FakeSequencerPhase phase{};
    queue.setPhaseReader(readPhase, &phase);

    queue.beginMidiRenderBlock(
        33, 512, 4.0f, 120.0f, 22050.0f, true, false, false);
    assert(queue.transportQueue().approximateSize() == 0);
    assert(GroovePuterMidi::projectTransportTimeline().snapshot().playing);
    assert(queue.tryPush(event(MusicalEventType::NoteOn,
                               MusicalEventTarget::SynthA, 52)));
    queue.endMidiRenderBlock();

    ScheduledMusicalEvent scheduled{};
    assert(queue.tryPop(scheduled));
    assert(scheduled.event.note == 52);
}

void testOutsideRenderIsSuppressedAndCleansUp() {
    MusicalEventQueue queue;
    assert(!queue.tryPush(event(MusicalEventType::NoteOn,
                                MusicalEventTarget::SynthA, 40)));
    assert(queue.suppressedNonRealtimeCount() == 1);
    assert(queue.takePendingAllNotesOffMask() == 0);

    assert(!queue.tryPush(event(MusicalEventType::NoteOff,
                                MusicalEventTarget::SynthB, 41)));
    assert(queue.suppressedNonRealtimeCount() == 2);
    assert(queue.generationFor(MusicalEventTarget::SynthB) == 1);
    assert(queue.takePendingAllNotesOffMask() ==
           MusicalEventQueue::kSynthBMask);
}

void testBoundedOverflowContract() {
    MusicalEventQueue queue;
    for (std::size_t i = 0; i < MusicalEventQueue::kCapacity; ++i) {
        assert(queue.ScheduledMusicalEventQueue::tryPush(
            event(MusicalEventType::NoteOn,
                  MusicalEventTarget::SynthA,
                  static_cast<uint8_t>(24 + (i % 40))),
            20,
            static_cast<uint16_t>(i % 512)));
    }

    assert(!queue.ScheduledMusicalEventQueue::tryPush(
        event(MusicalEventType::NoteOff,
              MusicalEventTarget::SynthB, 48),
        21,
        0));
    assert(queue.droppedCount() == 1);
    assert(queue.takePendingAllNotesOffMask() ==
           MusicalEventQueue::kSynthBMask);

    queue.discardPending();
    assert(queue.approximateSize() == 0);
}

}  // namespace

int main() {
    testRenderPhaseBecomesFrameOffset();
    testPatternClockDispatchAt97Bpm();
    testPatternDrumTapUsesCurrentRenderPhase();
    testPatternLifecycleAlsoInvalidatesDrums();
    testForcedTransportStartMapsToFrameZero();
    testAdvancedTransportStartKeepsDownbeatAndShiftsGrid();
    testExternalStartWhilePlayingCreatesNewEpoch();
    testExternalMasterSuppressesOnlyOutboundTransport();
    testOutsideRenderIsSuppressedAndCleansUp();
    testBoundedOverflowContract();
    return 0;
}
