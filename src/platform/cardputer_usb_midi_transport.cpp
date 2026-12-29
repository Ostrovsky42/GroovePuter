#include "src/midi/external_device_sysex_hook.h"
#include "cardputer_usb_role_runtime.h"
#include "cardputer_ble_midi.h"
#include "src/midi/latency_histogram.h"
#include "cardputer_usb_host_midi.h"
#include "cardputer_usb_midi_transport.h"
#include "cardputer_usb_midi_service.h"
#include "src/input/global_panic.h"

#include <Arduino.h>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <esp_rom_sys.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "device/usbd_pvt.h"
#include "src/audio/audio_config.h"
#include "src/input/musical_event_queue.h"
#include "src/input/musical_event_router.h"
#include "src/midi/midi_companion_settings.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/midi/midi_control_event_queue.h"
#include "src/midi/clock_diagnostics.h"
#include "src/midi/midi_playback_anchor.h"
#include "src/midi/midi_input_dispatcher.h"
#include "src/midi/midi_input_parser.h"
#include "src/midi/midi_input_queue.h"
#include "src/midi/midi_io_state.h"
#include "src/midi/midi_out_destination.h"
#include "src/midi/cutoff_sweep.h"
#include "src/midi/external_midi_clock_input.h"
#include "src/midi/pattern_drum_gate_scheduler.h"
#include "src/midi/project_smf_dispatch_policy.h"
#include "src/midi/smf_project_gate_policy.h"
#include "src/midi/project_transport_timeline.h"
#include "src/midi/scheduled_midi_transport_event.h"
#include "src/midi/scheduled_musical_event_queue.h"
#include "src/midi/tee_midi_transport.h"
#ifdef GROOVEPUTER_DX_SPLIT_BENCH
#include "src/midi/dx_bench_dispatch.h"
#endif
#include "src/platform/cardputer_uart_midi_transport.h"
#include "src/midi/smf_dispatch_policy.h"
#include "src/midi/smf_late_policy.h"
#include "src/midi/smf_track_mute.h"
#include "src/midi/scheduled_smf_midi_event_queue.h"
#include "src/midi/usb_midi_output.h"
#include "src/midi/usb_endpoint_health.h"
#include "src/midi/transport_clock_runtime.h"
#include "src/midi/usb_midi_realtime_parser.h"
#include "src/midi/effect_layers.h"
#include "src/performance/performance_macro_cc.h"
#ifdef GROOVEPUTER_TILT
#include "src/input/tilt_axis.h"
#endif

#if ARDUINO_USB_MODE
#error "USB MIDI requires Cardputer USBMode=default (USB-OTG/TinyUSB)"
#endif

namespace {
using GroovePuterMidi::clockDiagnostics;
using GroovePuterMidi::ClockResult;
constexpr uint8_t kCinNoteOff = 0x08;
constexpr uint8_t kCinNoteOn = 0x09;
constexpr uint8_t kCinPitchBend = 0x0E;
constexpr uint8_t kCinControlChange = 0x0B;
constexpr uint8_t kCinSingleByte = 0x0F;
constexpr uint8_t kStatusNoteOff = 0x80;
constexpr uint8_t kStatusNoteOn = 0x90;
constexpr uint8_t kStatusPitchBend = 0xE0;
constexpr uint8_t kStatusControlChange = 0xB0;
constexpr uint8_t kStatusTimingClock = 0xF8;
constexpr uint8_t kStatusStart = 0xFA;
constexpr uint8_t kStatusContinue = 0xFB;
constexpr uint8_t kStatusStop = 0xFC;
constexpr uint32_t kBlockDurationUs = static_cast<uint32_t>(
    (1000000ULL * static_cast<uint64_t>(kBlockFrames)) /
    static_cast<uint64_t>(kSampleRate));
// One audio block keeps MIDI deadlines in the future while DSP renders and the
// current DMA buffer is queued. This constant affects latency, not spacing.
constexpr uint32_t kOutputLatencyUs = kBlockDurationUs;
constexpr uint32_t kDiagnosticsPeriodMs = 5000;
// GroovePuter tops out at 250 BPM, where MIDI Clock is 10 ms apart. A clock
// pulse more than 5 ms late is stale: dropping it avoids catch-up bursts while
// retaining at most the currently useful pulse.
constexpr uint32_t kClockStaleThresholdUs = 5000;
// A stale NoteOn has no cleanup responsibility and must not create a catch-up
// burst after USB endpoint backpressure. NoteOff remains cleanup-critical.
constexpr uint32_t kSmfStaleNoteOnThresholdUs = kBlockDurationUs;
constexpr TickType_t kSmfRetryDelay = pdMS_TO_TICKS(1);
constexpr uint32_t kSmfCleanupRetryDelayMs = 10;
// The TinyUSB MIDI TX FIFO holds only CFG_TUD_MIDI_TX_BUFSIZE bytes (16 event
// packets), so a chord or a catch-up burst can fill it until the host polls the
// bulk IN endpoint again. Declaring the endpoint dead after 80 ms turned every
// such burst into a stopped transport; a receiver that never drains still gets
// surfaced, just after a window that real backpressure can survive.
constexpr uint8_t kSmfCleanupAttemptLimit = 32;
// Once stalled the retry is no longer a race against a busy FIFO but a probe for
// a host that may stay silent for minutes. One second keeps it negligible: the
// fast 10 ms phase stays bounded by kSmfCleanupAttemptLimit.
constexpr uint32_t kSmfStallProbeDelayMs = 1000;
// A 16-packet TinyUSB FIFO can reject a short chord while the receiver catches
// up. This threshold classifies only sustained backpressure for diagnostics.
constexpr uint32_t kUsbEndpointStallThresholdMs = 50;
// BLOCKED on screen needs rejects within this window; older stalls are sticky
// labels waiting for a write that may never come (quiet host or idle player).
constexpr uint32_t kUsbBlockedFreshMs = 1000;
// Start, Continue and Stop are state, not timing: a host that misses one keeps
// playing or stays stopped. A rejected one is retried this many times (one
// pacer slot each, like the SMF send limit) before it is given up.
constexpr uint8_t kTransportSendAttemptLimit = 24;
constexpr std::size_t kControlDrainBudget = 8;
// Upper bound on how long the dispatcher may stay runnable without blocking.
// The task watchdog window is seconds; 10 ms keeps sample-accurate dispatch
// intact while guaranteeing the CPU0 idle task runs.
constexpr uint32_t kDispatchFairnessYieldMs = 10;
constexpr std::size_t kMidiRxDrainBudget = 32;
constexpr uint32_t kMidiDispatchStackBytes = 4096;

bool g_midiDescriptorLoaded = false;
uint8_t g_midiInEndpoint = 0;

uint16_t loadCardputerMidiDescriptor(uint8_t* destination,
                                     uint8_t* interfaceNumber) {
    if (g_midiDescriptorLoaded) return 0;

    const uint8_t stringIndex =
        tinyusb_add_string_descriptor("Cardputer MIDI");
    const uint8_t endpoint = tinyusb_get_free_duplex_endpoint();
    if (endpoint == 0) return 0;

    const uint8_t descriptor[TUD_MIDI_DESC_LEN] = {
        TUD_MIDI_DESCRIPTOR(
            *interfaceNumber,
            stringIndex,
            endpoint,
            static_cast<uint8_t>(0x80u | endpoint),
            CFG_TUD_ENDOINT_SIZE),
    };
    *interfaceNumber += 2;
    std::memcpy(destination, descriptor, sizeof(descriptor));
    g_midiInEndpoint = static_cast<uint8_t>(0x80u | endpoint);
    g_midiDescriptorLoaded = true;
    return sizeof(descriptor);
}

class MidiBlockAnchorClock {
public:
    void publish(uint32_t blockSequence, uint32_t playbackStartMicros) {
        const uint32_t version = version_;
        version_ = version + 1u;
        asm volatile("memw" ::: "memory");
        blockSequence_ = blockSequence;
        playbackStartMicros_ = playbackStartMicros;
        asm volatile("memw" ::: "memory");
        version_ = version + 2u;
    }

    bool snapshot(uint32_t& blockSequence,
                  uint32_t& playbackStartMicros) const {
        for (int attempt = 0; attempt < 4; ++attempt) {
            const uint32_t first = version_;
            asm volatile("memw" ::: "memory");
            if ((first & 1u) != 0u) continue;

            const uint32_t sequence = blockSequence_;
            const uint32_t start = playbackStartMicros_;
            asm volatile("memw" ::: "memory");
            const uint32_t second = version_;
            if (first == second && (second & 1u) == 0u) {
                blockSequence = sequence;
                playbackStartMicros = start;
                return published_;
            }
        }
        return false;
    }

    void markPublished() {
        published_ = true;
        asm volatile("memw" ::: "memory");
    }

private:
    alignas(4) volatile uint32_t version_{0};
    alignas(4) volatile uint32_t blockSequence_{0};
    alignas(4) volatile uint32_t playbackStartMicros_{0};
    alignas(4) volatile bool published_{false};
};

struct MidiDispatchDiagnostics {
    uint32_t dispatchedScheduled{0};
    uint32_t dispatchedControl{0};
    uint32_t staleGenerationDrops{0};
    uint32_t invalidFrameDrops{0};
    uint32_t lateEvents{0};
    uint32_t maximumLatenessUs{0};
    uint32_t patternPanics{0};
    uint32_t patternDrumGates{0};
    uint32_t patternDrumGateReleases{0};
    uint32_t patternDrumGateFailures{0};
    uint32_t controlPanics{0};
    uint32_t clockSent{0};
    // Clock / Continue that went to no wire because every live wire was held
    // after a MIDI OUT switch during playback (released by the next Start).
    uint32_t clockHeld{0};
    uint32_t continueHeld{0};
    uint32_t clockLate{0};
    uint32_t clockDropped{0};
    uint32_t clockStaleGenerationDrops{0};
    uint32_t startSent{0};
    uint32_t continueSent{0};
    uint32_t stopSent{0};
    uint32_t transportSendFailures{0};
    uint32_t transportSendRetries{0};
    uint32_t smfSent{0};
    uint32_t smfStaleGenerationDrops{0};
    uint32_t smfPanics{0};
    uint32_t smfSendRetries{0};
    uint32_t smfSendDrops{0};
    uint32_t smfLateNoteOnDrops{0};
    uint32_t smfLateNoteOnSent{0};
    uint32_t smfMaxNoteOnLatenessUs{0};
    uint32_t smfLateNoteOffSent{0};
    uint32_t smfTransportEpochDrops{0};
    // NoteOn dropped because the transport snapshot stayed unreadable (seqlock
    // miss) and the epoch was never verified. Not an epoch change.
    uint32_t smfSnapshotMissDrops{0};
    uint32_t smfCleanupRetries{0};
    uint32_t smfTransportAborts{0};
    uint32_t smfTransportRecoveries{0};
    uint32_t dispatchFairnessYields{0};
    // Longest continuous stretch where the USB MIDI TX FIFO refused writes and
    // then recovered. Separates a short burst from a host that stopped reading.
    uint32_t smfMaxSendBlockUs{0};
    uint32_t externalRxClock{0};
    uint32_t externalRxStart{0};
    uint32_t externalRxContinue{0};
    uint32_t externalRxStop{0};
    uint32_t externalRxIgnored{0};
    uint32_t uartRxBytes{0};
    uint32_t outboundTransportSuppressed{0};
    uint32_t followMuteDrops{0};
};

// Construction of USBMIDI registers its interface descriptor before Arduino
// starts the TinyUSB composite. No USB methods or application state are touched
// during global initialization.
CardputerUsbMidiTransport g_transport;
UsbEndpointHealth g_endpointHealth(kUsbEndpointStallThresholdMs);
// One musical owner, two wires. The tee sits below UsbMidiOutput so note
// ownership, cleanup and retry policy stay exactly as they were for USB alone;
// see tee_midi_transport.h for why a second output object would not.
GroovePuterMidi::TeeMidiTransport g_wire(
    g_transport, GroovePuterMidi::cardputerUartMidiTransport());
MidiRealtimeWord g_dinDriverOpen;
#ifdef GROOVEPUTER_DX_SPLIT_BENCH
GroovePuterMidi::DxBenchDispatch g_dxBench(
    g_transport, GroovePuterMidi::cardputerUartMidiTransport());
MidiRealtimeWord g_dxBenchState;
#endif
UsbMidiOutput g_output(
    g_wire,
    UsbMidiRouteConfig{
        7,     // live Synth A -> MIDI channel 8
        7,     // PatternPlayer Synth A -> MIDI channel 8
        8,     // PatternPlayer Synth B -> MIDI channel 9
        true,
        true,
    });
MidiControlEventQueue g_controlQueue;
GroovePuterMidi::MidiInputQueue g_inputQueue;
GroovePuterMidi::MidiInputParser g_inputParser;
GroovePuterMidi::MidiIoState g_midiIoState;
GroovePuterMidi::MidiInputDispatcher g_inputDispatcher;
GroovePuterMidi::ExternalNoteQueue g_externalNotes;
GroovePuterMidi::LatencyHistogram g_ringLatency;  // USB callback -> dispatch task (diagnostics)
#ifdef GROOVEPUTER_USB_ACCEPT_DIAG
uint8_t g_lastHostRaw[4][4]{};  // last four non-note packets of a Host session (acceptance diagnostics)
uint32_t g_lastHostRawCount = 0;
struct RampStats {  // per controller / pitch bend: shape of what a button sends (diagnostics)
    uint8_t id = 0xFF;
    uint32_t n = 0;
    uint8_t mn = 255, mx = 0, last = 0;
    void add(uint8_t value) {
        ++n;
        if (value < mn) mn = value;
        if (value > mx) mx = value;
        last = value;
    }
};
RampStats g_ccStats, g_pbStats;
#endif
bool g_usbInputMounted = false;
portMUX_TYPE g_inputConfigMux = portMUX_INITIALIZER_UNLOCKED;
GroovePuterMidi::MidiInputRoutingConfig g_requestedInputConfig{};
uint32_t g_requestedInputConfigVersion = 0;
uint32_t g_appliedInputConfigVersion = 0;
MusicalEventQueue* g_patternQueue = nullptr;
ScheduledSmfMidiEventQueue* g_smfQueue = nullptr;
ExternalMidiTransportEventQueue* g_externalTransportQueue = nullptr;
PatternDrumGateScheduler g_patternDrumGates;
MidiBlockAnchorClock g_anchorClock;
GroovePuterMidi::MidiPlaybackAnchor g_playbackAnchor;
MidiDispatchDiagnostics g_diagnostics;
TaskHandle_t g_dispatchTaskHandle = nullptr;
StaticTask_t g_dispatchTaskBuffer{};
alignas(16) StackType_t g_dispatchTaskStack[kMidiDispatchStackBytes]{};
bool g_registered = false;
bool g_smfCleanupPending = false;
// Set once cleanup has exceeded its attempt budget. Playback stays paused and
// the cleanup keeps probing until the endpoint accepts a write again.
bool g_smfTransportStalled = false;
uint32_t g_nextSmfCleanupAttemptMs = 0;
uint8_t g_smfCleanupAttempts = 0;
// Timestamp of the first failed SMF write of the current stall, used to report
// how long the endpoint actually refused data.
uint32_t g_smfSendBlockStartedUs = 0;
GroovePuterMidi::ExternalMidiClockInput g_externalClockInput;

// Logged at the exact moment the endpoint enters or leaves a stall, so a phase
// change can be aligned with mount and suspend edges. A momentary
// Ready<->Backpressured flap during a chord is normal and stays silent.
void observeEndpointWrite(bool mounted, bool accepted) {
    const uint32_t nowMs = millis();
    const UsbEndpointHealthState before = g_endpointHealth.snapshot(nowMs).state;
    g_endpointHealth.observeWrite(mounted, accepted, nowMs);
    const UsbEndpointHealthSnapshot after = g_endpointHealth.snapshot(nowMs);
    const bool wasStalled = before == UsbEndpointHealthState::Stalled;
    const bool isStalled = after.state == UsbEndpointHealthState::Stalled;
    if (wasStalled == isStalled) return;

    const CardputerUsbMidiTransportDiagnostics usb = g_transport.diagnostics();
    Serial.printf(
        "[USB-EDGE] %s mounted=%u suspended=%u mountUp/Down=%u/%u "
        "susp/res=%u/%u ok=%u reject=%u block=%ums up=%ums\n",
        isStalled ? "STALL" : "CLEAR",
        static_cast<unsigned>(g_transport.mounted() ? 1 : 0),
        static_cast<unsigned>(g_transport.suspended() ? 1 : 0),
        static_cast<unsigned>(usb.mountUpEvents),
        static_cast<unsigned>(usb.mountDownEvents),
        static_cast<unsigned>(usb.suspendEvents),
        static_cast<unsigned>(usb.resumeEvents),
        static_cast<unsigned>(usb.txAccepted),
        static_cast<unsigned>(usb.txRejected),
        static_cast<unsigned>(after.maximumBlockedMs),
        static_cast<unsigned>(nowMs));
}

void notifyDispatcher() {
    if (g_dispatchTaskHandle != nullptr) {
        xTaskNotifyGive(g_dispatchTaskHandle);
    }
}

class QueuedUsbMidiSink final : public IMusicalEventSink {
public:
    void handleMusicalEvent(const MusicalEvent& event) override {
        g_controlQueue.tryPush(event);
        notifyDispatcher();
    }
};

QueuedUsbMidiSink g_queueSink;

// Cleanup is a recovery step, not a verdict: a completed all-notes-off means the
// wire is consistent again and playback may continue. Only cleanup that cannot
// complete within kSmfCleanupAttemptLimit reports a transport failure.
void beginSmfCleanup() {
    if (!g_smfCleanupPending) {
        g_nextSmfCleanupAttemptMs = 0;
        g_smfCleanupAttempts = 0;
    }
    g_smfCleanupPending = true;
}

void recordRecoveredSmfSendBlock() {
    if (g_smfSendBlockStartedUs == 0) return;
    const uint32_t blockedUs = micros() - g_smfSendBlockStartedUs;
    if (blockedUs > g_diagnostics.smfMaxSendBlockUs) {
        g_diagnostics.smfMaxSendBlockUs = blockedUs;
    }
    g_smfSendBlockStartedUs = 0;
}

// A host that has the interface configured but never reads the bulk IN endpoint
// (no application holding the port open, or a suspended device) blocks cleanup
// indefinitely. That is recoverable: hold SMF note ownership, publish a stall so
// the player pauses, and keep retrying the all-notes-off. Each retry doubles as
// the write probe that detects the host reading again.
void enterSmfTransportStall() {
    const uint32_t blockedUs = g_smfSendBlockStartedUs != 0
        ? micros() - g_smfSendBlockStartedUs
        : 0;
    if (g_smfTransportStalled) return;
    g_smfTransportStalled = true;
    g_smfQueue->reportTransportFailure();
    ++g_diagnostics.smfTransportAborts;
    // mounted=1 means the host has the interface configured but is not draining
    // the bulk IN endpoint (no application reading the port, or a suspended
    // device). mounted=0 is a real disconnect.
    Serial.printf(
        "[SMF-WAIT] USB MIDI endpoint not draining; playback paused "
        "mounted=%u blockedUs=%u attempts=%u\n",
        static_cast<unsigned>(g_transport.mounted() ? 1 : 0),
        static_cast<unsigned>(blockedUs),
        static_cast<unsigned>(g_smfCleanupAttempts));
}

// Recovery requires a write that actually succeeded while the interface is
// mounted. Cleanup can also complete because pollConnection() abandoned every
// SMF note on an unplug, which proves nothing about the endpoint.
void leaveSmfTransportStall() {
    if (!g_smfTransportStalled) return;
    // With USB selected, only a mounted USB interface proves the endpoint.
    // In DIN-only output USB is not part of the path: the open DIN port is
    // the whole proof, so a missing host cannot hold playback in USB WAIT.
    if (g_wire.primaryEnabled() ? !g_transport.mounted() : !g_wire.mounted()) {
        return;
    }
    g_smfTransportStalled = false;
    g_smfQueue->reportTransportRecovery();
    ++g_diagnostics.smfTransportRecoveries;
    Serial.println("[SMF-WAIT] USB MIDI endpoint draining again; resuming");
}

MusicalEvent panicEvent(MusicalEventSource source,
                        MusicalEventTarget target) {
    return MusicalEvent{
        MusicalEventType::AllNotesOff,
        source,
        target,
        0,
        0,
        0,
    };
}

// The test build has one exclusive DX owner. The normal build pays no
// additional queue or ownership cost and retains the existing output path.
inline void dispatchVoice(const MusicalEvent& event) {
#ifdef GROOVEPUTER_DX_SPLIT_BENCH
    g_dxBench.event(event);
#else
    g_output.handleMusicalEvent(event);
#endif
}

void dispatchPatternPanics() {
    if (g_patternQueue == nullptr) return;
    const uint8_t mask = g_patternQueue->takePendingAllNotesOffMask();
    if (mask & ScheduledMusicalEventQueue::kSynthAMask) {
        dispatchVoice(
            panicEvent(MusicalEventSource::PatternPlayer,
                       MusicalEventTarget::SynthA));
        ++g_diagnostics.patternPanics;
    }
    if (mask & ScheduledMusicalEventQueue::kSynthBMask) {
        dispatchVoice(
            panicEvent(MusicalEventSource::PatternPlayer,
                       MusicalEventTarget::SynthB));
        ++g_diagnostics.patternPanics;
    }
    if (mask & ScheduledMusicalEventQueue::kDxMask) {
        dispatchVoice(
            panicEvent(MusicalEventSource::PatternPlayer,
                       MusicalEventTarget::Dx));
        ++g_diagnostics.patternPanics;
    }
    if (mask & ScheduledMusicalEventQueue::kDrumsMask) {
        g_patternDrumGates.clear();
        dispatchVoice(
            panicEvent(MusicalEventSource::PatternPlayer,
                       MusicalEventTarget::Drums));
        ++g_diagnostics.patternPanics;
    }
}

// Space while following MIDI IN silences GroovePuter in place. Entering the
// mute releases every sequenced note GroovePuter owns on the wire (Pattern and
// MIDI Player); while muted their NoteOns are dropped before the write. NoteOn
// carries no cleanup duty, so dropping it leaves ownership consistent. Live
// PERFORM notes are deliberate playing and stay untouched.
void serviceFollowMute() {
    static bool wasSilenced = false;
    const bool silenced = GroovePuterMidi::followOutputSilenced();
    if (silenced && !wasSilenced) {
        dispatchVoice(
            panicEvent(MusicalEventSource::PatternPlayer,
                       MusicalEventTarget::SynthA));
        dispatchVoice(
            panicEvent(MusicalEventSource::PatternPlayer,
                       MusicalEventTarget::SynthB));
        dispatchVoice(
            panicEvent(MusicalEventSource::PatternPlayer,
                       MusicalEventTarget::Dx));
        g_patternDrumGates.clear();
        dispatchVoice(
            panicEvent(MusicalEventSource::PatternPlayer,
                       MusicalEventTarget::Drums));
        beginSmfCleanup();
    }
    wasSilenced = silenced;
}

void dispatchControlPanics() {
    const uint8_t mask = g_controlQueue.takePendingAllNotesOffMask();
    if (mask & MidiControlEventQueue::kSynthAMask) {
        dispatchVoice(
            panicEvent(MusicalEventSource::PerformanceKeyboard,
                       MusicalEventTarget::SynthA));
        ++g_diagnostics.controlPanics;
    }
    if (mask & MidiControlEventQueue::kSynthBMask) {
        dispatchVoice(
            panicEvent(MusicalEventSource::PerformanceKeyboard,
                       MusicalEventTarget::SynthB));
        ++g_diagnostics.controlPanics;
    }
    if (mask & MidiControlEventQueue::kDrumsMask) {
        dispatchVoice(
            panicEvent(MusicalEventSource::PerformanceKeyboard,
                       MusicalEventTarget::Drums));
        ++g_diagnostics.controlPanics;
    }
    if (mask & MidiControlEventQueue::kDxMask) {
        dispatchVoice(
            panicEvent(MusicalEventSource::PerformanceKeyboard,
                       MusicalEventTarget::Dx));
        ++g_diagnostics.controlPanics;
    }
}

void dispatchSmfPanic() {
    if (g_smfQueue == nullptr) return;
    uint32_t generation = 0;
    if (g_smfQueue->takePendingPanic(generation)) {
        (void)generation;
        beginSmfCleanup();
        ++g_diagnostics.smfPanics;
    }
    if (!g_smfCleanupPending) return;

    const uint32_t nowMs = millis();
    if (g_nextSmfCleanupAttemptMs != 0 &&
        static_cast<int32_t>(nowMs - g_nextSmfCleanupAttemptMs) < 0) {
        return;
    }
    if (g_output.releaseAllSmfNotes()) {
        // Every SMF-owned note is released and the wire is consistent again.
        // Backpressure that recovers is not a transport failure.
        recordRecoveredSmfSendBlock();
        leaveSmfTransportStall();
        g_smfCleanupPending = false;
        g_nextSmfCleanupAttemptMs = 0;
        g_smfCleanupAttempts = 0;
    } else {
        if (g_smfCleanupAttempts < UINT8_MAX) ++g_smfCleanupAttempts;
        ++g_diagnostics.smfCleanupRetries;
        if (g_smfCleanupAttempts >= kSmfCleanupAttemptLimit) {
            // A host that does not consume the USB MIDI IN endpoint keeps every
            // NoteOff rejected for as long as it stays silent. Pause playback,
            // keep note ownership, and let the paced retry below act as the
            // probe that notices the host reading again.
            enterSmfTransportStall();
        }
        g_nextSmfCleanupAttemptMs = nowMs + (g_smfTransportStalled
            ? kSmfStallProbeDelayMs
            : kSmfCleanupRetryDelayMs);
    }
}

void drainControlEvents(std::size_t budget = kControlDrainBudget) {
    MusicalEvent event{};
    std::size_t drained = 0;
    while (drained < budget && g_controlQueue.tryPop(event)) {
        dispatchVoice(event);
        ++g_diagnostics.dispatchedControl;
        ++drained;
    }
}

bool sameMidiInputConfig(const GroovePuterMidi::MidiInputRoutingConfig& lhs,
                         const GroovePuterMidi::MidiInputRoutingConfig& rhs) {
    return lhs == rhs;
}

void applyPendingMidiInputConfig() {
    GroovePuterMidi::MidiInputRoutingConfig requested{};
    uint32_t requestedVersion = 0;
    portENTER_CRITICAL(&g_inputConfigMux);
    requested = g_requestedInputConfig;
    requestedVersion = g_requestedInputConfigVersion;
    portEXIT_CRITICAL(&g_inputConfigMux);
    if (requestedVersion == g_appliedInputConfigVersion) return;
    if (g_inputDispatcher.setConfig(requested)) {
        g_appliedInputConfigVersion = requestedVersion;
    }
}

bool usbHostRole() {
#if ARDUINO_USB_CDC_ON_BOOT
    // The core already started TinyUSB Device before setup(); a stale saved Host role
    // (it outlives a reflash) must not turn this build's Device receive into a silent Host path.
    return false;
#else
    return CardputerUsbRoleRuntime::activeRole() == UsbBootRole::Host;
#endif
}

static std::atomic<uint32_t> g_learnSession{0};
void syncUsbMidiInputLifecycle() {
    const bool host = usbHostRole();
    const bool mounted = host ? GroovePuterMidi::CardputerUsbHostMidi::isConnected()
                              : g_transport.mounted();
    if (mounted && !g_usbInputMounted) {
        g_midiIoState.usbAttached();
        g_midiIoState.usbReady(true, !host);  // a Host session only receives
        g_inputParser.reset(GroovePuterMidi::InputSession{
            GroovePuterMidi::InputSource::Usb, g_midiIoState.usbInputGeneration()});
        g_learnSession.store(host ? g_midiIoState.usbInputGeneration() : 0);
        g_usbInputMounted = true;
    } else if (!mounted && g_usbInputMounted) {
        g_learnSession.store(0);
        g_midiIoState.usbDetached();
        g_inputParser.reset(GroovePuterMidi::InputSession{
            GroovePuterMidi::InputSource::Usb, g_midiIoState.usbInputGeneration()});
        g_usbInputMounted = false;
    }
}

void pushExternalRealtime(GroovePuterMidi::TransportClockSource port,
                          ExternalMidiTransportEventType type) {
    const auto& runtime = GroovePuterMidi::transportClockRuntime();
    if (!g_externalClockInput.push(*g_externalTransportQueue,
            runtime.source(), runtime.externalFollowEnabled(), port, type, micros(),
            GroovePuterMidi::ExternalDeviceLink::invalidateSession)) return;
    switch (type) {
        case ExternalMidiTransportEventType::Clock: ++g_diagnostics.externalRxClock; break;
        case ExternalMidiTransportEventType::Start: ++g_diagnostics.externalRxStart; break;
        case ExternalMidiTransportEventType::Continue: ++g_diagnostics.externalRxContinue; break;
        case ExternalMidiTransportEventType::Stop: ++g_diagnostics.externalRxStop; break;
    }
}

// DIN MIDI IN (Unit MIDI in SEPARATE mode). Only realtime transport bytes are
// consumed: they are what clock follow needs. DIN notes are not routed yet, so
// an external sequencer's own pattern cannot play the internal synths.
void drainIncomingUartRealtime() {
    if (g_externalTransportQueue == nullptr) return;
    auto& uart = GroovePuterMidi::cardputerUartMidiTransport();
    uint8_t byte = 0;
    for (std::size_t drained = 0; drained < kMidiRxDrainBudget; ++drained) {
        if (!uart.readByte(byte)) break;
        ++g_diagnostics.uartRxBytes;
        ExternalMidiTransportEventType type{};
        if (GroovePuterMidi::parseMidiRealtimeTransportByte(byte, type)) {
            pushExternalRealtime(GroovePuterMidi::TransportClockSource::DinExternal, type);
        }
    }
}

void drainIncomingMidiPackets() {
    if (g_externalTransportQueue == nullptr) return;

    applyPendingMidiInputConfig();
    syncUsbMidiInputLifecycle();
    midiEventPacket_t packet{};
    const bool hostRole = usbHostRole();
    for (std::size_t drained = 0; drained < kMidiRxDrainBudget; ++drained) {
        if (hostRole) {
            uint8_t raw4[4];
            uint32_t stampUs = 0;
            if (!GroovePuterMidi::CardputerUsbHostMidi::popPacket(raw4, &stampUs)) break;
            if (stampUs != 0) g_ringLatency.add(micros() - stampUs);
#ifdef GROOVEPUTER_USB_ACCEPT_DIAG
            if ((raw4[1] & 0xF0u) == 0xB0u) {
                if (g_ccStats.id != raw4[2]) g_ccStats = RampStats{raw4[2]};
                g_ccStats.add(raw4[3]);
            } else if ((raw4[1] & 0xF0u) == 0xE0u) {
                g_pbStats.id = 0;
                g_pbStats.add(raw4[3]);  // MSB
            }
            if ((raw4[1] & 0xF0u) != 0x80u && (raw4[1] & 0xF0u) != 0x90u) {  // not a plain note
                std::memcpy(g_lastHostRaw[g_lastHostRawCount & 3u], raw4, 4);
                ++g_lastHostRawCount;
            }
#endif
            packet.header = raw4[0];
            packet.byte1 = raw4[1];
            packet.byte2 = raw4[2];
            packet.byte3 = raw4[3];
        } else if (!g_transport.readPacket(packet)) {
            break;
        }
        ExternalMidiTransportEventType type{};
        if (GroovePuterMidi::parseUsbMidiRealtimeTransport(
                packet.header, packet.byte1, type)) {
            pushExternalRealtime(GroovePuterMidi::TransportClockSource::UsbExternal, type);
            continue;
        }

        const uint8_t rawPacket[4] = {
            packet.header, packet.byte1, packet.byte2, packet.byte3};
        const uint8_t cin = packet.header & 15;
        if (!hostRole && cin >= 4 && cin <= 7 &&
            GroovePuterMidi::ExternalDeviceLink::engaged()) {
            GroovePuterMidi::ExternalDeviceLink::receivePacket(
                rawPacket, millis(), g_midiIoState.usbInputGeneration());
            continue;
        }
        // COMPUTER accepts only transport and Studio packets. A busy Yamaha
        // port must not use up BLE note capacity in the shared input queue.
        if (!hostRole) continue;
        const uint8_t raw[4] = {
            packet.header, packet.byte1, packet.byte2, packet.byte3};
        const GroovePuterMidi::ParseResult parsed = g_inputParser.usbPacket(raw, micros());
        if (parsed.hasInput) {
            if (!g_inputQueue.tryPush(parsed.input)) {
                ++g_diagnostics.externalRxIgnored;
            }
            continue;
        }
        ++g_diagnostics.externalRxIgnored;
    }
    CardputerBle::drain(g_midiIoState, g_inputQueue);
    (void)g_inputDispatcher.service(g_inputQueue, kMidiRxDrainBudget);
    g_output.servicePitchBendRetries();
}

bool deadlineFor(uint32_t blockSequence,
                 uint16_t frameOffset,
                 uint32_t& deadlineMicros) {
    uint32_t anchorSequence = 0;
    uint32_t anchorStartMicros = 0;
    if (!g_anchorClock.snapshot(anchorSequence, anchorStartMicros)) return false;

    return GroovePuterMidi::midiEventDeadline(
        blockSequence, frameOffset, anchorSequence, anchorStartMicros,
        kBlockDurationUs, kSampleRate, deadlineMicros);
}

bool transportBeforeSmf(const ScheduledMidiTransportEvent& transport,
                        const ScheduledSmfMidiEvent& smf) {
    if (transport.blockSequence != smf.blockSequence) {
        return midiSequenceBefore(transport.blockSequence, smf.blockSequence);
    }
    if (transport.frameOffset != smf.frameOffset) {
        return transport.frameOffset < smf.frameOffset;
    }
    return true;
}

bool musicalBeforeSmf(const ScheduledMusicalEvent& musical,
                      const ScheduledSmfMidiEvent& smf) {
    if (musical.blockSequence != smf.blockSequence) {
        return midiSequenceBefore(musical.blockSequence, smf.blockSequence);
    }
    if (musical.frameOffset != smf.frameOffset) {
        return musical.frameOffset < smf.frameOffset;
    }
    // Pattern playback retains priority at an identical sample timestamp. The
    // ordering within the SMF queue itself remains deterministic and stable.
    return true;
}

// Clock and transport follow PROJECT -> MIDI OUT like the notes: the tee sends
// them only to the selected wires.
bool dispatchTransportEvent(const ScheduledMidiTransportEvent& event) {
#ifdef GROOVEPUTER_DX_SPLIT_BENCH
    if (event.type == MidiTransportEventType::Stop) g_controlQueue.discardPending();
    g_dxBench.transport(event.type);
    return true; // delivery and bounded retry belong to each port
#else
    bool sent = false;
    switch (event.type) {
        case MidiTransportEventType::Clock: {
            // Held everywhere: nothing went out and nothing failed. Counted on
            // its own and reported as handled, so it is neither "sent" nor a
            // drop, and the owner does not retry it.
            if (g_wire.realtimeHeldOnEveryLiveWire()) {
                ++g_diagnostics.clockHeld;
                clockDiagnostics().complete(event.generation, ClockResult::Cancelled);
                sent = true;
                break;
            }
            const auto before = g_wire.diagnostics().primaryClockAccepted;
            sent = g_wire.sendTimingClock();
            clockDiagnostics().complete(event.generation,
                sent ? ClockResult::Sent : ClockResult::Rejected,
                before != g_wire.diagnostics().primaryClockAccepted);
            if (sent) {
                ++g_diagnostics.clockSent;
            } else {
                ++g_diagnostics.clockDropped;
            }
            break;
        }
        case MidiTransportEventType::Start:
            sent = g_wire.sendStart();
            if (sent) {
                ++g_diagnostics.startSent;
            } else {
                ++g_diagnostics.transportSendFailures;
            }
            break;
        case MidiTransportEventType::Continue:
            if (g_wire.realtimeHeldOnEveryLiveWire()) {
                ++g_diagnostics.continueHeld;
                sent = true;
                break;
            }
            sent = g_wire.sendContinue();
            if (sent) {
                ++g_diagnostics.continueSent;
            } else {
                ++g_diagnostics.transportSendFailures;
            }
            break;
        case MidiTransportEventType::Stop:
            sent = g_wire.sendStop();
            if (sent) {
                ++g_diagnostics.stopSent;
            } else {
                ++g_diagnostics.transportSendFailures;
            }
            break;
    }
    return sent;
#endif
}

bool dispatchSmfEvent(const ScheduledSmfMidiEvent& event) {
#ifdef GROOVEPUTER_DX_SPLIT_BENCH
    // SMF notes are outside the exclusive DX bench. Position still has to
    // obey the selected source and the capabilities of the sync recipient.
    if (event.type == ScheduledSmfMidiEventType::SongPositionPointer)
        g_dxBench.songPosition(scheduledSmfSongPositionPointerValue(event));
    return true;
#else
    switch (event.type) {
        case ScheduledSmfMidiEventType::NoteOn:
            return g_output.handleSmfNoteOn(
                event.channel, event.note, event.velocity);
        case ScheduledSmfMidiEventType::NoteOff:
            return g_output.handleSmfNoteOff(
                event.channel, event.note, event.velocity);
        case ScheduledSmfMidiEventType::SongPositionPointer:
            return g_output.handleSmfSongPositionPointer(
                scheduledSmfSongPositionPointerValue(event));
    }
    return false;
#endif
}

// Policy lives in smf_project_gate_policy.h. A seqlock miss is "unknown", not
// STOP: only a NoteOn that was never verified is dropped, and under its own
// counter. NoteOff and SPP never wait for or get dropped by a miss.
SmfProjectGateResult projectSmfGate(const ScheduledSmfMidiEvent& event,
                                    SmfGatePhase phase,
                                    bool verifiedCurrent) {
    if (event.projectTransportEpoch == 0) {
        SmfProjectGateResult original;
        original.verifiedCurrent = true;
        return original;
    }
    return resolveSmfProjectGate(event.type, phase, verifiedCurrent, [&]() {
        GroovePuterMidi::ProjectTransportBlockSnapshot transport{};
        const bool ok =
            GroovePuterMidi::projectTransportTimeline().trySnapshot(transport);
        return smfProjectGateClassify(
            ok,
            transport.valid,
            transport.playing,
            ok && scheduledSmfMidiEventTransportEpochIsCurrent(
                      event, transport.transportEpoch));
    });
}

bool projectSmfNoteOnStillCurrent(const ScheduledSmfMidiEvent& event,
                                  bool& verifiedCurrent,
                                  bool& missDrop) {
    if (event.projectTransportEpoch == 0) return true;
    const SmfProjectGateResult gate =
        projectSmfGate(event, SmfGatePhase::Late, verifiedCurrent);
    verifiedCurrent = gate.verifiedCurrent;
    missDrop = gate.missDrop;
    return gate.action == SmfProjectGateAction::Dispatch;
}

void logDiagnosticsIfDue() {
    static uint32_t lastLogMs = 0;
    const uint32_t nowMs = millis();
    if (nowMs - lastLogMs < kDiagnosticsPeriodMs) return;
    lastLogMs = nowMs;

    const std::size_t scheduledDepth = g_patternQueue
        ? g_patternQueue->approximateSize()
        : 0;
    const std::size_t transportDepth = g_patternQueue
        ? g_patternQueue->transportQueue().approximateSize()
        : 0;
    const std::size_t smfDepth = g_smfQueue
        ? g_smfQueue->approximateSize()
        : 0;
    const uint32_t scheduledNoteDrops = g_patternQueue
        ? g_patternQueue->droppedNoteOnCount()
        : 0;
    const uint32_t scheduledCriticalDrops = g_patternQueue
        ? g_patternQueue->droppedCriticalCount()
        : 0;
    const uint32_t suppressed = g_patternQueue
        ? g_patternQueue->suppressedNonRealtimeCount()
        : 0;
    const uint32_t transportQueueDrops = g_patternQueue
        ? g_patternQueue->transportQueue().droppedClockCount()
        : 0;
    const uint32_t transportCriticalOverflow = g_patternQueue
        ? g_patternQueue->transportQueue().criticalOverflowCount()
        : 0;
    const uint32_t transportRecoveries = g_patternQueue
        ? g_patternQueue->transportQueue().criticalRecoveryCount()
        : 0;

    const auto& dinTransport = GroovePuterMidi::cardputerUartMidiTransport();
    const auto& dinDiag = dinTransport.diagnostics();

    Serial.printf(
        "[MIDI-DISPATCH] sched=%u transport=%u smf=%u live=%u sent=%u/%u "
        "drumGate=%u/%u/%u active=%u "
        "smfSent=%u smfStale=%u smfPanic=%u smfRetry=%u smfDrop=%u "
        "smfLateDrop=%u smfLateSent=%u smfMaxLateOnUs=%u smfLateOff=%u "
        "smfEpochDrop=%u smfMissDrop=%u smfCleanRetry=%u smfStall=%u/%u smfMaxBlockUs=%u "
        "clockSent=%u clockHeld=%u/%u clockLate=%u clockDropped=%u start=%u continue=%u stop=%u "
        "transportFail=%u tsRetry=%u late=%u maxLateUs=%u stale=%u/%u badFrame=%u "
        "drop=%u/%u transportDrop=%u overflow=%u recovery=%u "
        "liveDrop=%u/%u suppressed=%u panic=%u/%u "
        // DIN endpoint. dinDropOn is the visible cost of a 1040 msg/s wire;
        // dinDropOff and dinPanic are the numbers that must stay at zero,
        // because they are what strands a note on the synth.
        "din=%u dinQ=%u dinMaxQ=%u dinSent=%u dinDropOn=%u dinDropOff=%u "
        "dinDefer=%u dinPanic=%u dinRt=%u dinTeeRej=%u "
        "usbStallRej=%u usbDemoted=%u usbOut=%u usbOffPanic=%u/%u/%u\n",
        static_cast<unsigned>(scheduledDepth),
        static_cast<unsigned>(transportDepth),
        static_cast<unsigned>(smfDepth),
        static_cast<unsigned>(g_controlQueue.approximateSize()),
        static_cast<unsigned>(g_diagnostics.dispatchedScheduled),
        static_cast<unsigned>(g_diagnostics.dispatchedControl),
        static_cast<unsigned>(g_diagnostics.patternDrumGates),
        static_cast<unsigned>(g_diagnostics.patternDrumGateReleases),
        static_cast<unsigned>(g_diagnostics.patternDrumGateFailures),
        static_cast<unsigned>(g_patternDrumGates.activeCount()),
        static_cast<unsigned>(g_diagnostics.smfSent),
        static_cast<unsigned>(g_diagnostics.smfStaleGenerationDrops),
        static_cast<unsigned>(g_diagnostics.smfPanics),
        static_cast<unsigned>(g_diagnostics.smfSendRetries),
        static_cast<unsigned>(g_diagnostics.smfSendDrops),
        static_cast<unsigned>(g_diagnostics.smfLateNoteOnDrops),
        static_cast<unsigned>(g_diagnostics.smfLateNoteOnSent),
        static_cast<unsigned>(g_diagnostics.smfMaxNoteOnLatenessUs),
        static_cast<unsigned>(g_diagnostics.smfLateNoteOffSent),
        static_cast<unsigned>(g_diagnostics.smfTransportEpochDrops),
        static_cast<unsigned>(g_diagnostics.smfSnapshotMissDrops),
        static_cast<unsigned>(g_diagnostics.smfCleanupRetries),
        static_cast<unsigned>(g_diagnostics.smfTransportAborts),
        static_cast<unsigned>(g_diagnostics.smfTransportRecoveries),
        static_cast<unsigned>(g_diagnostics.smfMaxSendBlockUs),
        static_cast<unsigned>(g_diagnostics.clockSent),
        static_cast<unsigned>(g_diagnostics.clockHeld),
        static_cast<unsigned>(g_diagnostics.continueHeld),
        static_cast<unsigned>(g_diagnostics.clockLate),
        static_cast<unsigned>(g_diagnostics.clockDropped),
        static_cast<unsigned>(g_diagnostics.startSent),
        static_cast<unsigned>(g_diagnostics.continueSent),
        static_cast<unsigned>(g_diagnostics.stopSent),
        static_cast<unsigned>(g_diagnostics.transportSendFailures),
        static_cast<unsigned>(g_diagnostics.transportSendRetries),
        static_cast<unsigned>(g_diagnostics.lateEvents),
        static_cast<unsigned>(g_diagnostics.maximumLatenessUs),
        static_cast<unsigned>(g_diagnostics.staleGenerationDrops),
        static_cast<unsigned>(g_diagnostics.clockStaleGenerationDrops),
        static_cast<unsigned>(g_diagnostics.invalidFrameDrops),
        static_cast<unsigned>(scheduledNoteDrops),
        static_cast<unsigned>(scheduledCriticalDrops),
        static_cast<unsigned>(transportQueueDrops),
        static_cast<unsigned>(transportCriticalOverflow),
        static_cast<unsigned>(transportRecoveries),
        static_cast<unsigned>(g_controlQueue.droppedNoteOnCount()),
        static_cast<unsigned>(g_controlQueue.droppedCriticalCount()),
        static_cast<unsigned>(suppressed),
        static_cast<unsigned>(g_diagnostics.patternPanics),
        static_cast<unsigned>(g_diagnostics.controlPanics),
        static_cast<unsigned>(g_wire.secondaryEnabled() ? 1 : 0),
        static_cast<unsigned>(dinTransport.pendingBytes()),
        static_cast<unsigned>(dinDiag.maxFillBytes),
        static_cast<unsigned>(dinDiag.bytesSent),
        static_cast<unsigned>(dinDiag.droppedMusical),
        static_cast<unsigned>(dinDiag.droppedCritical),
        static_cast<unsigned>(dinTransport.deferredNoteOffs()),
        static_cast<unsigned>(dinTransport.channelsAwaitingPanic()),
        static_cast<unsigned>(dinDiag.droppedRealtime),
        static_cast<unsigned>(g_wire.diagnostics().secondaryRejected),
        static_cast<unsigned>(g_wire.diagnostics().primaryConsecutiveRejects),
        static_cast<unsigned>(g_wire.diagnostics().primaryStallDemotions),
        static_cast<unsigned>(g_wire.primaryEnabled() ? 1 : 0),
        static_cast<unsigned>(g_wire.primaryDisablePanicPending()),
        static_cast<unsigned>(g_wire.diagnostics().primaryDisablePanicsSent),
        static_cast<unsigned>(g_wire.diagnostics().primaryDisablePanicsAbandoned));

    const auto clock = GroovePuterMidi::transportClockRuntime().snapshot();
    Serial.printf(
        "[MIDI-RX] source=%s state=%s running=%u bpm=%.2f "
        "rx=%u/%u/%u/%u ignored=%u masterIgnored=%u otherPortIgnored=%u queue=%u "
        "clockDrop=%u criticalOverflow=%u failures=%u txSuppressed=%u\n",
        GroovePuterMidi::transportClockSourceName(clock.source),
        GroovePuterMidi::externalClockLockStateName(clock.externalState),
        static_cast<unsigned>(clock.externalRunning ? 1 : 0),
        clock.externalBpm(),
        static_cast<unsigned>(g_diagnostics.externalRxClock),
        static_cast<unsigned>(g_diagnostics.externalRxStart),
        static_cast<unsigned>(g_diagnostics.externalRxContinue),
        static_cast<unsigned>(g_diagnostics.externalRxStop),
        static_cast<unsigned>(g_diagnostics.externalRxIgnored),
        static_cast<unsigned>(g_externalClockInput.masterIgnoredCount()),
        static_cast<unsigned>(g_externalClockInput.otherPortIgnoredCount()),
        static_cast<unsigned>(g_externalTransportQueue
            ? g_externalTransportQueue->approximateSize() : 0),
        static_cast<unsigned>(g_externalTransportQueue
            ? g_externalTransportQueue->droppedClockCount() : 0),
        static_cast<unsigned>(g_externalTransportQueue
            ? g_externalTransportQueue->criticalOverflowCount() : 0),
        static_cast<unsigned>(clock.externalFailureCount),
        static_cast<unsigned>(g_diagnostics.outboundTransportSuppressed));

    const auto usb = g_transport.diagnostics();
    const auto endpoint = g_endpointHealth.snapshot(millis());
    if (g_midiInEndpoint && g_transport.started()) {
        const uint8_t outEndpoint = g_midiInEndpoint & 0x7f;
        Serial.printf("[USB-EP] inBusy=%u inStall=%u outBusy=%u outStall=%u rxAvail=%u\n",
            unsigned(usbd_edpt_busy(0, g_midiInEndpoint)),
            unsigned(usbd_edpt_stalled(0, g_midiInEndpoint)),
            unsigned(usbd_edpt_busy(0, outEndpoint)),
            unsigned(usbd_edpt_stalled(0, outEndpoint)),
            unsigned(tud_midi_available()));
    }
    Serial.printf(
        "[USB-DIAG] midiMounted=%u edge=up/down=%u/%u "
        "tx=attempt/ok/reject/noMount=%u/%u/%u/%u pace=%u/%ums "
        "ep=busy/stalled=%u/%u last=%u/%u rx=%u "
        "live=q/dispatched/drop=%u/%u/%u/%u smf=cleanup/stalled=%u/%u "
        "health=%u reject=%u stall=%u/%u block=%ums max=%ums "
        "susp=%u/%u/%u up=%ums\n",
        static_cast<unsigned>(g_transport.mounted() ? 1 : 0),
        static_cast<unsigned>(usb.mountUpEvents),
        static_cast<unsigned>(usb.mountDownEvents),
        static_cast<unsigned>(usb.txAttempts),
        static_cast<unsigned>(usb.txAccepted),
        static_cast<unsigned>(usb.txRejected),
        static_cast<unsigned>(usb.txNotMounted),
        static_cast<unsigned>(usb.txPacingWaits),
        static_cast<unsigned>(usb.txPacingWaitMicros / 1000u),
        static_cast<unsigned>(usb.txRejectedEndpointBusy),
        static_cast<unsigned>(usb.txRejectedEndpointStalled),
        static_cast<unsigned>(usb.endpointBusyOnLastReject ? 1 : 0),
        static_cast<unsigned>(usb.endpointStalledOnLastReject ? 1 : 0),
        static_cast<unsigned>(usb.rxPackets),
        static_cast<unsigned>(g_controlQueue.approximateSize()),
        static_cast<unsigned>(g_diagnostics.dispatchedControl),
        static_cast<unsigned>(g_controlQueue.droppedNoteOnCount()),
        static_cast<unsigned>(g_controlQueue.droppedCriticalCount()),
        static_cast<unsigned>(g_diagnostics.smfCleanupRetries),
        static_cast<unsigned>(g_smfTransportStalled ? 1 : 0),
        static_cast<unsigned>(endpoint.state),
        static_cast<unsigned>(endpoint.writeRejected),
        static_cast<unsigned>(endpoint.stalledTransitions),
        static_cast<unsigned>(endpoint.recoveredTransitions),
        static_cast<unsigned>(endpoint.currentBlockedMs),
        static_cast<unsigned>(endpoint.maximumBlockedMs),
        static_cast<unsigned>(g_transport.suspended() ? 1 : 0),
        static_cast<unsigned>(usb.suspendEvents),
        static_cast<unsigned>(usb.resumeEvents),
        static_cast<unsigned>(millis()));
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    const auto timeline = GroovePuterMidi::projectTransportTimeline().snapshot();
    Serial.printf(
        "[SEQTRAK-LINK] state=%u engaged=%u host=%u inputMounted=%u queue=%u "
        "native=%u usbOut=%u suspended=%u clockValid=%u playing=%u clockMiss=%u\n",
        unsigned(GroovePuterMidi::ExternalDeviceLink::readerStatus()),
        unsigned(GroovePuterMidi::ExternalDeviceLink::engaged()),
        unsigned(usbHostRole()),
        unsigned(g_usbInputMounted), unsigned(g_externalTransportQueue != nullptr),
        unsigned(GroovePuterMidi::ExternalDeviceLink::activeProfileEnabled()),
        unsigned(g_wire.primaryEnabled()), unsigned(g_transport.suspended()),
        unsigned(timeline.valid), unsigned(timeline.playing), unsigned(timeline.readMissed));
#endif
}

enum class PendingKind : uint8_t {
    None = 0,
    Transport,
    Pattern,
    PatternDrumGate,
    Smf,
};

void applyCardputerMidiOutDestination(bool panicSwitchedOffWires);
void serviceUsbOutputDisablePanic();
void serviceCutoffAutomation();
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
void serviceSeqtrakQuickMidi();
#endif

void midiDispatchTask(void*) {
    // Apply the project's MIDI OUT destination (default USB+DIN) before the
    // owner begins, so the first mounted() already describes the selected
    // wires. Nothing has sounded yet, so no all-notes-off is needed. With DIN
    // selected, mounted() remains true even when output is disabled and no USB
    // host exists; UsbMidiOutput's enabled gate also covers SMF and generated
    // notes.
    applyCardputerMidiOutDestination(false);
    if (!g_output.begin()) {
        Serial.println("[MIDI-DISPATCH] USB MIDI begin failed");
    }
    g_dinDriverOpen.storeRelease(
        GroovePuterMidi::cardputerUartMidiTransport().mounted() ? 1u : 0u);
    GroovePuterMidi::publishPatternRouteView(g_output.patternRouteView());
    g_output.setEnabled(
        GroovePuterMidi::midiDeviceProfileRuntime().settings().enabled);

    ScheduledMusicalEvent pendingMusical{};
    ScheduledMusicalEvent pendingDrumGate{};
    ScheduledMidiTransportEvent pendingTransport{};
    ScheduledSmfMidiEvent pendingSmf{};
    bool hasPendingMusical = false;
    bool hasPendingTransport = false;
    uint8_t transportSendAttempts = 0;
    bool hasPendingSmf = false;
    uint8_t smfFailedAttempts = 0;
    uint32_t lastFairnessYieldMs = millis();
    uint32_t pendingSmfLatenessUs = 0;
    // Stack flags of the loop (no class state): the pending event's epoch was
    // seen current by an earlier read; last late check dropped on a miss.
    bool pendingSmfEpochVerified = false;
    bool pendingSmfMissDrop = false;

    // Any wait in this loop gives CPU0 to the idle task, so it also resets
    // the fairness budget below (no extra 1 ms sleep right after a wait).
    auto blockFor = [&](TickType_t ticks) {
        ulTaskNotifyTake(pdTRUE, ticks);
        lastFairnessYieldMs = millis();
    };

    auto cancelClock = [&]() {
        if (pendingTransport.type == MidiTransportEventType::Clock)
            clockDiagnostics().complete(pendingTransport.generation, ClockResult::Cancelled);
    };

    auto clearPendingSmf = [&]() {
        hasPendingSmf = false;
        smfFailedAttempts = 0;
        pendingSmfLatenessUs = 0;
        pendingSmfEpochVerified = false;
        pendingSmfMissDrop = false;
    };

    while (true) {
        // Every branch that waits for a deadline blocks, but dispatching a
        // due event and dropping a stale one do not. A backlog of due or
        // stale events - a saturated queue, a resume anchored in the past -
        // keeps this loop runnable and starves the CPU0 idle task until the
        // task watchdog fires. The budget is checked at the top of every
        // iteration so no `continue` can skip it (it used to sit at the end).
        {
            const uint32_t nowMs = millis();
            if (nowMs - lastFairnessYieldMs >= kDispatchFairnessYieldMs) {
                lastFairnessYieldMs = nowMs;
                ++g_diagnostics.dispatchFairnessYields;
                vTaskDelay(1);
            }
        }
        // MIDI OUT first, so pollConnection() below already sees the selected
        // wires' mounted state before anything is sent in this pass.
        applyCardputerMidiOutDestination(true);
        serviceUsbOutputDisablePanic();
        g_output.pollConnection();
        // D5: retry NoteOffs the wire refused, without waiting for another event
        // on the same lane. Bounded to a 5 ms cadence inside the output object.
        (void)g_output.servicePendingReleases(static_cast<uint32_t>(micros()));
#ifndef GROOVEPUTER_DX_SPLIT_BENCH
        serviceCutoffAutomation();
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
        serviceSeqtrakQuickMidi();
#endif
#endif
        g_transport.pollSuspendState();
#ifndef GROOVEPUTER_DX_SPLIT_BENCH
        // Bounded per iteration: the DIN wire moves 320 us per byte, so the
        // transport queues and this drains what the UART driver will take.
        GroovePuterMidi::cardputerUartMidiTransport().service();
#endif
        drainIncomingMidiPackets();
        drainIncomingUartRealtime();

        // Existing PatternPlayer and live cleanup remain ahead of scheduled
        // lifecycle traffic. SMF cleanup is independent and cannot silence a
        // Pattern/PERFORM owner of the same physical channel+note.
        serviceFollowMute();
        if (GlobalPanic::drain(g_inputQueue,g_inputDispatcher)) {
            hasPendingMusical=false;
            MusicalEvent stale{};
            for(unsigned i=0;i<256 && g_controlQueue.tryPop(stale);++i) {}
            if(g_patternQueue) {
                for(unsigned i=0;i<256 && g_patternQueue->tryPop(pendingMusical);++i) {}
            }
#ifdef GROOVEPUTER_DX_SPLIT_BENCH
            g_dxBench.panic(true);
            g_dxBench.panic(false);
#else
            g_output.panicLiveOutputs();
#endif
            clearPendingSmf();
            beginSmfCleanup();
        }
        if (g_patternQueue != nullptr) {
            if (!hasPendingTransport) {
                hasPendingTransport =
                    g_patternQueue->transportQueue().tryPop(pendingTransport);
                if (!hasPendingTransport) {
                    hasPendingTransport = g_patternQueue->transportQueue()
                        .takePendingCriticalRecovery(pendingTransport);
                }
            }
            if (!hasPendingMusical) {
                hasPendingMusical = g_patternQueue->tryPop(pendingMusical);
            }
        }
        // A restart may publish a barrier and the next downbeat together.
        // Consume the barrier after dequeue, before validating the generation,
        // so it cannot be deferred until after the new note has sounded.
        dispatchPatternPanics();
        dispatchControlPanics();
        dispatchSmfPanic();
#ifdef GROOVEPUTER_DX_SPLIT_BENCH
        // Retire a generation before any pending attack can reach a wire.
        // Service even without new input so refused releases cannot stick.
        g_dxBench.setClockSource(GroovePuterMidi::transportClockRuntime().source());
        g_dxBench.service(micros());
        // Drain this pass's Clock before any idle wait.
        GroovePuterMidi::cardputerUartMidiTransport().service();
        g_dxBenchState.storeRelease((g_dxBench.active() ? 1u : 0u) |
                                    (g_dxBench.checkOutput() ? 2u : 0u));
#endif

        if (g_smfQueue != nullptr && !hasPendingSmf && !g_smfCleanupPending) {
            hasPendingSmf = g_smfQueue->tryPop(pendingSmf);
#ifdef GROOVEPUTER_DX_SPLIT_BENCH
            // Never count an excluded SMF note as sent or acquire its owner.
            if (hasPendingSmf && pendingSmf.type != ScheduledSmfMidiEventType::SongPositionPointer)
                clearPendingSmf();
#endif
        }

#if defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC) && !defined(GROOVEPUTER_DX_SPLIT_BENCH)
        {
            const auto timeline = GroovePuterMidi::projectTransportTimeline().snapshot();
            GroovePuterMidi::ExternalDeviceLink::serviceStopped(
                millis(), g_midiIoState.usbInputGeneration(),
                !usbHostRole() && g_usbInputMounted && g_externalTransportQueue != nullptr,
                g_wire.primaryEnabled() && !g_transport.suspended(),
                !hasPendingTransport && !hasPendingMusical && !hasPendingSmf &&
                    !g_patternDrumGates.peekEarliest(pendingDrumGate),
                timeline.readMissed, timeline.valid && !timeline.playing,
                timeline.valid && timeline.playing,
                [](const uint8_t* packetBytes) {
                    return g_transport.sendReadFragment(packetBytes);
                });
        }
#endif
        // Drain queued GP-master realtime traffic immediately after a source
        // switch. The second check at the physical write closes the <=1.5 ms
        // deadline-wait race; this early check prevents stale lifecycle packets
        // from surviving a quick SEQ MASTER -> GP MASTER round trip.
        if (hasPendingTransport &&
            (!g_output.enabled() ||
             !GroovePuterMidi::transportClockSourcePublishesOutboundClock(
                 GroovePuterMidi::transportClockRuntime().source()))) {
            ++g_diagnostics.outboundTransportSuppressed;
            cancelClock();
            hasPendingTransport = false;
            continue;
        }

        if (hasPendingTransport &&
            !scheduledMidiTransportEventFrameIsValid(
                pendingTransport, kBlockFrames)) {
            ++g_diagnostics.invalidFrameDrops;
            cancelClock();
            hasPendingTransport = false;
            continue;
        }

        if (hasPendingTransport &&
            pendingTransport.type == MidiTransportEventType::Clock &&
            !scheduledMidiTransportEventGenerationIsCurrent(
                pendingTransport,
                g_patternQueue->transportQueue().generation())) {
            ++g_diagnostics.clockStaleGenerationDrops;
            cancelClock();
            hasPendingTransport = false;
            continue;
        }

        if (hasPendingMusical &&
            !scheduledMusicalEventFrameIsValid(
                pendingMusical, kBlockFrames)) {
            ++g_diagnostics.invalidFrameDrops;
            g_patternQueue->invalidateTarget(pendingMusical.event.target);
            hasPendingMusical = false;
            continue;
        }

        if (hasPendingMusical) {
            const uint32_t currentGeneration =
                g_patternQueue->generationFor(pendingMusical.event.target);
            if (!scheduledMusicalEventGenerationIsCurrent(
                    pendingMusical, currentGeneration)) {
                ++g_diagnostics.staleGenerationDrops;
                hasPendingMusical = false;
                continue;
            }
        }

        bool hasPendingDrumGate =
            g_patternDrumGates.peekEarliest(pendingDrumGate);
        if (hasPendingDrumGate &&
            !scheduledMusicalEventFrameIsValid(
                pendingDrumGate, kBlockFrames)) {
            ++g_diagnostics.invalidFrameDrops;
            g_patternDrumGates.consume(pendingDrumGate.event.channel);
            if (g_patternQueue != nullptr) {
                g_patternQueue->invalidateTarget(MusicalEventTarget::Drums);
            }
            continue;
        }
        if (hasPendingDrumGate && g_patternQueue != nullptr &&
            !scheduledMusicalEventGenerationIsCurrent(
                pendingDrumGate,
                g_patternQueue->generationFor(MusicalEventTarget::Drums))) {
            ++g_diagnostics.staleGenerationDrops;
            g_patternDrumGates.consume(pendingDrumGate.event.channel);
            continue;
        }

        if (hasPendingSmf &&
            !scheduledSmfMidiEventFrameIsValid(pendingSmf, kBlockFrames)) {
            ++g_diagnostics.invalidFrameDrops;
            beginSmfCleanup();
            clearPendingSmf();
            continue;
        }

        if (hasPendingSmf && g_smfQueue != nullptr &&
            g_smfQueue->transportFailed()) {
            ++g_diagnostics.smfStaleGenerationDrops;
            clearPendingSmf();
            continue;
        }

        if (hasPendingSmf && g_smfQueue != nullptr &&
            !scheduledSmfMidiEventGenerationIsCurrent(
                pendingSmf, g_smfQueue->generation())) {
            ++g_diagnostics.smfStaleGenerationDrops;
            clearPendingSmf();
            continue;
        }

        if (hasPendingSmf && pendingSmf.projectTransportEpoch != 0) {
            // A snapshot miss (seqlock) is "unknown", not STOP: no sleep, no
            // `continue`, nothing else waits. Only a definite answer drops.
            const SmfProjectGateResult gate = projectSmfGate(
                pendingSmf, SmfGatePhase::Early, pendingSmfEpochVerified);
            pendingSmfEpochVerified = gate.verifiedCurrent;
            if (gate.action == SmfProjectGateAction::DropStale) {
                if (gate.missDrop) {
                    ++g_diagnostics.smfSnapshotMissDrops;
                } else {
                    ++g_diagnostics.smfTransportEpochDrops;
                }
                clearPendingSmf();
                continue;
            }
        }

        if (!hasPendingTransport && !hasPendingMusical &&
            !hasPendingDrumGate && !hasPendingSmf) {
            drainControlEvents();
            logDiagnosticsIfDue();
            blockFor(pdMS_TO_TICKS(2));
            continue;
        }

        PendingKind kind = PendingKind::None;
        if (hasPendingTransport) kind = PendingKind::Transport;
        if (hasPendingMusical) {
            if (kind == PendingKind::None ||
                (kind == PendingKind::Transport &&
                 !scheduledMidiTransportEventBeforeMusical(pendingTransport, pendingMusical))) {
                kind = PendingKind::Pattern;
            }
        }
        if (hasPendingDrumGate) {
            bool gateWins = kind == PendingKind::None;
            if (kind == PendingKind::Transport) {
                gateWins = !scheduledMidiTransportEventBeforeMusical(
                    pendingTransport, pendingDrumGate);
            } else if (kind == PendingKind::Pattern) {
                gateWins = scheduledMusicalEventBefore(
                    pendingDrumGate, pendingMusical);
            }
            if (gateWins) kind = PendingKind::PatternDrumGate;
        }
        if (hasPendingSmf && !g_smfCleanupPending) {
            bool smfWins = kind == PendingKind::None;
            if (kind == PendingKind::Transport) {
                smfWins = !transportBeforeSmf(pendingTransport, pendingSmf);
            } else if (kind == PendingKind::Pattern) {
                smfWins = !musicalBeforeSmf(pendingMusical, pendingSmf);
            } else if (kind == PendingKind::PatternDrumGate) {
                smfWins = !musicalBeforeSmf(pendingDrumGate, pendingSmf);
            }
            if (smfWins) kind = PendingKind::Smf;
        }

        // Resolve the original Pattern/SMF tie first. A paced burst of notes
        // on this edge can otherwise exhaust Clock's 5 ms lateness allowance.
        if (hasPendingTransport &&
            (kind == PendingKind::Pattern || kind == PendingKind::PatternDrumGate)) {
            const auto& first = kind == PendingKind::Pattern
                ? pendingMusical : pendingDrumGate;
            if (midiClockRoundsPastPatternEvent(pendingTransport, first)) {
                kind = PendingKind::Transport;
            }
        }

        if (kind == PendingKind::None) {
            drainControlEvents();
            blockFor(pdMS_TO_TICKS(1));
            continue;
        }

        uint32_t blockSequence = 0;
        uint16_t frameOffset = 0;
        switch (kind) {
            case PendingKind::Transport:
                blockSequence = pendingTransport.blockSequence;
                frameOffset = pendingTransport.frameOffset;
                break;
            case PendingKind::Pattern:
                blockSequence = pendingMusical.blockSequence;
                frameOffset = pendingMusical.frameOffset;
                break;
            case PendingKind::PatternDrumGate:
                blockSequence = pendingDrumGate.blockSequence;
                frameOffset = pendingDrumGate.frameOffset;
                break;
            case PendingKind::Smf:
                blockSequence = pendingSmf.blockSequence;
                frameOffset = pendingSmf.frameOffset;
                break;
            case PendingKind::None:
                break;
        }

        uint32_t deadlineMicros = 0;
        if (!deadlineFor(blockSequence, frameOffset, deadlineMicros)) {
            drainControlEvents();
            blockFor(pdMS_TO_TICKS(1));
            continue;
        }

        const uint32_t nowMicros = micros();
        const int32_t untilDeadline = static_cast<int32_t>(
            deadlineMicros - nowMicros);
        if (untilDeadline > 1500) {
            drainControlEvents();
            blockFor(pdMS_TO_TICKS(1));
            continue;
        }
        if (untilDeadline > 0) {
            esp_rom_delay_us(static_cast<uint32_t>(untilDeadline));
        } else if (untilDeadline < 0) {
            const uint32_t lateness = static_cast<uint32_t>(-untilDeadline);
            ++g_diagnostics.lateEvents;
            if (lateness > g_diagnostics.maximumLatenessUs) {
                g_diagnostics.maximumLatenessUs = lateness;
            }
            if (kind == PendingKind::Transport &&
                pendingTransport.type == MidiTransportEventType::Clock) {
                ++g_diagnostics.clockLate;
                clockDiagnostics().late(pendingTransport.generation, lateness);
                if (lateness > kClockStaleThresholdUs) {
                    ++g_diagnostics.clockDropped;
                    clockDiagnostics().complete(pendingTransport.generation, ClockResult::Stale);
                    hasPendingTransport = false;
                    continue;
                }
            }
            if (kind == PendingKind::Smf) {
                const SmfLateDispatchAction action = smfLateDispatchAction(
                    pendingSmf.type,
                    lateness,
                    kSmfStaleNoteOnThresholdUs);
                if (action == SmfLateDispatchAction::DropLateNoteOn) {
                    ++g_diagnostics.smfLateNoteOnDrops;
                    clearPendingSmf();
                    continue;
                }
                pendingSmfLatenessUs = lateness;
            }
        }

        if (kind == PendingKind::Transport) {
            if (!g_output.enabled() ||
                !GroovePuterMidi::transportClockSourcePublishesOutboundClock(
                    GroovePuterMidi::transportClockRuntime().source())) {
                ++g_diagnostics.outboundTransportSuppressed;
                cancelClock();
            } else if (pendingTransport.type == MidiTransportEventType::Clock &&
                !scheduledMidiTransportEventGenerationIsCurrent(
                    pendingTransport,
                    g_patternQueue->transportQueue().generation())) {
                ++g_diagnostics.clockStaleGenerationDrops;
                cancelClock();
            } else if (!dispatchTransportEvent(pendingTransport) &&
                       pendingTransport.type != MidiTransportEventType::Clock &&
                       transportSendAttempts < kTransportSendAttemptLimit) {
                // Keep the event pending: the next pass retries it after the
                // pacer slot. Clock stays drop-on-failure, it goes stale fast.
                ++transportSendAttempts;
                ++g_diagnostics.transportSendRetries;
                continue;
            }
            hasPendingTransport = false;
            transportSendAttempts = 0;
        } else if (kind == PendingKind::Pattern) {
            if (scheduledMusicalEventGenerationIsCurrent(
                    pendingMusical,
                    g_patternQueue->generationFor(
                        pendingMusical.event.target))) {
                bool dispatch = true;
                if (pendingMusical.event.source ==
                        MusicalEventSource::PatternPlayer &&
                    pendingMusical.event.type == MusicalEventType::NoteOn &&
                    GroovePuterMidi::followOutputSilenced()) {
                    dispatch = false;
                    ++g_diagnostics.followMuteDrops;
                } else if (pendingMusical.event.source ==
                        MusicalEventSource::PatternPlayer &&
                    pendingMusical.event.target == MusicalEventTarget::Drums &&
                    pendingMusical.event.type == MusicalEventType::NoteOn) {
                    dispatch = g_patternDrumGates.scheduleOrExtend(
                        pendingMusical,
                        GroovePuterMidi::kDefaultDrumGateMs,
                        kSampleRate,
                        static_cast<uint16_t>(kBlockFrames));
                    if (dispatch) {
                        ++g_diagnostics.patternDrumGates;
                    } else {
                        ++g_diagnostics.patternDrumGateFailures;
                        g_patternQueue->invalidateTarget(
                            MusicalEventTarget::Drums);
                    }
                }
                if (dispatch) {
                    dispatchVoice(pendingMusical.event);
                    ++g_diagnostics.dispatchedScheduled;
                }
            } else {
                ++g_diagnostics.staleGenerationDrops;
            }
            hasPendingMusical = false;
        } else if (kind == PendingKind::PatternDrumGate) {
            if (g_patternQueue == nullptr ||
                !scheduledMusicalEventGenerationIsCurrent(
                    pendingDrumGate,
                    g_patternQueue->generationFor(
                        MusicalEventTarget::Drums))) {
                ++g_diagnostics.staleGenerationDrops;
                g_patternDrumGates.consume(pendingDrumGate.event.channel);
            } else {
                const uint8_t releases = g_patternDrumGates.releaseCount(
                    pendingDrumGate.event.channel);
                for (uint8_t i = 0; i < releases; ++i) {
                    dispatchVoice(pendingDrumGate.event);
                    ++g_diagnostics.patternDrumGateReleases;
                }
                g_patternDrumGates.consume(pendingDrumGate.event.channel);
            }
        } else {
            if (g_smfQueue == nullptr ||
                !scheduledSmfMidiEventGenerationIsCurrent(
                    pendingSmf, g_smfQueue->generation())) {
                ++g_diagnostics.smfStaleGenerationDrops;
                clearPendingSmf();
            } else if (pendingSmf.type == ScheduledSmfMidiEventType::NoteOn &&
                       GroovePuterMidi::smfTrackMuteState().isMuted(
                           pendingSmf.trackIndex)) {
                ++g_diagnostics.smfStaleGenerationDrops;
                clearPendingSmf();
            } else if (pendingSmf.type == ScheduledSmfMidiEventType::NoteOn &&
                       GroovePuterMidi::followOutputSilenced()) {
                ++g_diagnostics.followMuteDrops;
                clearPendingSmf();
            } else if (pendingSmf.type == ScheduledSmfMidiEventType::NoteOn &&
                       !projectSmfNoteOnStillCurrent(
                           pendingSmf, pendingSmfEpochVerified,
                           pendingSmfMissDrop)) {
                // Stop/Restart can happen during the final <=1.5 ms busy-wait.
                // Recheck the live transport immediately before the USB write.
                // A seqlock miss that could not be verified is counted apart
                // from a real epoch change.
                if (pendingSmfMissDrop) {
                    ++g_diagnostics.smfSnapshotMissDrops;
                } else {
                    ++g_diagnostics.smfTransportEpochDrops;
                }
                clearPendingSmf();
            } else if (dispatchSmfEvent(pendingSmf)) {
                if (!g_smfQueue->recordDispatched(pendingSmf)) {
                    // The NoteOn reached the wire but bounded track
                    // ownership could not be committed. Scoped global
                    // SMF cleanup is the only safe recovery.
                    beginSmfCleanup();
                }
                ++g_diagnostics.smfSent;
                recordRecoveredSmfSendBlock();
                if (pendingSmfLatenessUs > 0) {
                    if (pendingSmf.type == ScheduledSmfMidiEventType::NoteOn) {
                        ++g_diagnostics.smfLateNoteOnSent;
                        if (pendingSmfLatenessUs >
                            g_diagnostics.smfMaxNoteOnLatenessUs) {
                            g_diagnostics.smfMaxNoteOnLatenessUs =
                                pendingSmfLatenessUs;
                        }
                    } else {
                        ++g_diagnostics.smfLateNoteOffSent;
                    }
                }
                clearPendingSmf();
            } else {
                ++g_diagnostics.smfSendRetries;
                if (smfFailedAttempts < UINT8_MAX) ++smfFailedAttempts;
                if (g_smfSendBlockStartedUs == 0) {
                    g_smfSendBlockStartedUs = micros();
                }
                const SmfSendFailureAction action = smfSendFailureAction(
                    pendingSmf, smfFailedAttempts);
                if (action == SmfSendFailureAction::DropNoteOn) {
                    // The write never reached the wire, so nothing is owned and
                    // there is nothing to clean up. Shedding the NoteOn is the
                    // whole point of this action; escalating to a transport
                    // failure here stopped playback on any burst that briefly
                    // filled the TX FIFO.
                    ++g_diagnostics.smfSendDrops;
                    clearPendingSmf();
                } else if (action == SmfSendFailureAction::BeginCleanup) {
                    // UsbMidiOutput retains ownership after a failed NoteOff.
                    // Move recovery to the paced all-notes-off path.
                    beginSmfCleanup();
                    clearPendingSmf();
                }
                // A pending task notification must not turn USB backpressure
                // into a zero-delay retry loop that starves UI and TinyUSB.
                vTaskDelay(kSmfRetryDelay);
            }
        }

        drainControlEvents(2);
        logDiagnosticsIfDue();

    }
}

// PROJECT -> MIDI OUT is requested from scene/UI code and applied only by
// midiDispatchTask. That task is the single writer of the DIN ring, the USB
// endpoint and the tee's wire flags; see midi_out_destination.h.
GroovePuterMidi::MidiOutDestinationRequest g_midiOutDestination;
uint32_t g_nextUsbOffPanicAttemptMs = 0;

void applyCardputerMidiOutDestination(bool panicSwitchedOffWires) {
    using GroovePuterMidi::MidiOutDestination;
    MidiOutDestination destination = GroovePuterMidi::kDefaultMidiOutDestination;
    if (!g_midiOutDestination.takeChange(destination)) {
        if (panicSwitchedOffWires) return;
        // Boot without a request yet: the default stays in force.
    }
#ifdef GROOVEPUTER_DX_SPLIT_BENCH
    // begin() still opens both drivers. Keep every legacy writer, including
    // controller recovery and any old SMF cleanup, off the physical ports.
    g_wire.setPrimaryEnabled(false, false);
    g_wire.setSecondaryEnabled(false, false);
    if (panicSwitchedOffWires) g_controlQueue.discardPending();
    g_dxBench.configure(GroovePuterMidi::midiDeviceProfileRuntime().settings(),
                        !usbHostRole() && CardputerUsbRoleRuntime::activeRole() == UsbBootRole::Device,
                        destination);
#else
    const bool usb = GroovePuterMidi::midiOutUsesUsb(destination);
    const bool din = GroovePuterMidi::midiOutUsesDin(destination);
    if (panicSwitchedOffWires && !din && g_wire.secondaryEnabled()) {
        // Turning the wire off must not leave a follower running or notes
        // sounding on it: Stop (harmless when stopped), then CC123 on every
        // channel, since the owner's NoteOffs will no longer reach DIN. Both
        // are queued on the UART owner and retried by its service(), which runs
        // whether or not the wire is enabled, so a full queue cannot drop them.
        auto& dinTransport = GroovePuterMidi::cardputerUartMidiTransport();
        dinTransport.requestStop();
        dinTransport.requestChannelPanics(0xffffu);
    }
    // Switching USB off queues the same Stop + all-notes-off for the USB
    // endpoint inside the tee (serviceUsbOutputDisablePanic below), one packet
    // per pass, sent directly to the USB transport from this task, the only
    // USB writer. A wire switched on at runtime gets no Clock/Continue until
    // the next Start (see TeeMidiTransport::setPrimaryEnabled). At boot nothing
    // has sounded or started.
    g_wire.setPrimaryEnabled(usb, panicSwitchedOffWires);
    g_wire.setSecondaryEnabled(din, panicSwitchedOffWires);
    g_nextUsbOffPanicAttemptMs = 0;
#endif
    g_midiOutDestination.markApplied(destination);
}

// One packet per pass at the SMF cleanup cadence: Stop + 16 x CC123 take about
// 170 ms on a reading host, and each pass costs at most one paced USB write, so
// DIN Clock in the same loop is not delayed. A host that never reads gives up
// after kPrimaryDisablePanicAttemptLimit refused passes (about 320 ms).
void serviceUsbOutputDisablePanic() {
    if (g_wire.primaryEnabled() || g_wire.primaryDisablePanicPending() == 0u) return;
    const uint32_t nowMs = millis();
    if (g_nextUsbOffPanicAttemptMs != 0 &&
        static_cast<int32_t>(nowMs - g_nextUsbOffPanicAttemptMs) < 0) {
        return;
    }
    g_wire.servicePrimaryDisablePanic();
    g_nextUsbOffPanicAttemptMs = nowMs + kSmfCleanupRetryDelayMs;
}

// CUTOFF / AUTO SWEEP per synth voice. Each voice has one selected controller
// (one of GroovePuterMidi::kControllers) with its own held value, its own known
// flag, and one sweep. The UI only publishes requests; only the dispatcher applies
// them and sends controller values, through the same g_output that owns every
// other note and CC on the wire.
struct VoiceControl {
    GroovePuterMidi::CutoffVoice control;         // held values, selection, the sweep
    bool returning = false;                       // sweep shape for the next start
    uint8_t durationIndex = GroovePuterMidi::kDefaultDurationIndex;  // into kDurations
};
VoiceControl g_voice[2];
uint32_t g_cutoffRequestApplied[2] = {0, 0};
// Retry clock per voice and controller: a refused level is sent again after 20 ms.
uint32_t g_cutoffNextTryMs[2][GroovePuterMidi::kControllerCount] = {};
// One bit per controller records whether its deadline has been initialized.
// millis() may already be past the signed half-range on first use after uptime.
uint16_t g_cutoffAttemptedMask[2] = {0, 0};   // one bit per controller index
uint8_t g_levelRotation[2] = {0, 0};          // where each voice's walk starts this pass

void emitControl(int voice, uint8_t controllerIndex, uint8_t value) {
    MusicalEvent event{MusicalEventType::ControlChange,
                       MusicalEventSource::PerformanceKeyboard,
                       voice == 0 ? MusicalEventTarget::SynthA : MusicalEventTarget::SynthB,
                       0, GroovePuterMidi::kControllers[controllerIndex].number, value, 0};
    g_output.handleMusicalEvent(event);
}

// Layers over the base of each controller: tilt offsets (GROOVEPUTER_TILT) and the
// macro-to-CC link are summed per controller and laid over the level without touching
// the held value, the selection or the sweep. A pending return to the base is kept per
// controller until the base has been delivered again.
uint16_t g_layerPending[2] = {0, 0};   // per voice, bit per controller index

uint8_t applyLayers(int voice, GroovePuterMidi::CutoffVoice& control,
                    GroovePuterMidi::CutoffVoice::Level* levels, uint8_t count) {
    static_assert(GroovePuterMidi::kControllers[0].number == 74 &&
                  GroovePuterMidi::kControllers[1].number == 91 &&
                  GroovePuterMidi::kControllers[2].number == 94 &&
                  GroovePuterMidi::kControllers[3].number == 71,
                  "tilt choices map to CUTOFF 0, REVERB 1, DELAY 2");
    int sums[GroovePuterMidi::kControllerCount] = {};
#ifdef GROOVEPUTER_TILT
    // Choice -> index into kControllers: 1 CUTOFF, 2 REVERB, 3 DELAY, (4 is gone), 5 ATTACK,
    // 6 RELEASE, 7 VOLUME, 8 PAN (kTiltChoiceMax).
    static constexpr uint8_t kChoiceIndex[9] = {255, 0, 1, 2, 3, 5, 6, 4, 7};
    const uint32_t word = GroovePuterTilt::gWord.loadAcquire();
    // The offsets reach only the synth the target names.
    const bool active = GroovePuterTilt::wordTargetsVoice(word, static_cast<uint8_t>(voice));
    // While TILT is on, an axis on REVERB or DELAY (0) or VOLUME (100) gets that value
    // when the controller has none yet, so the axis has a base to move from.
    if (active) {
        for (uint8_t axis = 0; axis < 3; ++axis) {
            const uint8_t choice = GroovePuterTilt::gAxisChoice[axis] <= GroovePuterTilt::kTiltChoiceMax
                                       ? GroovePuterTilt::gAxisChoice[axis] : 0;
            if (choice != 2 && choice != 3 && choice != 7) continue;
            const uint8_t index = kChoiceIndex[choice];
            GroovePuterMidi::CutoffVoice::Level probe{};
            if (!control.levelFor(index, probe)) {
                control.setDefault(index, choice == 7 ? 70 : 0);
            }
        }
    }
    const int offsets[3] = {active ? GroovePuterTilt::wordX(word) : 0,
                            active ? GroovePuterTilt::wordY(word) : 0,
                            active ? GroovePuterTilt::wordZ(word) : 0};
    for (uint8_t axis = 0; axis < 3; ++axis) {
        uint8_t choice = GroovePuterTilt::gAxisChoice[axis] <= GroovePuterTilt::kTiltChoiceMax
                             ? GroovePuterTilt::gAxisChoice[axis] : 0;
        if (choice == 4) choice = 0;   // RESO is no longer an axis choice
        if (choice == 0) continue;   // assigned to none
        sums[kChoiceIndex[choice]] += offsets[axis];   // axes on one controller add up
    }
#endif
    // The macro-to-CC link: the published macro state and the page's link mode.
    const GroovePuterPerformance::Macros::State macros =
        GroovePuterPerformance::Macros::unpackState(
            GroovePuterPerformance::MacroCc::gPublishedMacroState.load(std::memory_order_acquire));
    const auto link = static_cast<GroovePuterPerformance::MacroCc::Link>(
        GroovePuterPerformance::MacroCc::gLinkMode);
    int macroOffsets[GroovePuterMidi::kControllerCount];
    GroovePuterPerformance::MacroCc::offsetsFor(macros, link, static_cast<uint8_t>(voice),
                                                macroOffsets);
    for (uint8_t i = 0; i < GroovePuterMidi::kControllerCount; ++i) sums[i] += macroOffsets[i];

    uint16_t& pending = g_layerPending[voice];
    for (uint8_t index = 0; index < GroovePuterMidi::kControllerCount; ++index) {
        const uint16_t bit = static_cast<uint16_t>(1u << index);
        const bool wasPending = (pending & bit) != 0u;
        if (sums[index] == 0 && !wasPending) continue;
        const GroovePuterMidi::CutoffController& info = GroovePuterMidi::kControllers[index];
        // The base: the level already in this frame, or the held value, or none.
        int found = -1;
        for (uint8_t i = 0; i < count; ++i) {
            if (levels[i].index == index) { found = i; break; }
        }
        GroovePuterMidi::CutoffVoice::Level level{};
        bool baseKnown = found >= 0;
        if (found >= 0) {
            level = levels[found];
        } else {
            baseKnown = control.levelFor(index, level);
        }
        // EXPRESSION rests at 127 when nothing was set; the others follow the layer rules.
        const int fallback = index == GroovePuterPerformance::MacroCc::kIndexExpr ? 127 : -1;
        const GroovePuterMidi::LayerStep step = GroovePuterMidi::composeLayer(
            info.kind, baseKnown, level.value, info.minValue, sums[index], wasPending, fallback);
        if (step.dropPending) pending = static_cast<uint16_t>(pending & ~bit);
        if (!step.send) continue;
        GroovePuterMidi::CutoffVoice::Level out{index,
            GroovePuterMidi::clampForController(index, step.value)};
        GroovePuterMidi::gLayerWire[index] = out.value;
        if (found >= 0) {
            levels[found] = out;
        } else if (count < GroovePuterMidi::kControllerCount) {
            levels[count++] = out;
        }
        if (sums[index] != 0) pending = static_cast<uint16_t>(pending | bit);
        if (step.returnsToBase &&
            g_output.cutoffDelivered(static_cast<uint8_t>(voice), info.number, step.value)) {
            pending = static_cast<uint16_t>(pending & ~bit);
        }
    }
    return count;
}

void serviceCutoffAutomation() {
    // A new device profile resets the sweep and the attempt bookkeeping, so the next
    // pass starts clean on the new device. Layer return bookkeeping is kept: a pending
    // return still has to reach the wire.
    static uint32_t profileRevision = 0;
    static bool profileSeen = false;
    const uint32_t revision = GroovePuterMidi::midiDeviceProfileRuntime().revision();
    if (!profileSeen || revision != profileRevision) {
        if (profileSeen) {
            for (int v = 0; v < 2; ++v) {
                GroovePuterMidi::gCutoffControl[v].request(GroovePuterMidi::CutoffRequest::kCancelSweep, 0);
                g_cutoffAttemptedMask[v] = 0;
            }
        }
        profileSeen = true;
        profileRevision = revision;
    }
    GroovePuterMidi::PassBudget budget;   // CC sends for both voices in this pass
    for (int voice = 0; voice < 2; ++voice) {
        auto& channel = GroovePuterMidi::gCutoffControl[voice];
        VoiceControl& state = g_voice[voice];
        const uint32_t request = channel.loadRequest();
        GroovePuterMidi::CutoffTransportView view;
        GroovePuterMidi::ProjectTransportBlockSnapshot snapshot;
        // The timeline is a seqlock: a read can lose to the audio task publishing a
        // block. That is not a STOP. Without a view this pass applies no request and
        // advances no sweep (an invalid view would cancel it); the request stays in
        // its word and the next pass takes it. Levels are still delivered below.
        const bool haveView =
            GroovePuterMidi::projectTransportTimeline().trySnapshot(snapshot);
        if (haveView) {
            view.valid = snapshot.valid;
            view.playing = snapshot.playing;
            view.epoch = snapshot.transportEpoch;
            view.bar = snapshot.absoluteSteps() / GroovePuterMidi::kProjectStepsPerBar;
        }

        if (haveView && request != 0u && request != g_cutoffRequestApplied[voice]) {
            g_cutoffRequestApplied[voice] = request;
            using Request = GroovePuterMidi::CutoffRequest;
            const uint8_t wanted = Request::controller(request);
            switch (Request::op(request)) {
                case Request::kSelectController:
                    state.control.select(wanted);
                    break;
                case Request::kManual:
                    state.control.select(wanted);
                    state.control.manual(Request::value(request));
                    break;
                case Request::kStartSweep:
                    state.control.select(wanted);
                    (void)state.control.startSweep(Request::value(request), view, state.returning,
                        GroovePuterMidi::kDurations[state.durationIndex]);
                    break;
                case Request::kCancelSweep:
                    state.control.cancelSweep();
                    break;
                case Request::kSetShape:
                    state.returning = Request::value(request) != 0;
                    break;
                case Request::kSetDuration: {
                    const uint8_t index = Request::value(request);
                    if (index < GroovePuterMidi::kDurationCount) state.durationIndex = index;
                    break;
                }
                case Request::kNone:
                    break;
            }
        }

        if (haveView) (void)state.control.tick(view);
        // Level delivery: the wire must hold each level the voice owns now (the sweep's
        // controller while it runs, and the selected one). A refused or unplugged send
        // is not recorded by the output, so it is retried here, at most every 20 ms per
        // controller, and a reconnect resends it. Nothing is sent before the user has
        // set a value.
        GroovePuterMidi::CutoffVoice::Level levels[GroovePuterMidi::kControllerCount];
        uint8_t levelCount = state.control.levels(levels);
        levelCount = applyLayers(voice, state.control, levels, levelCount);
        const uint32_t nowMs = millis();
        const uint8_t rotation = g_levelRotation[voice];
        if (levelCount > 0) {
            g_levelRotation[voice] = static_cast<uint8_t>((rotation + 1u) % levelCount);
        }
        for (uint8_t step = 0; step < levelCount; ++step) {
            const uint8_t i = GroovePuterMidi::rotatedIndex(step, levelCount, rotation);
            const uint8_t index = levels[i].index;
            const uint8_t held = levels[i].value;
            const uint16_t attemptedBit = static_cast<uint16_t>(1u << index);
            const bool hasAttempted =
                (g_cutoffAttemptedMask[voice] & attemptedBit) != 0u;
            if (!g_output.cutoffDelivered(static_cast<uint8_t>(voice),
                                          GroovePuterMidi::kControllers[index].number, held) &&
                GroovePuterMidi::cutoffSendDeadlineReached(
                    hasAttempted, nowMs, g_cutoffNextTryMs[voice][index])) {
                if (!budget.take()) continue;   // over this pass's budget: next pass
                emitControl(voice, index, held);
                g_cutoffNextTryMs[voice][index] =
                    nowMs + GroovePuterMidi::kCutoffSendIntervalMs;
                g_cutoffAttemptedMask[voice] |= attemptedBit;
            }
        }
        channel.publishKnobs(state.control);
        channel.publish(state.control.value(), state.control.sweeping(),
                        state.control.barsElapsed(view.bar), state.control.known(),
                        state.control.selected(), state.returning, state.durationIndex,
                        state.control.owner());
    }
}

#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
void serviceSeqtrakQuickMidi() {
    const bool wireReady =
        g_wire.primaryEnabled() && g_transport.mounted() && !g_transport.suspended();
    GroovePuterMidi::ExternalDeviceLink::serviceQuickMidi(
        millis(), g_midiIoState.usbInputGeneration(), wireReady,
        [](uint8_t ch, uint8_t note, uint8_t vel) {
            return g_transport.sendNoteOn(ch, note, vel);
        },
        [](uint8_t ch, uint8_t note, uint8_t vel) {
            return g_transport.sendNoteOff(ch, note, vel);
        },
        [](uint8_t ch, uint8_t cc, uint8_t val) {
            return g_transport.sendControlChange(ch, cc, val);
        });
}
#endif

}  // namespace

CardputerUsbMidiTransport::CardputerUsbMidiTransport() {
    descriptorRegistered_ = tinyusb_enable_interface(
        USB_INTERFACE_MIDI,
        TUD_MIDI_DESC_LEN,
        loadCardputerMidiDescriptor) == ESP_OK;
}

uint8_t CardputerUsbMidiTransport::clamp7Bit(uint8_t value) {
    return value > 127 ? 127 : value;
}

uint8_t CardputerUsbMidiTransport::clampChannel(uint8_t channel) {
    return channel > 15 ? 15 : channel;
}

bool CardputerUsbMidiTransport::begin() {
    if (begun_) return true;
    if (!descriptorRegistered_) return false;

    // The global transport constructor has already registered the MIDI
    // descriptor before Arduino app_main() assembles the composite device.
    diagnostics_ = {};
    mountStateKnown_ = false;
    lastMounted_ = false;
    suspendStateKnown_ = false;
    lastSuspended_ = false;
    txPacer_.reset();

    // Arduino app_main() starts TinyUSB only when an on-boot USB interface such
    // as CDC is enabled. The MIDI-only SEQTRAK profile has no such interface,
    // so start the already registered MIDI descriptor explicitly in that
    // configuration.
#if !ARDUINO_USB_CDC_ON_BOOT
    // Single binary: the saved boot role decides who owns the one USB-OTG controller.
    if (CardputerUsbRoleRuntime::activeRole() != UsbBootRole::Device) {
        begun_ = false;
        return false;
    }
    if (!USB.begin()) {
        begun_ = false;
        return false;
    }
#endif

    begun_ = true;
    return true;
}

bool CardputerUsbMidiTransport::mounted() const {
    // ESPUSB reports the whole composite as mounted once CDC is configured.
    // MIDI can still be unavailable while its interface is being claimed, so
    // use the class-specific TinyUSB state before accepting output packets.
    const bool nextMounted = begun_ && tud_midi_mounted();
    observeMountState(nextMounted);
    return nextMounted;
}

bool CardputerUsbMidiTransport::readyToSend(uint32_t) const {
    // A pass can write more than once. Its start time can predate the last
    // physical attempt, so sample the device clock for each readiness check.
    return txPacer_.ready(micros()) && !suspended();
}

bool CardputerUsbMidiTransport::suspended() const {
    return begun_ && tud_suspended();
}

void CardputerUsbMidiTransport::pollSuspendState() const {
    if (!begun_) return;
    const bool nowSuspended = tud_suspended();
    if (!suspendStateKnown_) {
        suspendStateKnown_ = true;
        lastSuspended_ = nowSuspended;
        return;
    }
    if (nowSuspended == lastSuspended_) return;
    lastSuspended_ = nowSuspended;
    if (nowSuspended) {
        ++diagnostics_.suspendEvents;
    } else {
        ++diagnostics_.resumeEvents;
    }
}

bool CardputerUsbMidiTransport::readPacket(midiEventPacket_t& packet) {
    if (!begun_) return false;
    // TinyUSB MIDI class FIFOs have one owner: MidiDispatchTask.
    configASSERT(xTaskGetCurrentTaskHandle() == g_dispatchTaskHandle);
    const bool received = tud_midi_packet_read(
        reinterpret_cast<uint8_t*>(&packet));
    if (received) ++diagnostics_.rxPackets;
    return received;
}

void CardputerUsbMidiTransport::observeMountState(bool mounted) const {
    if (!mountStateKnown_) {
        mountStateKnown_ = true;
        lastMounted_ = mounted;
        if (mounted) ++diagnostics_.mountUpEvents;
        return;
    }
    if (mounted == lastMounted_) return;
    lastMounted_ = mounted;
    if (mounted) {
        ++diagnostics_.mountUpEvents;
    } else {
        ++diagnostics_.mountDownEvents;
    }
}

#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
bool CardputerUsbMidiTransport::sendReadFragment(const uint8_t* bytes) {
    if (bytes[0] < 4 || bytes[0] > 7) return false;
    if (txPacer_.waitMicros(micros()) != 0) return false;
    midiEventPacket_t packet{bytes[0], bytes[1], bytes[2], bytes[3]};
    return writePacket(packet);
}
#endif

bool CardputerUsbMidiTransport::writePacket(midiEventPacket_t& packet) {
    // Interleave only real-time messages with an unfinished request.
    if (GroovePuterMidi::ExternalDeviceLink::partial() &&
        (packet.header < 4 || packet.header > 7) &&
        packet.header != 15) return false;
    // Keep physical TinyUSB FIFO access in the dispatcher task.
    configASSERT(xTaskGetCurrentTaskHandle() == g_dispatchTaskHandle);
    ++diagnostics_.txAttempts;
    if (!mounted()) {
        ++diagnostics_.txNotMounted;
        txPacer_.reset();
        observeEndpointWrite(false, false);
        return false;
    }

    const uint32_t pacingWaitUs = txPacer_.waitMicros(micros());
    if (pacingWaitUs > 0) {
        ++diagnostics_.txPacingWaits;
        diagnostics_.txPacingWaitMicros += pacingWaitUs;
        esp_rom_delay_us(pacingWaitUs);
    }
    txPacer_.recordAttempt(micros());

    if (!tud_midi_packet_write(reinterpret_cast<uint8_t*>(&packet))) {
        ++diagnostics_.txRejected;
        const bool endpointKnown = g_midiInEndpoint != 0;
        diagnostics_.endpointBusyOnLastReject =
            endpointKnown && usbd_edpt_busy(0, g_midiInEndpoint);
        diagnostics_.endpointStalledOnLastReject =
            endpointKnown && usbd_edpt_stalled(0, g_midiInEndpoint);
        if (diagnostics_.endpointBusyOnLastReject) {
            ++diagnostics_.txRejectedEndpointBusy;
        }
        if (diagnostics_.endpointStalledOnLastReject) {
            ++diagnostics_.txRejectedEndpointStalled;
        }
        observeEndpointWrite(true, false);
        return false;
    }
    ++diagnostics_.txAccepted;
    observeEndpointWrite(true, true);
    return true;
}

bool CardputerUsbMidiTransport::writeChannelPacket(uint8_t codeIndex,
                                                    uint8_t statusBase,
                                                    uint8_t zeroBasedChannel,
                                                    uint8_t note,
                                                    uint8_t velocity) {
    midiEventPacket_t packet{
        codeIndex,
        static_cast<uint8_t>(statusBase | clampChannel(zeroBasedChannel)),
        clamp7Bit(note),
        clamp7Bit(velocity),
    };
    return writePacket(packet);
}

bool CardputerUsbMidiTransport::writeRealtimePacket(uint8_t status) {
    if (status != kStatusTimingClock &&
        status != kStatusStart &&
        status != kStatusContinue &&
        status != kStatusStop) {
        return false;
    }

    midiEventPacket_t packet{
        kCinSingleByte,
        status,
        0,
        0,
    };
    return writePacket(packet);
}

bool CardputerUsbMidiTransport::sendNoteOn(uint8_t zeroBasedChannel,
                                           uint8_t note,
                                           uint8_t velocity) {
    return writeChannelPacket(kCinNoteOn,
                              kStatusNoteOn,
                              zeroBasedChannel,
                              note,
                              velocity);
}

bool CardputerUsbMidiTransport::sendNoteOff(uint8_t zeroBasedChannel,
                                           uint8_t note,
                                           uint8_t velocity) {
    return writeChannelPacket(kCinNoteOff,
                              kStatusNoteOff,
                              zeroBasedChannel,
                              note,
                              velocity);
}

bool CardputerUsbMidiTransport::sendPitchBend(uint8_t zeroBasedChannel,
                                              uint16_t value14) {
    if (value14 > 16383u) value14 = 16383u;
    return writeChannelPacket(kCinPitchBend, kStatusPitchBend,
                              zeroBasedChannel,
                              static_cast<uint8_t>(value14 & 0x7fu),
                              static_cast<uint8_t>((value14 >> 7u) & 0x7fu));
}

bool CardputerUsbMidiTransport::sendControlChange(uint8_t zeroBasedChannel,
                                                  uint8_t controller,
                                                  uint8_t value) {
    return writeChannelPacket(kCinControlChange,
                              kStatusControlChange,
                              zeroBasedChannel,
                              controller,
                              value);
}

bool CardputerUsbMidiTransport::sendTimingClock() {
    return writeRealtimePacket(kStatusTimingClock);
}

bool CardputerUsbMidiTransport::sendStart() {
    return writeRealtimePacket(kStatusStart);
}

bool CardputerUsbMidiTransport::sendStop() {
    return writeRealtimePacket(kStatusStop);
}

void CardputerUsbMidiTransport::flush() {
    // tud_midi_packet_write() queues a complete four-byte USB-MIDI event packet.
    // The pinned TinyUSB API exposes no additional flush operation.
}

bool registerCardputerUsbMidiSink(
    MusicalEventRouter& router,
    MusicalEventQueue& patternQueue,
    ExternalMidiTransportEventQueue& externalTransportQueue) {
    if (g_registered) return true;

    g_patternQueue = &patternQueue;
#ifndef GROOVEPUTER_DX_SPLIT_BENCH
    patternQueue.transportQueue().setClockDiagnostics(&clockDiagnostics());
#endif
    g_externalTransportQueue = &externalTransportQueue;
    // Incoming notes are for an external keyboard plugged into the Cardputer
    // (USB Host). In the COMPUTER role the other side is a sequencer or DAW:
    // its pattern notes must not play PERFORM or step-record into MELODY.
    // Realtime Clock/Start/Stop is handled before this route and still follows.
    g_midiIoState.setRoutes(GroovePuterMidi::MidiRoutes{
        usbHostRole(), false, true, true});
    // An external keyboard (Host) plays through the external output too; a Device session
    // must not echo the computer's notes back to it.
    UsbMidiOutput::setMidiInputThru(usbHostRole());
    g_midiIoState.requestUsbRole(
        usbHostRole() ? GroovePuterMidi::UsbRole::Host
                      : GroovePuterMidi::UsbRole::Device);
    g_midiIoState.boot();
    g_inputDispatcher.bind(router, g_midiIoState);
    g_inputDispatcher.setPerformSink(&g_externalNotes);
#ifdef GROOVEPUTER_USB_ACCEPT_DIAG
    g_externalNotes.setClock([]() -> uint32_t { return micros(); });
#endif
    g_inputParser.reset(GroovePuterMidi::InputSession{
        GroovePuterMidi::InputSource::Usb, g_midiIoState.usbInputGeneration()});
    g_patternDrumGates.clear();
    if (!router.addSink(g_queueSink)) {
        Serial.println("[MIDI-INIT] router sink registration failed");
        g_patternQueue = nullptr;
        g_externalTransportQueue = nullptr;
        return false;
    }

    g_dispatchTaskHandle = xTaskCreateStaticPinnedToCore(
        midiDispatchTask,
        "MidiDispatchTask",
        kMidiDispatchStackBytes,
        nullptr,
        2,
        g_dispatchTaskStack,
        &g_dispatchTaskBuffer,
        0);
    if (g_dispatchTaskHandle == nullptr) {
        Serial.printf(
            "[MIDI-INIT] static task creation failed freeInt=%u largest=%u\n",
            static_cast<unsigned>(
                heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
            static_cast<unsigned>(
                heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
        router.removeSink(g_queueSink);
        g_patternQueue = nullptr;
        g_externalTransportQueue = nullptr;
        g_dispatchTaskHandle = nullptr;
        return false;
    }

    g_registered = true;
    Serial.printf(
        "[MIDI-INIT] task ready freeInt=%u largest=%u\n",
        static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
        static_cast<unsigned>(
            heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
    return true;
}

GroovePuterMidi::MidiInputRoutingConfig cardputerMidiInputRuntimeRoutingConfig() {
    portENTER_CRITICAL(&g_inputConfigMux);
    const GroovePuterMidi::MidiInputRoutingConfig config = g_requestedInputConfig;
    portEXIT_CRITICAL(&g_inputConfigMux);
    return config;
}

bool applyCardputerMidiInputRuntimeRoutingConfig(
        const GroovePuterMidi::MidiInputRoutingConfig& config) {
    if (!GroovePuterMidi::MidiInputDispatcher::isValidConfig(config)) return false;
    bool changed = false;
    portENTER_CRITICAL(&g_inputConfigMux);
    if (!sameMidiInputConfig(g_requestedInputConfig, config)) {
        g_requestedInputConfig = config;
        ++g_requestedInputConfigVersion;
        if (g_requestedInputConfigVersion == 0u) ++g_requestedInputConfigVersion;
        changed = true;
    }
    portEXIT_CRITICAL(&g_inputConfigMux);
    if (changed) notifyDispatcher();
    return true;
}

void registerCardputerSmfMidiQueue(ScheduledSmfMidiEventQueue* queue) {
    g_smfQueue = queue;
    notifyDispatcher();
}

void publishCardputerUsbMidiBlockAnchor(uint32_t blockSequence,
                                        uint32_t playbackStartMicros) {
    const uint32_t start = g_playbackAnchor.advance(
        blockSequence, playbackStartMicros, kBlockDurationUs,
        g_patternQueue && g_patternQueue->publishingClock());
    g_anchorClock.publish(blockSequence, start + kOutputLatencyUs);
    g_anchorClock.markPublished();
    notifyDispatcher();
}

uint32_t cardputerUsbMidiOutputLatencyUs() {
    return kOutputLatencyUs;
}

bool snapshotCardputerUsbMidiBlockAnchor(uint32_t& blockSequence,
                                         uint32_t& playbackStartMicros) {
    return g_anchorClock.snapshot(blockSequence, playbackStartMicros);
}

CardputerUsbMidiStatusSnapshot snapshotCardputerUsbMidiStatus() {
    const CardputerUsbMidiTransportDiagnostics usb = g_transport.diagnostics();
    const uint32_t nowMs = millis();
    CardputerUsbMidiStatusSnapshot snapshot{};
    snapshot.registered = g_registered;
    snapshot.started = g_transport.started();
#if ARDUINO_USB_CDC_ON_BOOT
    snapshot.cdcOnBoot = true;
#endif
    // This snapshot may run on the UI core; mounted() updates dispatcher-owned counters.
    snapshot.mounted = g_transport.started() && tud_midi_mounted();
    const auto destination =
        g_midiOutDestination.appliedOr(GroovePuterMidi::kDefaultMidiOutDestination);
    snapshot.usbOutputEnabled = GroovePuterMidi::midiOutUsesUsb(destination);
    snapshot.dinOutputEnabled = GroovePuterMidi::midiOutUsesDin(destination);
    snapshot.dinOpen = g_dinDriverOpen.loadAcquire() != 0u;
#ifdef GROOVEPUTER_DX_SPLIT_BENCH
    const auto bench = g_dxBenchState.loadAcquire();
    snapshot.dxBenchActive = (bench & 1u) != 0;
    snapshot.dxCheckOutput = (bench & 2u) != 0;
#endif
    snapshot.rxPackets = usbHostRole()
        ? GroovePuterMidi::CardputerUsbHostMidi::packetCount() : usb.rxPackets;
    snapshot.externalRxOtherPortIgnored = g_externalClockInput.otherPortIgnoredCount();
    snapshot.suspended = g_transport.suspended();
    snapshot.stalled = g_endpointHealth.isFreshlyStalled(nowMs, kUsbBlockedFreshMs);
    snapshot.txAccepted = usb.txAccepted;
    snapshot.txRejected = usb.txRejected;
    snapshot.txRejectedEndpointBusy = usb.txRejectedEndpointBusy;
    snapshot.txRejectedEndpointStalled = usb.txRejectedEndpointStalled;
    snapshot.queuedSmfEvents = static_cast<uint16_t>(std::min<std::size_t>(
        g_smfQueue ? g_smfQueue->approximateSize() : 0u, UINT16_MAX));
    return snapshot;
}

void requestCardputerMidiOutDestination(uint8_t storedValue) {
    g_midiOutDestination.request(
        GroovePuterMidi::midiOutDestinationFromStored(storedValue));
}

GroovePuterMidi::ExternalNoteQueue& cardputerExternalNoteQueue() {
    return g_externalNotes;
}

uint32_t cardputerLearnSession() { return g_learnSession.load(); }

bool cardputerMidiInputIdentityCurrent(const PerformanceInputIdentity& input) {
    if (input.source == static_cast<uint8_t>(GroovePuterMidi::InputSource::Ble))
        return (input.generation & 1u) && input.generation == CardputerBle::session();
    if (input.source == static_cast<uint8_t>(GroovePuterMidi::InputSource::Usb))
        return input.generation != 0 && input.generation == g_learnSession.load();
    // UART currently supplies realtime transport only. Never read the MIDI
    // task's mutable MidiIoState from the UI task.
    return input.source == static_cast<uint8_t>(GroovePuterMidi::InputSource::Qwerty);
}

const GroovePuterMidi::LatencyHistogram& cardputerUsbRingLatency() { return g_ringLatency; }

uint32_t cardputerUsbDispatchStackFreeBytes() {
    return g_dispatchTaskHandle != nullptr
        ? static_cast<uint32_t>(uxTaskGetStackHighWaterMark(g_dispatchTaskHandle) * sizeof(StackType_t))
        : 0u;
}

void cardputerUsbClockRxText(char* out, size_t size) {
#ifdef GROOVEPUTER_USB_ACCEPT_DIAG
    // Racy reads of monotonically increasing counters; display only.
    std::snprintf(out, size, "RX pk=%lu din=%lu f8=%lu ign=%lu other=%lu fa=%lu fc=%lu",
                  static_cast<unsigned long>(g_transport.diagnostics().rxPackets),
                  static_cast<unsigned long>(g_diagnostics.uartRxBytes),
                  static_cast<unsigned long>(g_diagnostics.externalRxClock),
                  static_cast<unsigned long>(g_externalClockInput.masterIgnoredCount()),
                  static_cast<unsigned long>(g_externalClockInput.otherPortIgnoredCount()),
                  static_cast<unsigned long>(g_diagnostics.externalRxStart),
                  static_cast<unsigned long>(g_diagnostics.externalRxStop));
#else
    if (size > 0) out[0] = '\0';
#endif
}

void cardputerUsbLastRawText(char* out, size_t size) {
#ifdef GROOVEPUTER_USB_ACCEPT_DIAG
    const uint32_t count = g_lastHostRawCount;
    std::snprintf(out, size, "CTL n=%lu", static_cast<unsigned long>(count));
    for (uint32_t i = 0; i < 3 && i < count; ++i) {
        const uint8_t* p = g_lastHostRaw[(count - 1u - i) & 3u];
        char item[16];
        std::snprintf(item, sizeof(item), " %02X.%02X.%02X", p[1], p[2], p[3]);
        std::strncat(out, item, size - std::strlen(out) - 1);
    }
#else
    if (size > 0) out[0] = '\0';
#endif
}

// "CC5E n=37 0..127 l=0" for the last controller seen, "PB n=12 40..88 l=64" for pitch bend (MSB).
void cardputerUsbRampText(char* ccOut, size_t ccSize, char* pbOut, size_t pbSize) {
#ifdef GROOVEPUTER_USB_ACCEPT_DIAG
    if (g_ccStats.n == 0) std::snprintf(ccOut, ccSize, "CC -");
    else std::snprintf(ccOut, ccSize, "CC%02X n=%lu %u..%u l=%u", g_ccStats.id,
                       static_cast<unsigned long>(g_ccStats.n), g_ccStats.mn, g_ccStats.mx, g_ccStats.last);
    if (g_pbStats.n == 0) std::snprintf(pbOut, pbSize, "PB -");
    else std::snprintf(pbOut, pbSize, "PB n=%lu %u..%u l=%u", static_cast<unsigned long>(g_pbStats.n),
                       g_pbStats.mn, g_pbStats.mx, g_pbStats.last);
#else
    if (ccSize > 0) ccOut[0] = '\0';
    if (pbSize > 0) pbOut[0] = '\0';
#endif
}
