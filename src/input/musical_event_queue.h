#pragma once
#ifndef GROOVEPUTER_MUSICAL_EVENT_QUEUE_H
#define GROOVEPUTER_MUSICAL_EVENT_QUEUE_H

#include <cmath>
#include <cstddef>
#include <cstdint>

#include "../midi/midi_transport_clock_publisher.h"
#include "../midi/project_transport_timeline.h"
#include "../midi/scheduled_musical_event_queue.h"
#include "../output/output_ownership.h"

// Compatibility facade used by MiniAcid's existing PatternPlayer publication
// API. MiniAcid still emits normalized MusicalEvent values at the exact point
// where the per-sample renderer triggers them. AudioTask brackets each render
// block here, and this facade converts the current sequencer phase into the
// ScheduledMusicalEvent frame offset consumed by MidiDispatchTask.
//
// The same render bracket also publishes MIDI Clock/Start/Continue/Stop into a
// separate bounded transport queue. Both queues share blockSequence+frameOffset
// timing, while TinyUSB ownership remains entirely in MidiDispatchTask.
//
// PROJECT-tempo SMF playback reads the same block anchor through the bounded
// ProjectTransportTimeline snapshot. No second wall-clock, transport task or
// USB owner is introduced.
//
// This keeps USB/TinyUSB concerns out of the DSP engine and avoids any heap,
// lock or Arduino-loop dependency in the realtime producer path.
class MusicalEventQueue final : public ScheduledMusicalEventQueue {
public:
    using PhaseReader = float (*)(void* context);
    using ScheduledMusicalEventQueue::tryPop;
    using ScheduledMusicalEventQueue::tryPush;

    void setPhaseReader(PhaseReader reader, void* context) {
        phaseReader_ = reader;
        phaseReaderContext_ = context;
    }

    // A fresh MIDI Start can replace a running performance between two
    // blocks. Both the phase mapper and the SMF timeline need a start edge.
    void beginExternalTransportEpoch() {
        previousTransportPlaying_ = false;
        GroovePuterMidi::projectTransportTimeline().resetPublisher();
    }

    void beginMidiRenderBlock(uint32_t blockSequence,
                              uint16_t blockFrames,
                              float startPhaseSteps,
                              float bpm,
                              float sampleRate,
                              bool transportPlaying,
                              bool publishOutboundTransport = true,
                              bool restartFromBeginning = true,
                              float startedAtPhaseSteps = 0.0f) {
        renderBlockSequence_ = blockSequence;
        renderBlockFrames_ = blockFrames;
        renderBpm_ = bpm > 0.0f ? bpm : 120.0f;
        renderSampleRate_ = sampleRate > 0.0f ? sampleRate : 44100.0f;

        const float normalizedStart = normalizePhase(startPhaseSteps);
        // MiniAcid::start() deliberately places currentTick_ at tick 383 and
        // forces the first tick on sample zero. Treat that rising-edge state as
        // the exact end of the bar, otherwise phase arithmetic would place the
        // first step roughly one PPQN tick late. A start advanced into the bar
        // (MiniAcid::advanceStartPhase) begins at that phase instead: its
        // skipped ticks run on sample zero, so they belong to frame zero.
        catchUpStartBlock_ = false;
        if (transportPlaying && !previousTransportPlaying_ &&
            restartFromBeginning && normalizedStart > 15.0f) {
            catchUpStartBlock_ = startedAtPhaseSteps > 0.0f;
            renderStartPhaseSteps_ =
                catchUpStartBlock_ ? startedAtPhaseSteps : 16.0f;
        } else {
            renderStartPhaseSteps_ = normalizedStart;
        }

        GroovePuterMidi::projectTransportTimeline().publishBlock(
            blockSequence,
            blockFrames,
            renderStartPhaseSteps_,
            renderBpm_,
            renderSampleRate_,
            transportPlaying,
            restartFromBeginning);

        if (publishOutboundTransport) {
            transportClockPublisher_.beginBlock(
                transportQueue_,
                blockSequence,
                blockFrames,
                renderStartPhaseSteps_,
                renderBpm_,
                renderSampleRate_,
                transportPlaying,
                restartFromBeginning);
        } else {
            transportClockPublisher_.reset();
        }

        previousTransportPlaying_ = transportPlaying;
        renderBlockActive_ = true;
    }

    void endMidiRenderBlock() {
        renderBlockActive_ = false;
        catchUpStartBlock_ = false;
    }

    bool tryPush(const MusicalEvent& event) {
        // Pattern output ownership is enforced at the AudioTask producer edge.
        // Suppressed NoteOn never consumes the bounded queue. NoteOff and
        // AllNotesOff remain cleanup-critical across mode changes.
        if (event.type == MusicalEventType::NoteOn &&
            !GroovePuterOutput::allowsMidiNoteOn(event)) {
            return false;
        }

        if (!renderBlockActive_) {
            return suppressNonRealtimeEvent(event);
        }

        // The base queue turns AllNotesOff into an immediate generation barrier;
        // it does not need a meaningful frame position.
        if (event.type == MusicalEventType::AllNotesOff) {
            return ScheduledMusicalEventQueue::tryPush(
                event, renderBlockSequence_, 0);
        }

        if (phaseReader_ == nullptr || renderBlockFrames_ == 0) {
            return suppressNonRealtimeEvent(event);
        }

        const float currentPhase = normalizePhase(
            phaseReader_(phaseReaderContext_));
        float deltaSteps = currentPhase - renderStartPhaseSteps_;
        // In an advanced start block the ticks before the start phase are the
        // skipped ones running on sample zero (the downbeat among them), not a
        // bar wrap: they belong to frame zero.
        if (deltaSteps < 0.0f && catchUpStartBlock_) deltaSteps = 0.0f;
        if (deltaSteps < 0.0f) deltaSteps += 16.0f;

        const float samplesPerStep =
            (renderSampleRate_ * 60.0f) / (renderBpm_ * 4.0f);
        long frame = static_cast<long>(
            std::lround(deltaSteps * samplesPerStep)) - 1L;
        if (frame < 0) frame = 0;
        if (frame >= static_cast<long>(renderBlockFrames_)) {
            frame = static_cast<long>(renderBlockFrames_) - 1L;
        }

        return ScheduledMusicalEventQueue::tryPush(
            event,
            renderBlockSequence_,
            static_cast<uint16_t>(frame));
    }

    // AudioTask only, sampled after beginMidiRenderBlock().
    bool publishingClock() const {
        return transportClockPublisher_.previousTransportPlaying();
    }

    ScheduledMidiTransportEventQueue& transportQueue() {
        return transportQueue_;
    }

    const ScheduledMidiTransportEventQueue& transportQueue() const {
        return transportQueue_;
    }

    uint32_t droppedCount() const {
        return droppedNoteOnCount() + droppedCriticalCount();
    }

private:
    static float normalizePhase(float phaseSteps) {
        if (!std::isfinite(phaseSteps)) return 0.0f;
        float normalized = std::fmod(phaseSteps, 16.0f);
        if (normalized < 0.0f) normalized += 16.0f;
        return normalized;
    }

    PhaseReader phaseReader_{nullptr};
    void* phaseReaderContext_{nullptr};
    uint32_t renderBlockSequence_{0};
    uint16_t renderBlockFrames_{0};
    float renderStartPhaseSteps_{0.0f};
    float renderBpm_{120.0f};
    float renderSampleRate_{44100.0f};
    bool renderBlockActive_{false};
    bool previousTransportPlaying_{false};
    bool catchUpStartBlock_{false};
    ScheduledMidiTransportEventQueue transportQueue_;
    MidiTransportClockPublisher transportClockPublisher_;
};

#endif  // GROOVEPUTER_MUSICAL_EVENT_QUEUE_H
