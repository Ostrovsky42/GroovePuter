#pragma once
#ifndef GROOVEPUTER_USB_MIDI_OUTPUT_H
#define GROOVEPUTER_USB_MIDI_OUTPUT_H

#include <cstddef>
#include <cstdint>

#include "src/input/musical_event_router.h"
#include "midi_note_ownership_table.h"
#include "usb_midi_transport.h"
#include "cutoff_sweep.h"
#include "pattern_route_view.h"

struct UsbMidiRouteConfig {
    // Channels are zero-based internally and displayed as 1..16 externally.
    // Keep the original five fields first so existing aggregate initializers
    // preserve their meaning. Later live-target fields extend the contract.
    uint8_t performanceSynthAChannel{7};
    uint8_t patternSynthAChannel{7};
    uint8_t patternSynthBChannel{8};
    bool performanceKeyboardEnabled{true};
    bool patternPlayerEnabled{true};
    uint8_t performanceSynthBChannel{8};
    // Kept for source compatibility with the previous single-lane Drums stage.
    // Native SEQTRAK performance drums now use fixed channels 0..6 (CH1..7).
    uint8_t performanceDrumsChannel{9};
    uint8_t performanceDxChannel{9};
};

enum class UsbMidiStatus : uint8_t {
    Off,
    Wait,
    Ready,
    Open,  // A DIN port can send but cannot verify a receiver.
};

// Translates normalized GroovePuter events into fixed logical lanes.
// Device-profile routes are frozen while begin() configures the lanes. No
// control-side profile state is re-read from the dispatcher path, so NoteOn,
// NoteOff and scoped cleanup retain one physical wire identity until restart.
class UsbMidiOutput final : public IMusicalEventSink {
public:
    static constexpr uint8_t kSeqtrakDrumLaneCount = 7;
    static constexpr uint8_t kPatternDrumVoiceCount = 8;
    static constexpr uint8_t kSeqtrakDrumNote = 60;
    static constexpr uint8_t kSeqtrakMonoPolyController = 26;
    static constexpr uint8_t kSeqtrakMonoValue = 0;
    static constexpr uint8_t kSeqtrakPolyValue = 1;
    // Pattern slide on SEQTRAK SYNTH tracks: portamento glides only in MONO,
    // and PORTAMENTO TIME 0 means off (SEQTRAK User Guide 18.3.1).
    static constexpr uint8_t kPortamentoTimeController = 5;
    static constexpr uint8_t kPortamentoSwitchController = 65;
    static constexpr uint8_t kSeqtrakSlidePortamentoTime = 24;

    explicit UsbMidiOutput(IUsbMidiTransport& transport,
                           UsbMidiRouteConfig config = {});

    bool begin();
    GroovePuterMidi::PatternRouteView patternRouteView() const;
    bool hasDxControllerRoute() const;
    void pollConnection();

    void setEnabled(bool enabled);
    bool enabled() const { return enabled_; }
    UsbMidiStatus status() const;

    int activeNote(MusicalEventSource source, MusicalEventTarget target) const;
    int activeNote(MusicalEventSource source,
                   MusicalEventTarget target,
                   uint8_t logicalChannel) const;
    int activeNote(MusicalEventTarget target) const;
    uint8_t activeGateCount(MusicalEventSource source,
                            MusicalEventTarget target,
                            uint8_t logicalChannel) const;
    uint8_t channelFor(MusicalEventSource source,
                       MusicalEventTarget target) const;
    uint8_t channelFor(MusicalEventSource source,
                       MusicalEventTarget target,
                       uint8_t logicalChannel) const;
    uint8_t wireOwnerCount(uint8_t zeroBasedChannel, uint8_t note) const;
    uint8_t smfOwnerCount(uint8_t zeroBasedChannel, uint8_t note) const;
    uint8_t synthAChannel() const {
        return channelFor(MusicalEventSource::PerformanceKeyboard,
                          MusicalEventTarget::SynthA);
    }

    void handleMusicalEvent(const MusicalEvent& event) override;
    // A new value replaces the old one and receives its own retry budget.
    static constexpr uint8_t kPitchBendRetryLimit = 3;
    void servicePitchBendRetries();
    // The synth editor targets A/B via PERFORM and DX via its Pattern lane.
    void sendSynthController(uint8_t voice, uint8_t controllerIndex, uint8_t value);
    void handleCutoffControlChange(const MusicalEvent& event);
    // D5: a NoteOff the wire refused stays owned here and used to be retried
    // only by the next event on the same lane or target. A lane's last NoteOff
    // could therefore sound until something else happened. The dispatcher calls
    // this on a bounded cadence with its monotonic clock; it never creates a
    // NoteOn and never clears ownership before the wire accepts the release.
    // Cadence: 5 ms while the wire accepts, doubling to 20 ms while it refuses.
    // A refused write costs a paced wait, so a saturated FIFO must not be
    // re-tried at full rate. 64 refusals (the tee's stall threshold) therefore
    // take at most about 1.3 s; the wire is never retried faster than this.
    static constexpr uint32_t kPendingReleaseMinIntervalUs = 5000u;
    static constexpr uint32_t kPendingReleaseMaxIntervalUs = 20000u;
    bool servicePendingReleases(uint32_t nowUs);
    // Channels on which this output currently holds a wire-sounding note.
    uint16_t wireOwnedChannelMask() const { return owners_.channelMask(); }
    // True when `value` is on the wire for this slot on this connection. A refused
    // write is not recorded, so the dispatcher's level check retries it.
    bool cutoffDelivered(uint8_t slot, uint8_t controller, uint8_t value) const {
        const int index = GroovePuterMidi::controllerIndex(controller);
        return slot < GroovePuterMidi::kCutoffVoiceCount && index >= 0 && cutoffSent_[slot][index] &&
               cutoffLast_[slot][index] == GroovePuterMidi::clampForController(index, value);
    }

    bool handleSmfNoteOn(uint8_t zeroBasedChannel,
                         uint8_t note,
                         uint8_t velocity);
    bool handleSmfNoteOff(uint8_t zeroBasedChannel,
                          uint8_t note,
                          uint8_t velocity = 0);
    bool handleSmfSongPositionPointer(uint16_t midiBeats) {
        return enabled_ && begun_ && mounted_ &&
               transport_.sendSongPositionPointer(midiBeats);
    }
    void panicLiveOutputs();
    bool releaseAllSmfNotes();
    void abandonAllSmfNotes();

private:
    struct MidiVoiceLane {
        MusicalEventSource source;
        MusicalEventTarget target;
        uint8_t logicalChannel;
        uint8_t channel;
        int16_t activeNote;
        uint8_t activeCount;
        bool enabled;
        bool pendingRelease;
    };

    enum class PerformanceReceiverMode : uint8_t {
        Unknown = 0,
        Mono,
        Poly,
    };

    static constexpr std::size_t kLaneCount = 21;
    static constexpr std::size_t kMidiChannelCount = 16;
    static constexpr std::size_t kMidiNoteCount = 128;
    static constexpr std::size_t kGeneratedTargetCount = 3;
    static constexpr std::size_t kGeneratedBitsetBytes = kMidiNoteCount / 8;

    static uint8_t clampChannel(uint8_t channel);
    static uint8_t clampDataByte(uint8_t value);
    static uint8_t patternDrumChannel(uint8_t logicalVoice);
    static int generatedTargetIndex(MusicalEventTarget target);
    static bool isSynthPerformanceSource(MusicalEventSource source);

public:
    // Host keyboard session only; see usb_midi_output.cpp. Default off (fail-closed).
    static void setMidiInputThru(bool enabled);

private:
    static bool sourceRequestsPolyReceiver(MusicalEventSource source);

    void configureLanes();
    uint8_t wireNoteFor(const MidiVoiceLane& lane, uint8_t eventNote) const;
    uint8_t generatedChannel(MusicalEventTarget target) const;
    void ensurePerformanceReceiverMode(MusicalEventTarget target,
                                       bool polyphonic);
    void applyPatternSlide(uint8_t channel, bool slide);
    void releasePatternPortamento(uint8_t channel);
    bool generatedNoteActive(int targetIndex, uint8_t note) const;
    bool generatedNotePendingRelease(int targetIndex, uint8_t note) const;
    void setGeneratedNoteActive(int targetIndex, uint8_t note, bool active);
    void setGeneratedNotePendingRelease(int targetIndex,
                                        uint8_t note,
                                        bool pending);
    int generatedActiveNote(MusicalEventTarget target) const;
    uint8_t generatedActiveCount(MusicalEventTarget target) const;
    bool retryGeneratedPendingReleases(MusicalEventTarget target);
    bool acquireGeneratedNote(MusicalEventTarget target,
                              uint8_t note,
                              uint8_t velocity);
    bool releaseGeneratedNote(MusicalEventTarget target,
                              uint8_t note,
                              uint8_t velocity = 0);
    bool releaseGeneratedTarget(MusicalEventTarget target);
    MidiVoiceLane* laneFor(MusicalEventSource source,
                           MusicalEventTarget target,
                           uint8_t logicalChannel = 0);
    const MidiVoiceLane* laneFor(MusicalEventSource source,
                                 MusicalEventTarget target,
                                 uint8_t logicalChannel = 0) const;
    bool accepts(const MidiVoiceLane* lane) const;
    bool acquireActiveNote(MidiVoiceLane& lane,
                           uint8_t note,
                           uint8_t velocity);
    bool replaceActiveNote(MidiVoiceLane& lane,
                           uint8_t note,
                           uint8_t velocity);
    bool releaseActiveNote(MidiVoiceLane& lane, uint8_t velocity = 0);
    bool acquirePercussiveNote(MidiVoiceLane& lane,
                               uint8_t note,
                               uint8_t velocity);
    bool releasePercussiveNote(MidiVoiceLane& lane,
                               uint8_t velocity = 0);
    bool releasePercussiveLane(MidiVoiceLane& lane,
                               uint8_t velocity = 0);
    void releaseTargetAllNotes(MusicalEventSource source,
                               MusicalEventTarget target);
    void releaseAllActiveNotes();
    // Melody chords: Pattern notes flagged kMusicalEventChord, held per note
    // on the Pattern lane's channel instead of the one-note lane.
    static constexpr int kChordLanes = 3;
    static int patternChordIndex(MusicalEventTarget target);
    bool patternChordNoteActive(int index, uint8_t note) const;
    void setPatternChordNote(uint8_t (&set)[kChordLanes][kGeneratedBitsetBytes],
                             int index, uint8_t note, bool value);
    void ensurePatternChordPoly(uint8_t channel);
    bool acquirePatternChordNote(MidiVoiceLane& lane, int index,
                                 uint8_t note, uint8_t velocity);
    bool releasePatternChordNote(MidiVoiceLane& lane, int index,
                                 uint8_t note, uint8_t velocity = 0);
    bool releasePatternChordNotes(MidiVoiceLane& lane, int index);
    bool sendNoteOnAfterCleanup(uint8_t channel, uint8_t note, uint8_t velocity,
                                bool melodicPattern = false);
    void requestChannelPanic(uint8_t channel);
    bool releasePendingChannelPanics();
    void clearActiveState();
    void clearCutoffKnowledge();
    // CALL/RESPONSE answer lane (kMusicalEventWireChannel): one note at a time
    // on the wire channel the event names, owned through owners_ like the other
    // lanes, so it shares a channel/note with PERFORM or Pattern safely.
    void handleAnswerLaneEvent(const MusicalEvent& event);
    bool releaseAnswerLane();
    void handleLoopLaneEvent(const MusicalEvent& event);
    bool releaseLoopNote(uint8_t channel, uint8_t note, uint8_t velocity = 0);
    bool releaseLoopNotes(bool pendingOnly = false);
    // One pass over every pending release; false at the first refusal.
    bool retryPendingReleasesOnce();

    IUsbMidiTransport& transport_;
    UsbMidiRouteConfig config_;
    MidiVoiceLane lanes_[kLaneCount];
    // Kept out of lanes_ so laneFor() never resolves a (source, target) to it.
    // Set up in configureLanes(); its channel follows the event at NoteOn.
    MidiVoiceLane answerLane_;
    struct LoopNote { uint8_t channel; uint8_t note; uint8_t count; bool pending; };
    LoopNote loopNotes_[64]{};
    uint8_t generatedActive_[kGeneratedTargetCount][kGeneratedBitsetBytes];
    uint8_t generatedPendingRelease_[kGeneratedTargetCount][kGeneratedBitsetBytes];
    PerformanceReceiverMode performanceReceiverMode_[kGeneratedTargetCount];
    // Sparse ownership: only cells with a live owner are stored. The dense
    // 16x128 pair cost 4096 B per endpoint, which a second endpoint cannot
    // afford within the Cardputer DRAM headroom.
    GroovePuterMidi::MidiEndpointOwnershipTable owners_;
    uint8_t patternDrumNotes_[kPatternDrumVoiceCount];
    uint8_t performanceDrumNotes_[kSeqtrakDrumLaneCount];
    uint16_t pendingChannelPanics_;
    // A disconnected receiver can still sound notes we no longer own.
    uint16_t reconnectChannels_ = 0;
    // Per wire channel: MONO + portamento time sent for Pattern slide, and
    // whether PORTAMENTO SWITCH is currently on.
    uint16_t patternSlideReady_;
    // Channels whose receiver GroovePuter has put into POLY on this connection.
    uint16_t patternPolyKnown_ = 0;
    uint16_t patternPortamentoOn_;
    // Melody chord notes of Synth A / Synth B / DX, and the ones whose NoteOff did
    // not reach the wire yet (retried before the next event on that lane).
    uint8_t patternChordActive_[kChordLanes][kGeneratedBitsetBytes]{};
    uint8_t patternChordPending_[kChordLanes][kGeneratedBitsetBytes]{};
    uint16_t pendingPitchBendMask_{0};
    // Earliest monotonic time of the next servicePendingReleases() attempt.
    uint32_t nextPendingReleaseUs_{0};
    uint32_t pendingReleaseIntervalUs_{kPendingReleaseMinIntervalUs};
    // Last synth CC values sent on this connection; cleared on (re)connect.
    bool cutoffSent_[GroovePuterMidi::kCutoffVoiceCount][GroovePuterMidi::kControllerCount]{};
    uint8_t cutoffLast_[GroovePuterMidi::kCutoffVoiceCount][GroovePuterMidi::kControllerCount]{};
    uint16_t pendingPitchBends_[16]{};
    uint8_t pitchBendRetriesLeft_[16]{};
    bool patternStartupRoutesBound_;
    bool performanceStartupRoutesComplete_;
    bool seqtrakReceiverModeControl_;
    bool vendorControls_{false};   // Yamaha-only synth CCs (EQ): SEQTRAK profile only
    uint32_t transportControllerStateEpoch_{0};
    bool enabled_;
    bool begun_;
    bool mounted_;
};

#endif  // GROOVEPUTER_USB_MIDI_OUTPUT_H
