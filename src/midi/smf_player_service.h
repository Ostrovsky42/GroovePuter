#pragma once

#include <cstddef>
#include <cstdint>

#include "smf_channel_inspector.h"
#include "smf_loop.h"
#include "project_transport_timeline.h"
#include "transport_clock_source.h"

namespace PhraseRuntime {
struct RuntimeSynthEventBuffer;
}
#include "smf_midi_visual.h"

namespace GroovePuterMidi {

// Recovery may be a switch to DIN. An open port does not prove there is
// a USB host, a cable or a receiving instrument.
inline constexpr char kSmfOutputReopened[] = "MIDI OUT OPEN - PRESS PLAY";
// Play was accepted and waits for the file's track routes.
inline constexpr char kSmfStarting[] = "STARTING...";
// The routes never arrived, so the waiting Play was dropped.
inline constexpr char kSmfRoutesMissing[] = "NO TRACK ROUTES - LOAD AGAIN";

enum class SmfPlayerState : uint8_t {
    Unloaded = 0,
    Loading,
    Stopped,
    Armed,
    Playing,
    Paused,
    Error,
};

enum class SmfPlayerRestartOrigin : uint8_t {
    MusicStart = 0,
    FileStart,
};

enum class SmfTempoMode : uint8_t {
    Original = 0,
    Project,
};

enum class SmfLaunchMode : uint8_t {
    Immediate = 0,
    NextBar,
};

// A new epoch can arrive between player polls, hiding the intervening Stop.
// A file still waiting for its first bar keeps its selected tick and launch
// mode. Only an already playing file needs bounded restart/Continue prefill.
enum class SmfExternalPlanChange : uint8_t { None, Replan, Relaunch };

inline SmfExternalPlanChange smfExternalPlanChange(
        SmfPlayerState state, bool planned, TransportClockSource source,
        const ProjectTransportBlockSnapshot& transport, uint32_t plannedEpoch) {
    if (!planned || !isExternalClockSource(source) || transport.readMissed ||
        (transport.valid && transport.playing && transport.transportEpoch == plannedEpoch)) {
        return SmfExternalPlanChange::None;
    }
    if (state == SmfPlayerState::Armed) return SmfExternalPlanChange::Replan;
    if (state == SmfPlayerState::Playing) return SmfExternalPlanChange::Relaunch;
    return SmfExternalPlanChange::None;
}

// During a short external prefill, the first tempo estimate may replace the
// project BPM. Keep the original audio deadline even if the PLL keeps moving.
inline double smfExternalLaunchStep(const ProjectTransportBlockSnapshot& live,
                                    uint32_t launchBlock, uint16_t launchFrame) {
    if (live.sampleRate == 0) return live.absoluteSteps();
    const int32_t blocks = static_cast<int32_t>(launchBlock - live.blockSequence);
    const double frames = static_cast<double>(blocks) * live.blockFrames + launchFrame;
    return live.absoluteSteps() + frames * live.bpm() * kProjectStepsPerQuarter /
                                  (60.0 * live.sampleRate);
}

// SEQTRAK transmits Start and Stop but not Continue. Keep true MIDI Continue
// support for other controllers while giving both post-Stop commands the same
// bounded scheduling path instead of making either wait for NEXT BAR.
enum class SmfExternalRelaunchMode : uint8_t {
    Normal = 0,
    Restart,
    Continue,
};

inline SmfExternalRelaunchMode smfExternalRelaunchMode(
        bool wasActiveBeforeExternalStop,
        bool transportRestartedFromBeginning) {
    if (!wasActiveBeforeExternalStop) {
        return SmfExternalRelaunchMode::Normal;
    }
    return transportRestartedFromBeginning
        ? SmfExternalRelaunchMode::Restart
        : SmfExternalRelaunchMode::Continue;
}

inline bool smfExternalRelaunchUsesBoundedPrefill(
        SmfExternalRelaunchMode mode) {
    return mode != SmfExternalRelaunchMode::Normal;
}

struct SmfPlayerPerformanceSnapshot {
    uint16_t trackCount{0};
    uint16_t cacheBytesPerTrack{0};
    uint32_t reads{0};
    uint32_t seeks{0};
    uint32_t bytes{0};
    uint32_t maxReadMicros{0};
    uint32_t scheduleCalls{0};
    uint32_t queuedEvents{0};
    uint32_t maxScheduleMicros{0};
    int16_t minQueueDepth{-1};
    uint16_t queueFillLimit{0};
    uint16_t lookaheadMs{0};
    uint32_t unmappedEventsFiltered{0};
    uint32_t projectLateNoteOnDrops{0};
    uint32_t timelineReadMisses{0};
    uint32_t timelineStalePauses{0};
    uint32_t tempoReanchors{0};
};

// GRAB: one bar window of one HUB layer (a track plus its channels) projected
// into a Melody by the player task, which owns the file. Only while paused or
// stopped: reading rescans the file, which would stall playback.
enum class SmfGrabState : uint8_t {
    Idle = 0,
    Working,
    Ready,
    Failed,
    Cancelling,  // worker still owns the buffer until it has restored the stream
};

struct SmfGrabRequest {
    uint16_t trackIndex{0};
    uint16_t channelMask{0xFFFFu};
    uint32_t startBar{1};   // one-based
    uint32_t endBar{1};     // one-based, inclusive
    uint32_t generation{0}; // source file session, or 0 to capture the current one
};

struct SmfGrabResult {
    SmfGrabState state{SmfGrabState::Idle};
    uint16_t notes{0};
    uint8_t bars{0};
    uint16_t cutAtEnd{0};
    uint16_t startedBefore{0};
    char message[24]{};
};

struct SmfPlayerSnapshot {
    SmfPlayerState state{SmfPlayerState::Unloaded};
    char filename[48]{};
    char message[48]{};
    uint32_t currentTick{0};
    uint32_t endTick{0};
    uint32_t bar{1};
    uint16_t beat{1};
    uint32_t totalBars{1};
    uint16_t originalBpmX10{1200};
    uint16_t bpmX10{1200};
    uint16_t tempoScalePermille{1000};
    uint8_t velocityBoost{0};
    bool rawRouting{true};
    SmfTempoMode tempoMode{SmfTempoMode::Original};
    SmfLaunchMode launchMode{SmfLaunchMode::NextBar};
    SmfLoopMode loopMode{SmfLoopMode::Off};
    uint32_t loopStartBar{0};
    uint32_t loopEndBar{0};
    uint32_t loopCount{0};
    SmfPlayerPerformanceSnapshot performance{};
    SmfMidiVisualSnapshot midiVisual{};
};

class ISmfPlayerService {
public:
    virtual ~ISmfPlayerService() = default;

    // All commands are non-blocking from the UI perspective. File I/O and
    // scanning belong to the platform player task, never the display handler.
    virtual bool requestLoad(const char* path) = 0;
    // Reason the player could not start (memory, queue or task), or nullptr.
    // Non-null only while the player has never started, so a start failure is
    // not reported as a busy queue.
    virtual const char* lastStartFailure() const { return nullptr; }
    virtual bool togglePlayPause() = 0;
    // Start a stopped or paused file. Never pauses, so it may follow a load in
    // the same queue and may be repeated.
    virtual bool play() { return false; }
    virtual bool pause() = 0;
    virtual bool restart(SmfPlayerRestartOrigin origin =
                         SmfPlayerRestartOrigin::MusicStart) = 0;
    virtual bool stop() = 0;
    virtual bool panic() = 0;
    virtual bool seekBars(int deltaBars) = 0;
    virtual bool toggleRouting() = 0;
    virtual bool toggleTempoMode() = 0;
    virtual bool adjustTempoBpm(int deltaBpm) = 0;
    virtual bool resetTempo() = 0;
    virtual bool cycleVelocityBoost() = 0;
    // Loop: L cycles OFF -> SONG -> A-B, A marks A and E marks B at the
    // current bar (B arms the section loop).
    virtual bool cycleLoopMode() { return false; }
    virtual bool markLoopStart() { return false; }
    virtual bool markLoopEnd() { return false; }
    // One UI consumer. Poll grabResult() after requestGrab(). While Ready,
    // the caller may borrow the immutable melody until that same UI calls
    // acknowledgeGrab(), cancelGrab(), takeGrabbedMelody() or loads another file.
    virtual bool requestGrab(const SmfGrabRequest& request) {
        (void)request;
        return false;
    }
    virtual SmfGrabResult grabResult() const { return SmfGrabResult{}; }
    virtual const PhraseRuntime::RuntimeSynthEventBuffer* previewGrabbedMelody() const {
        return nullptr;
    }
    virtual bool takeGrabbedMelody(PhraseRuntime::RuntimeSynthEventBuffer& out) {
        (void)out;
        return false;
    }
    virtual void acknowledgeGrab() {}
    // Safe during a scan as well as after publication. Never blocks the UI.
    virtual void cancelGrab() { acknowledgeGrab(); }
    virtual bool persistTrackOutputRoutes(uint32_t generation) {
        (void)generation;
        return false;
    }
    virtual SmfPlayerSnapshot snapshot() const = 0;
    virtual SmfChannelInspectorSnapshot channelInspector() const = 0;
    virtual bool currentFilePath(char* output, std::size_t outputSize) const {
        if (output && outputSize > 0) output[0] = '\0';
        return false;
    }
};

// Tiny service registry keeps UI pages platform-neutral. Cardputer registers
// its implementation without touching hardware; SDL simply leaves this null.
inline ISmfPlayerService*& smfPlayerServiceSlot() {
    static ISmfPlayerService* service = nullptr;
    return service;
}

inline void registerSmfPlayerService(ISmfPlayerService* service) {
    smfPlayerServiceSlot() = service;
}

inline ISmfPlayerService* smfPlayerService() {
    return smfPlayerServiceSlot();
}

// Toast text for a first command the player refused: the start-failure reason
// when the player never started, otherwise the generic busy text.
inline const char* smfCommandBusyToast(const ISmfPlayerService* service) {
    const char* reason = service ? service->lastStartFailure() : nullptr;
    return reason ? reason : "MIDI PLAYER BUSY";
}

inline const char* smfPlayerStateName(SmfPlayerState state) {
    switch (state) {
        case SmfPlayerState::Unloaded: return "NO FILE";
        case SmfPlayerState::Loading: return "LOADING";
        case SmfPlayerState::Stopped: return "STOPPED";
        case SmfPlayerState::Armed: return "ARMED";
        case SmfPlayerState::Playing: return "PLAYING";
        case SmfPlayerState::Paused: return "PAUSED";
        case SmfPlayerState::Error: return "ERROR";
    }
    return "?";
}

inline const char* smfTempoModeName(SmfTempoMode mode) {
    switch (mode) {
        case SmfTempoMode::Original: return "ORIGINAL";
        case SmfTempoMode::Project: return "GP MASTER";
    }
    return "?";
}

inline const char* smfLaunchModeName(SmfLaunchMode mode) {
    switch (mode) {
        case SmfLaunchMode::Immediate: return "NOW";
        case SmfLaunchMode::NextBar: return "NEXT BAR";
    }
    return "?";
}

}  // namespace GroovePuterMidi
