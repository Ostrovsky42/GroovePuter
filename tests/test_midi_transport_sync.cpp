#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "src/midi/midi_transport_clock_publisher.h"
#include "src/midi/midi_playback_anchor.h"
#include "src/midi/scheduled_midi_transport_event.h"
#include "src/midi/scheduled_midi_transport_event_queue.h"

namespace {
std::vector<ScheduledMidiTransportEvent> drain(
        ScheduledMidiTransportEventQueue& queue) {
    std::vector<ScheduledMidiTransportEvent> events;
    ScheduledMidiTransportEvent event{};
    while (queue.tryPop(event)) events.push_back(event);
    return events;
}

std::size_t countType(const std::vector<ScheduledMidiTransportEvent>& events,
                      MidiTransportEventType type) {
    std::size_t count = 0;
    for (const auto& event : events) {
        if (event.type == type) ++count;
    }
    return count;
}

std::vector<uint16_t> clockFrames(
        const std::vector<ScheduledMidiTransportEvent>& events) {
    std::vector<uint16_t> frames;
    for (const auto& event : events) {
        if (event.type == MidiTransportEventType::Clock) {
            frames.push_back(event.frameOffset);
        }
    }
    return frames;
}

void testClockInsideBlockSurvivesRoundingPastItsEnd() {
    ScheduledMidiTransportEventQueue queue;
    MidiTransportClockPublisher publisher;
    constexpr unsigned blockFrames = 512;
    constexpr double samplesPerStep = 6615.0; // 50 BPM / 22050 Hz
    // The next pulse is due at frame 511.75: inside this block, even though
    // nearest-frame rounding produces 512. It must not disappear or duplicate.
    const double phase = (1.0 - 511.75 / 1102.5) / 6.0;
    publisher.beginBlock(queue, 0, blockFrames, static_cast<float>(phase),
                         50.0f, 22050.0f, true);
    auto events = drain(queue);
    publisher.beginBlock(queue, 1, blockFrames,
                         static_cast<float>(phase + blockFrames / samplesPerStep),
                         50.0f, 22050.0f, true);
    const auto next = drain(queue);
    events.insert(events.end(), next.begin(), next.end());
    assert(countType(events, MidiTransportEventType::Clock) == 1);
    for (const auto& event : events) {
        assert(event.frameOffset < blockFrames);
        if (event.type == MidiTransportEventType::Clock) {
            assert(event.blockSequence == 1 && event.frameOffset == 0);
        }
    }
    assert(queue.droppedClockCount() == 0);
}

void testClockExactlyAtBlockEndBelongsToNextBlock() {
    ScheduledMidiTransportEventQueue queue;
    MidiTransportClockPublisher publisher;
    publisher.beginBlock(queue, 0, 1000, 0.0f, 120.0f, 48000.0f, true);
    auto frames = clockFrames(drain(queue));
    assert(frames.size() == 1 && frames[0] == 0);
    publisher.beginBlock(queue, 1, 1000, 1.0f / 6.0f,
                         120.0f, 48000.0f, true);
    frames = clockFrames(drain(queue));
    assert(frames.size() == 1 && frames[0] == 0);
}

void testDeferredClockSurvivesTempoChangeButNotStopOrReset() {
    constexpr double phase = (1.0 - 511.75 / 1102.5) / 6.0;
    const float nextPhase = static_cast<float>(phase + 512.0 / 6615.0);
    for (const int action : {0, 1, 2}) {
        ScheduledMidiTransportEventQueue queue;
        MidiTransportClockPublisher publisher;
        publisher.beginBlock(queue, 0, 512, static_cast<float>(phase),
                             50.0f, 22050.0f, true);
        drain(queue);
        if (action == 0) {
            publisher.beginBlock(queue, 1, 512, nextPhase,
                                 128.0f, 22050.0f, true);
            const auto frames = clockFrames(drain(queue));
            // The carried pulse at zero plus one pulse at the new cadence.
            assert(frames.size() == 2 && frames[0] == 0 && frames[1] > 0);
        } else {
            if (action == 1) {
                publisher.beginBlock(queue, 1, 512, nextPhase,
                                     50.0f, 22050.0f, false);
                const auto events = drain(queue);
                assert(countType(events, MidiTransportEventType::Stop) == 1);
                assert(clockFrames(events).empty());
            } else {
                publisher.reset();
            }
            publisher.beginBlock(queue, 2, 512, 0.0f,
                                 50.0f, 22050.0f, true);
            const auto events = drain(queue);
            assert(countType(events, MidiTransportEventType::Start) == 1);
            const auto frames = clockFrames(events);
            assert(frames.size() == 1 && frames[0] == 0);
        }
    }
}

void testMinuteOfClockHasNoMissingOrDuplicatePulses() {
    struct Case { float bpm; unsigned pulses; };
    // 60 seconds * BPM / 60 * 24 PPQN, independently hand-counted.
    constexpr Case cases[] = {{48.0f, 1152}, {50.0f, 1200}, {50.5f, 1212}, {97.0f, 2328},
                              {120.0f, 2880}, {128.0f, 3072}, {182.0f, 4368}};
    for (const unsigned rate : {22050u, 44100u}) {
        for (const unsigned blockFrames : {256u, 512u}) {
            for (const auto& test : cases) {
                ScheduledMidiTransportEventQueue queue;
                MidiTransportClockPublisher publisher;
                const unsigned totalFrames = rate * 60;
                unsigned pulses = 0, starts = 0;
                uint64_t previousFrame = 0;
                const double samplesPerStep = rate * 60.0 / (test.bpm * 4.0);
                for (unsigned at = 0, block = 0; at < totalFrames;
                     at += blockFrames, ++block) {
                    const unsigned length = std::min(blockFrames, totalFrames - at);
                    const float phase = static_cast<float>(
                        std::fmod(at / samplesPerStep, 16.0));
                    publisher.beginBlock(queue, block, length, phase,
                                         test.bpm, rate, true);
                    for (const auto& event : drain(queue)) {
                        assert(event.frameOffset < length);
                        if (event.type == MidiTransportEventType::Start) ++starts;
                        if (event.type != MidiTransportEventType::Clock) continue;
                        const uint64_t frame = at + event.frameOffset;
                        if (pulses > 0) {
                            assert(frame > previousFrame);
                            // Allow sample rounding, not an absent/doubled pulse.
                            if (std::abs(static_cast<double>(frame - previousFrame)
                                         - samplesPerStep / 6.0) >= 2.0) {
                                std::fprintf(stderr, "Clock gap: rate=%u block=%u bpm=%g at=%llu gap=%llu\n",
                                             rate, blockFrames, test.bpm,
                                             static_cast<unsigned long long>(frame),
                                             static_cast<unsigned long long>(frame - previousFrame));
                            }
                            assert(std::abs(static_cast<double>(frame - previousFrame)
                                            - samplesPerStep / 6.0) < 2.0);
                        }
                        previousFrame = frame;
                        ++pulses;
                    }
                }
                assert(pulses == test.pulses);
                assert(starts == 1);
                assert(queue.droppedClockCount() == 0);
            }
        }
    }
}

void test96PpqnTo24PpqnMapping() {
    ScheduledMidiTransportEventQueue queue;
    MidiTransportClockPublisher publisher;

    // One quarter note at 120 BPM / 48 kHz is 24,000 frames. GroovePuter's
    // 96-PPQN timeline maps one MIDI clock to every four internal ticks, so the
    // quarter must contain exactly 24 F8 pulses.
    publisher.beginBlock(queue, 1, 24000, 0.0f, 120.0f, 48000.0f, true);
    const auto events = drain(queue);

    assert(countType(events, MidiTransportEventType::Start) == 1);
    assert(countType(events, MidiTransportEventType::Clock) == 24);
    const auto frames = clockFrames(events);
    assert(frames.size() == 24);
    for (std::size_t i = 0; i < frames.size(); ++i) {
        assert(frames[i] == static_cast<uint16_t>(i * 1000));
    }
}

void testStartStopExactlyOnce() {
    ScheduledMidiTransportEventQueue queue;
    MidiTransportClockPublisher publisher;

    publisher.beginBlock(queue, 10, 4000, 0.0f, 120.0f, 48000.0f, true);
    publisher.beginBlock(queue, 11, 4000, 0.6666667f, 120.0f, 48000.0f, true);
    publisher.beginBlock(queue, 12, 4000, 1.3333334f, 120.0f, 48000.0f, true);
    auto events = drain(queue);
    assert(countType(events, MidiTransportEventType::Start) == 1);
    assert(countType(events, MidiTransportEventType::Stop) == 0);

    publisher.beginBlock(queue, 13, 4000, 2.0f, 120.0f, 48000.0f, false);
    publisher.beginBlock(queue, 14, 4000, 0.0f, 120.0f, 48000.0f, false);
    events = drain(queue);
    assert(countType(events, MidiTransportEventType::Start) == 0);
    assert(countType(events, MidiTransportEventType::Stop) == 1);
}

void testContinuousSongClockDoesNotRestartLifecycle() {
    ScheduledMidiTransportEventQueue queue;
    MidiTransportClockPublisher publisher;

    publisher.beginBlock(queue, 20, 2000, 0.0f, 120.0f, 48000.0f, true);
    drain(queue);
    const uint32_t generation = queue.generation();

    // A Song row transition changes pattern material, not transport state. The
    // phase can cross the bar boundary while the same generation continues.
    publisher.beginBlock(queue, 21, 2000, 15.8f, 120.0f, 48000.0f, true);
    publisher.beginBlock(queue, 22, 2000, 0.1333333f, 120.0f, 48000.0f, true);
    const auto events = drain(queue);

    assert(countType(events, MidiTransportEventType::Start) == 0);
    assert(countType(events, MidiTransportEventType::Stop) == 0);
    assert(countType(events, MidiTransportEventType::Clock) > 0);
    assert(queue.generation() == generation);
}

void testBpmChangeChangesCadenceWithoutRestart() {
    ScheduledMidiTransportEventQueue queue;
    MidiTransportClockPublisher publisher;

    publisher.beginBlock(queue, 30, 24000, 0.0f, 120.0f, 48000.0f, true);
    auto events = drain(queue);
    auto frames = clockFrames(events);
    assert(frames.size() == 24);
    assert(frames[1] - frames[0] == 1000);

    // Continue at the next quarter with doubled BPM. No Start is emitted, and
    // the clock interval halves immediately on the new block anchor.
    publisher.beginBlock(queue, 31, 12000, 4.0f, 240.0f, 48000.0f, true);
    events = drain(queue);
    frames = clockFrames(events);
    assert(countType(events, MidiTransportEventType::Start) == 0);
    assert(countType(events, MidiTransportEventType::Stop) == 0);
    assert(frames.size() == 24);
    assert(frames[1] - frames[0] == 500);
}

void testLifecycleClockAndNoteOrdering() {
    const ScheduledMidiTransportEvent start{
        MidiTransportEventType::Start, 100, 0, 1, 2};
    const ScheduledMidiTransportEvent clock{
        MidiTransportEventType::Clock, 100, 0, 1, 1};
    const ScheduledMidiTransportEvent stop{
        MidiTransportEventType::Stop, 100, 0, 2, 4};
    const ScheduledMusicalEvent note{
        MusicalEvent{
            MusicalEventType::NoteOn,
            MusicalEventSource::PatternPlayer,
            MusicalEventTarget::SynthA,
            0,
            60,
            100,
        },
        100,
        0,
        1,
        1,
    };

    // Equal sample timestamp contract: lifecycle before Clock, and all
    // scheduled transport traffic before scheduled musical traffic.
    assert(scheduledMidiTransportEventBefore(start, clock));
    assert(scheduledMidiTransportEventBefore(stop, clock));
    assert(!scheduledMidiTransportEventBefore(clock, start));
    assert(scheduledMidiTransportEventBeforeMusical(start, note));
    assert(scheduledMidiTransportEventBeforeMusical(clock, note));

    const ScheduledMidiTransportEvent laterClock{
        MidiTransportEventType::Clock, 100, 1, 1, 3};
    assert(!scheduledMidiTransportEventBeforeMusical(laterClock, note));
    assert(midiClockRoundsPastPatternEvent(laterClock, note));
    auto gate = note;
    gate.event.target = MusicalEventTarget::Drums;
    gate.event.type = MusicalEventType::NoteOff;
    assert(midiClockRoundsPastPatternEvent(laterClock, gate));
    assert(!midiClockRoundsPastPatternEvent(clock, note));
    auto other = laterClock;
    other.frameOffset = 2;
    assert(!midiClockRoundsPastPatternEvent(other, note));
    other = laterClock;
    ++other.blockSequence;
    assert(!midiClockRoundsPastPatternEvent(other, note));
    for (const auto type : {MidiTransportEventType::Start,
                            MidiTransportEventType::Continue,
                            MidiTransportEventType::Stop}) {
        other = laterClock;
        other.type = type;
        assert(!midiClockRoundsPastPatternEvent(other, note));
    }
}

void testClockOverflowPreservesCriticalReserveAndRecovery() {
    ScheduledMidiTransportEventQueue queue;

    std::size_t acceptedClocks = 0;
    while (queue.tryPushClock(1, static_cast<uint16_t>(acceptedClocks % 512))) {
        ++acceptedClocks;
    }
    assert(acceptedClocks ==
           ScheduledMidiTransportEventQueue::kCapacity -
           ScheduledMidiTransportEventQueue::kCriticalReserve);
    assert(queue.droppedClockCount() == 1);

    // Clock pressure cannot consume the reserved lifecycle capacity.
    for (std::size_t i = 0;
         i < ScheduledMidiTransportEventQueue::kCriticalReserve;
         ++i) {
        const auto type = (i & 1u)
            ? MidiTransportEventType::Start
            : MidiTransportEventType::Stop;
        assert(queue.tryPushLifecycle(type, 2, 0));
    }
    assert(queue.criticalOverflowCount() == 0);

    // One more lifecycle event exceeds even the reserved ring slots. It is not
    // silently lost: the bounded critical recovery mailbox records it.
    assert(queue.tryPushLifecycle(MidiTransportEventType::Stop, 3, 0));
    assert(queue.criticalOverflowCount() == 1);

    ScheduledMidiTransportEvent event{};
    while (queue.tryPop(event)) {}
    assert(queue.takePendingCriticalRecovery(event));
    assert(event.type == MidiTransportEventType::Stop);
    assert(queue.criticalRecoveryCount() == 1);
}

void testStopInvalidatesQueuedClockGeneration() {
    ScheduledMidiTransportEventQueue queue;

    assert(queue.tryPushLifecycle(MidiTransportEventType::Start, 1, 0));
    assert(queue.tryPushClock(1, 100));
    assert(queue.tryPushLifecycle(MidiTransportEventType::Stop, 2, 0));

    ScheduledMidiTransportEvent event{};
    assert(queue.tryPop(event));
    assert(event.type == MidiTransportEventType::Start);

    assert(queue.tryPop(event));
    assert(event.type == MidiTransportEventType::Clock);
    assert(!scheduledMidiTransportEventGenerationIsCurrent(
        event, queue.generation()));

    assert(queue.tryPop(event));
    assert(event.type == MidiTransportEventType::Stop);
}

void testAnchorDiscontinuities() {
    constexpr uint32_t blockUs = 512000000 / 22050;
    GroovePuterMidi::MidiPlaybackAnchor pace;
    uint32_t deadline = 0;
    using GroovePuterMidi::midiEventDeadline;
    assert(!midiEventDeadline(1, 0, 0, 0, blockUs, 22050, deadline));
    assert(midiEventDeadline(UINT32_MAX, 0, 0, 123, blockUs, 22050, deadline));
    assert(deadline == 123u - blockUs);
    // Both counters wrap while playback stays active. A single short
    // callback needs a correction, which must decay at normal cadence.
    constexpr uint32_t beforeWrap = UINT32_MAX - 8000u;
    assert(pace.advance(UINT32_MAX, beforeWrap, blockUs, true) == beforeWrap);
    const uint32_t early = beforeWrap + blockUs - 7000u;
    assert(pace.advance(0, early, blockUs, true) == early + 5500u);
    for (uint32_t i = 1; i <= 5; ++i) {
        const uint32_t raw = early + i * blockUs;
        const uint32_t remaining = i < 4 ? 5500u - i * 1500u : 0u;
        assert(pace.advance(i, raw, blockUs, true) == raw + remaining);
    }
    // Keep the correction bounded even with unrealistically fast prefill.
    const uint32_t start = 0xffff9000u;
    for (unsigned i = 0; i < 80; ++i) {
        const uint32_t raw = start + i * 1000;
        const auto anchor = pace.advance(i, raw, blockUs, true);
        assert(anchor - raw <= blockUs);
        if (i == 79) assert(anchor > raw);
    }
    // Stop, external follow or a sequence discontinuity discard corrections.
    assert(pace.advance(80, 123u, blockUs, false) == 123u);
    assert(pace.advance(81, 456u, blockUs, true) == 456u);
    assert(pace.advance(85, 789u, blockUs, true) == 789u);
}

void test70BarsOfInternalClock() {
    using namespace GroovePuterMidi;
    constexpr uint32_t rate = 22050, frames = 512, blockUs = 1000000 * frames / rate;
    constexpr uint64_t step = 24ULL << 32;
    for (const uint32_t bpm : {97u, 250u}) {
        // Q32.32 as in MiniAcid. The 70-bar test uses real pulse positions.
        const uint64_t inc = (bpm * 96ULL << 32) / (60 * rate);
        const uint32_t samples = (70 * 16 * step) / inc;
        const auto blocks = (samples + frames - 1) / frames;
        for (bool inject : {false, true}) {
            // Three synthetic late callbacks, each followed by DMA recovery
            // (31.0 ms then 15.44 ms). These offsets deliberately exercise a
            // pending Clock, not timestamps measured on the physical board.
            auto callback = [&](uint32_t n) {
                const bool late = bpm == 97 ? n == 38 || n == 1088 || n == 2047
                                            : n == 36 || n == 1036 || n == 2036;
                return n * blockUs + (inject && late ? 7781u : 0u);
            };
            for (bool corrected : {false, true}) {
                MidiPlaybackAnchor pace;
                std::vector<uint32_t> anchors(blocks + 4);
                for (uint32_t i = 0; i < anchors.size(); ++i) {
                    anchors[i] = pace.advance(i, callback(i), blockUs, corrected);
                    if (!inject) assert(anchors[i] == callback(i));
                }

                MidiTransportClockPublisher publisher;
                ScheduledMidiTransportEventQueue q;
                ClockDiagnostics diag;
                q.setClockDiagnostics(&diag);
                uint32_t previous = 0;
                for (uint32_t i = 0; i < blocks; ++i) {
                    const uint32_t sample = i * frames;
                    const float phase = float(double(sample * inc % (16 * step)) / step);
                    publisher.beginBlock(q, i, std::min(frames, samples - sample),
                                         phase, bpm, rate, true);
                    for (const auto& pulse : drain(q)) {
                        if (pulse.type != MidiTransportEventType::Clock) continue;
                        // Dispatcher rechecks the latest anchor until it enters
                        // the final 1.5 ms busy wait. A real stall >5 ms expires.
                        uint32_t at = i, due = 0;
                        for (;;) {
                            assert(at+1 < anchors.size());
                            assert(midiEventDeadline(i, pulse.frameOffset, at,
                                anchors[at]+blockUs, blockUs, rate, due));
                            if (callback(at+1) + 1500 >= due) break;
                            ++at;
                        }
                        if (callback(at) > due + 5000) {
                            diag.complete(pulse.generation, ClockResult::Stale);
                            continue;
                        }
                        diag.complete(pulse.generation, ClockResult::Sent, true);
                        const uint32_t sendUs = std::max(due, callback(at));
                        if (previous && corrected) {
                            const auto gap = sendUs - previous;
                            const auto ideal = 2500000u / bpm;
                            assert(gap >= ideal - (inject ? 3200 : 50));
                            assert(gap <= ideal + (inject ? 8000 : 50));
                        }
                        previous = sendUs;
                    }
                }
                const auto stats = diag.snapshot();
                const auto misses = inject && !corrected ? 3u : 0u;
                assert(stats.planned == 70 * 96 && !stats.queueFull);
                assert(stats.sent == 6720 - misses && stats.stale == misses);
            }
        }
    }
}

void testClockDiagnosticsFollowOneInternalRun() {
    using namespace GroovePuterMidi;
    ScheduledMidiTransportEventQueue q;
    ClockDiagnostics diag;
    q.setClockDiagnostics(&diag);
    assert(q.tryPushLifecycle(MidiTransportEventType::Start, 1, 0));
    const auto gen = q.generation();
    for (unsigned i=0; i<5; ++i) assert(q.tryPushClock(i+1, 0));
    diag.complete(gen, ClockResult::Sent, true);
    diag.complete(gen, ClockResult::Sent, false);
    diag.complete(gen, ClockResult::Rejected);
    diag.late(gen, 6348);
    diag.late(gen, 100);
    diag.complete(gen, ClockResult::Stale);
    assert(q.tryPushLifecycle(MidiTransportEventType::Stop, 9, 0));
    diag.complete(gen, ClockResult::Cancelled);
    const auto one = diag.snapshot();
    assert(one.planned == 5 && one.sent == 2 && one.usbSent == 1);
    assert(one.stale == 1 && one.worstLateUs == 6348);
    assert(one.rejected == 1 && one.cancelled == 1 && one.queueFull == 0);

    assert(q.tryPushLifecycle(MidiTransportEventType::Continue, 10, 0));
    diag.complete(gen, ClockResult::Sent, true);
    assert(diag.snapshot().planned == 0 && diag.snapshot().sent == 0);
    drain(q);
    unsigned count = 0;
    while (q.tryPushClock(++count, 0)) {}
    diag.complete(q.generation(), ClockResult::Sent, false);
    const auto two = diag.snapshot();
    assert(two.queueFull == 1 && two.planned == count);
    assert(two.sent == 1 && two.usbSent == 0 && two.worstLateUs == 0);
    assert(two.cancelled == 0 && two.stale == 0 && two.rejected == 0);
}
}  // namespace

int main() {
    testAnchorDiscontinuities();
    test70BarsOfInternalClock();
    testClockDiagnosticsFollowOneInternalRun();
    testClockInsideBlockSurvivesRoundingPastItsEnd();
    testClockExactlyAtBlockEndBelongsToNextBlock();
    testDeferredClockSurvivesTempoChangeButNotStopOrReset();
    testMinuteOfClockHasNoMissingOrDuplicatePulses();
    test96PpqnTo24PpqnMapping();
    testStartStopExactlyOnce();
    testContinuousSongClockDoesNotRestartLifecycle();
    testBpmChangeChangesCadenceWithoutRestart();
    testLifecycleClockAndNoteOrdering();
    testClockOverflowPreservesCriticalReserveAndRecovery();
    testStopInvalidatesQueuedClockGeneration();
    return 0;
}
