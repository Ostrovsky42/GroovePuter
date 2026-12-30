#include "usb_midi_output.h"

#include <atomic>

#include "effect_layers.h"
#include "midi_pattern_startup_routes.h"
#include "../input/external_drum_lane.h"
#include "../output/output_ownership.h"

UsbMidiOutput::UsbMidiOutput(IUsbMidiTransport& transport,
                             UsbMidiRouteConfig config)
    : transport_(transport),
      config_(config),
      pendingChannelPanics_(0),
      patternSlideReady_(0),
      patternPortamentoOn_(0),
      patternStartupRoutesBound_(false),
      performanceStartupRoutesComplete_(false),
      seqtrakReceiverModeControl_(true),
      enabled_(true),
      begun_(false),
      mounted_(false) {
    // Keep the global constructor deliberately trivial. On Cardputer-Adv the
    // USB MIDI service is a static object, and Launcher hands control to the app
    // before Arduino setup(). Expanded state is initialized in begin().
}

namespace {
// Raw MidiInput stays fail-closed unless the product says the input is an external keyboard
// session (Host role): there is no computer on the other end to echo notes back to. In the
// Device role the same events would loop to the DAW, so the default is off.
std::atomic<bool> g_midiInputThru{false};
}  // namespace

void UsbMidiOutput::setMidiInputThru(bool enabled) {
    g_midiInputThru.store(enabled, std::memory_order_relaxed);
}

bool UsbMidiOutput::isSynthPerformanceSource(MusicalEventSource source) {
    return source == MusicalEventSource::PerformanceKeyboard ||
           source == MusicalEventSource::PerformanceKeyboardPoly ||
           source == MusicalEventSource::Arpeggiator ||
           (source == MusicalEventSource::MidiInput &&
            g_midiInputThru.load(std::memory_order_relaxed));
}

bool UsbMidiOutput::sourceRequestsPolyReceiver(MusicalEventSource source) {
    return source == MusicalEventSource::PerformanceKeyboardPoly ||
           source == MusicalEventSource::Arpeggiator;
}

uint8_t UsbMidiOutput::patternDrumChannel(uint8_t logicalVoice) {
    static constexpr uint8_t kChannels[kPatternDrumVoiceCount] = {
        0, 1, 3, 4, 5, 6, 5, 2,
    };
    return logicalVoice < kPatternDrumVoiceCount
        ? kChannels[logicalVoice]
        : 0;
}

void UsbMidiOutput::configureLanes() {
    GroovePuterMidi::MidiPatternStartupRoutes startup{};
    patternStartupRoutesBound_ =
        GroovePuterMidi::midiPatternStartupRouteRuntime().snapshot(startup);
    performanceStartupRoutesComplete_ =
        patternStartupRoutesBound_ && startup.performanceRoutesComplete;
    seqtrakReceiverModeControl_ = !patternStartupRoutesBound_ ||
        startup.receiverModeControl ==
            GroovePuterMidi::MidiReceiverModeControl::SeqtrakCc26;
    vendorControls_ = patternStartupRoutesBound_ && startup.vendorSpecificControls;

    for (uint8_t voice = 0; voice < kPatternDrumVoiceCount; ++voice) {
        patternDrumNotes_[voice] = kSeqtrakDrumNote;
    }
    for (uint8_t lane = 0; lane < kSeqtrakDrumLaneCount; ++lane) {
        performanceDrumNotes_[lane] = kSeqtrakDrumNote;
    }

    if (performanceStartupRoutesComplete_) {
        config_.performanceSynthAChannel =
            clampChannel(startup.performanceSynthA.channel);
        config_.performanceSynthBChannel =
            clampChannel(startup.performanceSynthB.channel);
        config_.performanceDxChannel =
            clampChannel(startup.performanceDx.channel);
        config_.performanceKeyboardEnabled = startup.performanceSynthA.enabled;
    }

    std::size_t lane = 0;
    lanes_[lane++] = MidiVoiceLane{
        MusicalEventSource::PerformanceKeyboard,
        MusicalEventTarget::SynthA,
        0,
        clampChannel(config_.performanceSynthAChannel),
        -1,
        0,
        config_.performanceKeyboardEnabled &&
            (!performanceStartupRoutesComplete_ ||
             startup.performanceSynthA.enabled),
        false,
    };
    lanes_[lane++] = MidiVoiceLane{
        MusicalEventSource::PerformanceKeyboard,
        MusicalEventTarget::SynthB,
        0,
        clampChannel(config_.performanceSynthBChannel),
        -1,
        0,
        config_.performanceKeyboardEnabled &&
            (!performanceStartupRoutesComplete_ ||
             startup.performanceSynthB.enabled),
        false,
    };
    lanes_[lane++] = MidiVoiceLane{
        MusicalEventSource::PerformanceKeyboard,
        MusicalEventTarget::Dx,
        0,
        clampChannel(config_.performanceDxChannel),
        -1,
        0,
        config_.performanceKeyboardEnabled &&
            (!performanceStartupRoutesComplete_ ||
             startup.performanceDx.enabled),
        false,
    };
    for (uint8_t drumChannel = 0;
         drumChannel < kSeqtrakDrumLaneCount;
         ++drumChannel) {
        const GroovePuterMidi::DrumMidiRoute& route =
            startup.performanceDrums[drumChannel];
        const uint8_t channel = performanceStartupRoutesComplete_
            ? clampChannel(route.channel)
            : drumChannel;
        performanceDrumNotes_[drumChannel] = performanceStartupRoutesComplete_
            ? clampDataByte(route.note)
            : kSeqtrakDrumNote;
        lanes_[lane++] = MidiVoiceLane{
            MusicalEventSource::PerformanceKeyboard,
            MusicalEventTarget::Drums,
            drumChannel,
            channel,
            -1,
            0,
            config_.performanceKeyboardEnabled &&
                (!performanceStartupRoutesComplete_ || route.enabled),
            false,
        };
    }
    lanes_[lane++] = MidiVoiceLane{
        MusicalEventSource::PatternPlayer,
        MusicalEventTarget::SynthA,
        0,
        clampChannel(patternStartupRoutesBound_
                         ? startup.synthAChannel
                         : config_.patternSynthAChannel),
        -1,
        0,
        config_.patternPlayerEnabled &&
            (!patternStartupRoutesBound_ || startup.synthAEnabled),
        false,
    };
    lanes_[lane++] = MidiVoiceLane{
        MusicalEventSource::PatternPlayer,
        MusicalEventTarget::SynthB,
        0,
        clampChannel(patternStartupRoutesBound_
                         ? startup.synthBChannel
                         : config_.patternSynthBChannel),
        -1,
        0,
        config_.patternPlayerEnabled &&
            (!patternStartupRoutesBound_ || startup.synthBEnabled),
        false,
    };
    for (uint8_t voice = 0; voice < kPatternDrumVoiceCount; ++voice) {
        const GroovePuterMidi::DrumMidiRoute& route = startup.drums[voice];
        const uint8_t channel = patternStartupRoutesBound_
            ? clampChannel(route.channel)
            : patternDrumChannel(voice);
        patternDrumNotes_[voice] = patternStartupRoutesBound_
            ? clampDataByte(route.note)
            : kSeqtrakDrumNote;
        lanes_[lane++] = MidiVoiceLane{
            MusicalEventSource::PatternPlayer,
            MusicalEventTarget::Drums,
            voice,
            channel,
            -1,
            0,
            config_.patternPlayerEnabled &&
                (!patternStartupRoutesBound_ || route.enabled),
            false,
        };
    }
    lanes_[lane++] = MidiVoiceLane{
        MusicalEventSource::PatternPlayer,
        MusicalEventTarget::Dx,
        0,
        clampChannel(startup.patternDx.channel),
        -1,
        0,
        config_.patternPlayerEnabled && patternStartupRoutesBound_ &&
            startup.patternDx.enabled,
        false,
    };
    answerLane_ = MidiVoiceLane{
        MusicalEventSource::Arpeggiator,
        MusicalEventTarget::Dx,
        0,
        clampChannel(config_.performanceDxChannel),
        -1,
        0,
        config_.performanceKeyboardEnabled,
        false,
    };
}

uint8_t UsbMidiOutput::clampChannel(uint8_t channel) {
    return channel > 15 ? 15 : channel;
}

uint8_t UsbMidiOutput::clampDataByte(uint8_t value) {
    return value > 127 ? 127 : value;
}

uint8_t UsbMidiOutput::wireNoteFor(const MidiVoiceLane& lane,
                                   uint8_t eventNote) const {
    if (performanceStartupRoutesComplete_ &&
        lane.source == MusicalEventSource::PerformanceKeyboard &&
        lane.target == MusicalEventTarget::Drums &&
        lane.logicalChannel < kSeqtrakDrumLaneCount) {
        return performanceDrumNotes_[lane.logicalChannel];
    }
    if (patternStartupRoutesBound_ &&
        lane.source == MusicalEventSource::PatternPlayer &&
        lane.target == MusicalEventTarget::Drums &&
        lane.logicalChannel < kPatternDrumVoiceCount) {
        return patternDrumNotes_[lane.logicalChannel];
    }
    return clampDataByte(eventNote);
}

int UsbMidiOutput::generatedTargetIndex(MusicalEventTarget target) {
    switch (target) {
        case MusicalEventTarget::SynthA: return 0;
        case MusicalEventTarget::SynthB: return 1;
        case MusicalEventTarget::Dx: return 2;
        case MusicalEventTarget::Drums: break;
    }
    return -1;
}

uint8_t UsbMidiOutput::generatedChannel(MusicalEventTarget target) const {
    switch (target) {
        case MusicalEventTarget::SynthA:
            return clampChannel(config_.performanceSynthAChannel);
        case MusicalEventTarget::SynthB:
            return clampChannel(config_.performanceSynthBChannel);
        case MusicalEventTarget::Dx:
            return clampChannel(config_.performanceDxChannel);
        case MusicalEventTarget::Drums:
            break;
    }
    return 0;
}

void UsbMidiOutput::ensurePerformanceReceiverMode(
    MusicalEventTarget target,
    bool polyphonic) {
    const int targetIndex = generatedTargetIndex(target);
    if (targetIndex < 0 || !enabled_ || !begun_ || !mounted_ ||
        !config_.performanceKeyboardEnabled) {
        return;
    }

    const PerformanceReceiverMode desired = polyphonic
        ? PerformanceReceiverMode::Poly
        : PerformanceReceiverMode::Mono;
    if (performanceReceiverMode_[targetIndex] == desired) return;

    // Only a profile that explicitly advertises SEQTRAK CC26 may emit this
    // vendor parameter. GM, Generic and Custom must never inherit it merely
    // because the historical USB output was SEQTRAK-first.
    if (!seqtrakReceiverModeControl_) {
        performanceReceiverMode_[targetIndex] = desired;
        return;
    }

    const uint8_t channel = generatedChannel(target);
    if (transport_.sendControlChange(
            channel,
            kSeqtrakMonoPolyController,
            polyphonic ? kSeqtrakPolyValue : kSeqtrakMonoValue)) {
        transport_.flush();
    }
    performanceReceiverMode_[targetIndex] = desired;
    // The receiver mode on this channel is no longer the one Pattern slide
    // established; send MONO again before the next Pattern slide.
    patternSlideReady_ &= static_cast<uint16_t>(~(1u << channel));
    if (polyphonic) {
        patternPolyKnown_ |= static_cast<uint16_t>(1u << channel);
    } else {
        patternPolyKnown_ &= static_cast<uint16_t>(~(1u << channel));
    }
}

void UsbMidiOutput::applyPatternSlide(uint8_t channel, bool slide) {
    // CC26 is a SEQTRAK vendor parameter; only a profile that advertises it may
    // switch the receiver. Nothing is sent for a Pattern that never slides.
    if (!seqtrakReceiverModeControl_ || !mounted_) return;
    const uint16_t bit = static_cast<uint16_t>(1u << clampChannel(channel));

    if (slide && (patternSlideReady_ & bit) == 0) {
        if (!transport_.sendControlChange(
                channel, kSeqtrakMonoPolyController, kSeqtrakMonoValue) ||
            !transport_.sendControlChange(
                channel, kPortamentoTimeController,
                kSeqtrakSlidePortamentoTime)) {
            return;  // retry on the next slide note
        }
        patternSlideReady_ |= bit;
        patternPolyKnown_ &= static_cast<uint16_t>(~bit);
        for (MusicalEventTarget target :
             {MusicalEventTarget::SynthA, MusicalEventTarget::SynthB,
              MusicalEventTarget::Dx}) {
            const int index = generatedTargetIndex(target);
            if (index >= 0 && generatedChannel(target) == channel) {
                performanceReceiverMode_[index] = PerformanceReceiverMode::Mono;
            }
        }
    }

    const bool on = (patternPortamentoOn_ & bit) != 0;
    if (slide == on) return;
    if (!transport_.sendControlChange(
            channel, kPortamentoSwitchController, slide ? 1u : 0u)) {
        return;
    }
    if (slide) {
        patternPortamentoOn_ |= bit;
    } else {
        patternPortamentoOn_ &= static_cast<uint16_t>(~bit);
    }
    transport_.flush();
}

void UsbMidiOutput::releasePatternPortamento(uint8_t channel) {
    // Stop/cleanup must not leave SEQTRAK gliding for the user's own playing.
    applyPatternSlide(channel, false);
}

bool UsbMidiOutput::generatedNoteActive(int targetIndex, uint8_t note) const {
    if (targetIndex < 0 ||
        targetIndex >= static_cast<int>(kGeneratedTargetCount)) {
        return false;
    }
    note = clampDataByte(note);
    const std::size_t byteIndex = static_cast<std::size_t>(note >> 3u);
    const uint8_t mask = static_cast<uint8_t>(1u << (note & 7u));
    return (generatedActive_[targetIndex][byteIndex] & mask) != 0u;
}

bool UsbMidiOutput::generatedNotePendingRelease(int targetIndex,
                                                uint8_t note) const {
    if (targetIndex < 0 ||
        targetIndex >= static_cast<int>(kGeneratedTargetCount)) {
        return false;
    }
    note = clampDataByte(note);
    const std::size_t byteIndex = static_cast<std::size_t>(note >> 3u);
    const uint8_t mask = static_cast<uint8_t>(1u << (note & 7u));
    return (generatedPendingRelease_[targetIndex][byteIndex] & mask) != 0u;
}

void UsbMidiOutput::setGeneratedNoteActive(int targetIndex,
                                           uint8_t note,
                                           bool active) {
    if (targetIndex < 0 ||
        targetIndex >= static_cast<int>(kGeneratedTargetCount)) {
        return;
    }
    note = clampDataByte(note);
    const std::size_t byteIndex = static_cast<std::size_t>(note >> 3u);
    const uint8_t mask = static_cast<uint8_t>(1u << (note & 7u));
    if (active) generatedActive_[targetIndex][byteIndex] |= mask;
    else generatedActive_[targetIndex][byteIndex] &= static_cast<uint8_t>(~mask);
}

void UsbMidiOutput::setGeneratedNotePendingRelease(int targetIndex,
                                                   uint8_t note,
                                                   bool pending) {
    if (targetIndex < 0 ||
        targetIndex >= static_cast<int>(kGeneratedTargetCount)) {
        return;
    }
    note = clampDataByte(note);
    const std::size_t byteIndex = static_cast<std::size_t>(note >> 3u);
    const uint8_t mask = static_cast<uint8_t>(1u << (note & 7u));
    if (pending) generatedPendingRelease_[targetIndex][byteIndex] |= mask;
    else generatedPendingRelease_[targetIndex][byteIndex] &= static_cast<uint8_t>(~mask);
}

int UsbMidiOutput::generatedActiveNote(MusicalEventTarget target) const {
    const int targetIndex = generatedTargetIndex(target);
    if (targetIndex < 0) return -1;
    for (std::size_t note = 0; note < kMidiNoteCount; ++note) {
        if (generatedNoteActive(targetIndex, static_cast<uint8_t>(note))) {
            return static_cast<int>(note);
        }
    }
    return -1;
}

uint8_t UsbMidiOutput::generatedActiveCount(MusicalEventTarget target) const {
    const int targetIndex = generatedTargetIndex(target);
    if (targetIndex < 0) return 0;
    uint8_t count = 0;
    for (std::size_t note = 0; note < kMidiNoteCount; ++note) {
        if (generatedNoteActive(targetIndex, static_cast<uint8_t>(note)) &&
            count < 255u) {
            ++count;
        }
    }
    return count;
}

GroovePuterMidi::PatternRouteView UsbMidiOutput::patternRouteView() const {
    GroovePuterMidi::PatternRouteView view;
    if (!begun_) return view;
    auto channel = [this](MusicalEventTarget target, uint8_t voice = 0) -> int8_t {
        const auto* lane = laneFor(MusicalEventSource::PatternPlayer, target, voice);
        return lane && lane->enabled ? static_cast<int8_t>(lane->channel) : -1;
    };
    view.channel[0] = channel(MusicalEventTarget::SynthA);
    view.channel[1] = channel(MusicalEventTarget::SynthB);
    view.dxChannel = channel(MusicalEventTarget::Dx);
    static_assert(kPatternDrumVoiceCount + 2 == sizeof view.channel);
    for (uint8_t i = 0; i < kPatternDrumVoiceCount; ++i)
        view.channel[i + 2] = channel(MusicalEventTarget::Drums, i);
    return view;
}

bool UsbMidiOutput::hasDxControllerRoute() const {
    // A temporary disconnect must not discard a pending return to the base.
    if (!begun_ || !enabled_) return false;
    const auto* lane = laneFor(MusicalEventSource::PatternPlayer, MusicalEventTarget::Dx, 0);
    return lane && lane->enabled;
}

bool UsbMidiOutput::begin() {
    reconnectChannels_ = 0;
    configureLanes();
    pendingChannelPanics_ = 0;
    clearActiveState();
    begun_ = transport_.begin();
    transportControllerStateEpoch_ = transport_.controllerStateEpoch();
    mounted_ = false;
    return begun_;
}

void UsbMidiOutput::pollConnection() {
    const bool nextMounted = begun_ && transport_.mounted();
    const uint32_t nextControllerEpoch = begun_
        ? transport_.controllerStateEpoch()
        : transportControllerStateEpoch_;
    if (nextControllerEpoch != transportControllerStateEpoch_) {
        transportControllerStateEpoch_ = nextControllerEpoch;
        // A tee can lose and recover its primary receiver while a secondary
        // endpoint keeps the aggregate mounted state true. Invalidate only
        // controller delivery knowledge here; the tee owns endpoint note
        // cleanup debt and UsbMidiOutput retains unrelated note ownership.
        clearCutoffKnowledge();
        pendingPitchBendMask_ = 0;
    }
    if (nextMounted == mounted_) {
        if (mounted_ && answerLane_.pendingRelease) releaseAnswerLane();
        return;
    }

    if (mounted_ && !nextMounted) {
        // The endpoint may keep sounding notes after our local ownership is
        // discarded. Remember every sounding channel so reconnect can send a
        // bounded panic cleanup before any still-pending SMF cleanup is lost.
        reconnectChannels_ |= owners_.channelMask();
        pendingChannelPanics_ |= reconnectChannels_;
        abandonAllSmfNotes();
    }
    clearActiveState();
    mounted_ = nextMounted;
    if (mounted_) releasePendingChannelPanics();
}

void UsbMidiOutput::setEnabled(bool enabled) {
    if (enabled_ == enabled) return;
    if (!enabled) {
        pollConnection();
        releaseAllActiveNotes();
        releaseAllSmfNotes();
    }
    enabled_ = enabled;
}

UsbMidiStatus UsbMidiOutput::status() const {
    if (!enabled_ || !begun_) return UsbMidiStatus::Off;
    if (!mounted_) return UsbMidiStatus::Wait;
    return transport_.linkKind() == MidiTransportLink::Unverifiable
        ? UsbMidiStatus::Open : UsbMidiStatus::Ready;
}

UsbMidiOutput::MidiVoiceLane* UsbMidiOutput::laneFor(
    MusicalEventSource source,
    MusicalEventTarget target,
    uint8_t logicalChannel) {
    for (std::size_t i = 0; i < kLaneCount; ++i) {
        if (lanes_[i].source != source || lanes_[i].target != target) continue;
        if (target == MusicalEventTarget::Drums &&
            lanes_[i].logicalChannel != logicalChannel) {
            continue;
        }
        return &lanes_[i];
    }
    return nullptr;
}

const UsbMidiOutput::MidiVoiceLane* UsbMidiOutput::laneFor(
    MusicalEventSource source,
    MusicalEventTarget target,
    uint8_t logicalChannel) const {
    for (std::size_t i = 0; i < kLaneCount; ++i) {
        if (lanes_[i].source != source || lanes_[i].target != target) continue;
        if (target == MusicalEventTarget::Drums &&
            lanes_[i].logicalChannel != logicalChannel) {
            continue;
        }
        return &lanes_[i];
    }
    return nullptr;
}

int UsbMidiOutput::activeNote(MusicalEventSource source,
                              MusicalEventTarget target) const {
    if (!begun_) return -1;
    if (target == MusicalEventTarget::Drums) {
        const uint8_t count = source == MusicalEventSource::PatternPlayer
            ? kPatternDrumVoiceCount
            : kSeqtrakDrumLaneCount;
        for (uint8_t channel = 0; channel < count; ++channel) {
            const int note = activeNote(source, target, channel);
            if (note >= 0) return note;
        }
        return -1;
    }
    return activeNote(source, target, 0);
}

int UsbMidiOutput::activeNote(MusicalEventSource source,
                              MusicalEventTarget target,
                              uint8_t logicalChannel) const {
    if (!begun_) return -1;
    if (target != MusicalEventTarget::Drums &&
        isSynthPerformanceSource(source)) {
        if (logicalChannel != 0) return -1;
        return generatedActiveNote(target);
    }
    const MidiVoiceLane* lane = laneFor(source, target, logicalChannel);
    return lane ? lane->activeNote : -1;
}

int UsbMidiOutput::activeNote(MusicalEventTarget target) const {
    if (!begun_) return -1;
    const int live = activeNote(MusicalEventSource::PerformanceKeyboard, target);
    if (live >= 0) return live;
    const int generated = activeNote(MusicalEventSource::Arpeggiator, target);
    if (generated >= 0) return generated;
    return activeNote(MusicalEventSource::PatternPlayer, target);
}

uint8_t UsbMidiOutput::activeGateCount(MusicalEventSource source,
                                       MusicalEventTarget target,
                                       uint8_t logicalChannel) const {
    if (!begun_) return 0;
    if (target != MusicalEventTarget::Drums &&
        isSynthPerformanceSource(source)) {
        if (logicalChannel != 0) return 0;
        return generatedActiveCount(target);
    }
    const MidiVoiceLane* lane = laneFor(source, target, logicalChannel);
    return lane ? lane->activeCount : 0;
}

uint8_t UsbMidiOutput::channelFor(MusicalEventSource source,
                                  MusicalEventTarget target) const {
    return channelFor(source, target, 0);
}

uint8_t UsbMidiOutput::channelFor(MusicalEventSource source,
                                  MusicalEventTarget target,
                                  uint8_t logicalChannel) const {
    if (!begun_) return 0;
    if (target != MusicalEventTarget::Drums &&
        isSynthPerformanceSource(source)) {
        if (logicalChannel != 0) return 0;
        return generatedChannel(target);
    }
    const MidiVoiceLane* lane = laneFor(source, target, logicalChannel);
    return lane ? lane->channel : 0;
}

uint8_t UsbMidiOutput::wireOwnerCount(uint8_t zeroBasedChannel,
                                      uint8_t note) const {
    if (!begun_) return 0;
    return owners_.wireOwnerCount(clampChannel(zeroBasedChannel),
                                  clampDataByte(note));
}

uint8_t UsbMidiOutput::smfOwnerCount(uint8_t zeroBasedChannel,
                                     uint8_t note) const {
    if (!begun_) return 0;
    return owners_.smfOwnerCount(clampChannel(zeroBasedChannel),
                                 clampDataByte(note));
}

bool UsbMidiOutput::accepts(const MidiVoiceLane* lane) const {
    return enabled_ && begun_ && mounted_ && lane && lane->enabled;
}

bool UsbMidiOutput::acquireActiveNote(MidiVoiceLane& lane,
                                      uint8_t note,
                                      uint8_t velocity) {
    note = clampDataByte(note);
    velocity = clampDataByte(velocity);
    if (velocity < 1) velocity = 1;

    // A full ownership table means this NoteOn cannot be tracked. NoteOn has
    // no cleanup obligation, so refusing it leaves nothing on the wire.
    auto* cell = owners_.open(lane.channel, note);
    if (cell == nullptr) return false;
    if (cell->wire == 0) {
        if (!sendNoteOnAfterCleanup(lane.channel, note, velocity,
                                    lane.source == MusicalEventSource::PatternPlayer)) {
            owners_.prune();
            return false;
        }
        transport_.flush();
    }

    if (cell->wire < 255) ++cell->wire;
    lane.activeNote = static_cast<int16_t>(note);
    lane.activeCount = 1;
    lane.pendingRelease = false;
    return true;
}

bool UsbMidiOutput::releaseActiveNote(MidiVoiceLane& lane, uint8_t velocity) {
    if (lane.activeNote < 0) {
        lane.activeCount = 0;
        lane.pendingRelease = false;
        return true;
    }

    const uint8_t note = clampDataByte(static_cast<uint8_t>(lane.activeNote));
    // Release never inserts: a missing cell means no owner, which is exactly
    // the owners == 0 case below.
    auto* cell = owners_.peek(lane.channel, note);
    const uint8_t owners = cell ? cell->wire : 0;
    if (owners > 1) {
        --cell->wire;
        lane.activeNote = -1;
        lane.activeCount = 0;
        lane.pendingRelease = false;
        return true;
    }
    if (owners == 0) {
        lane.activeNote = -1;
        lane.activeCount = 0;
        lane.pendingRelease = false;
        return true;
    }

    velocity = clampDataByte(velocity);
    if (!mounted_ || !transport_.sendNoteOff(lane.channel, note, velocity)) {
        lane.pendingRelease = true;
        return false;
    }

    if (cell != nullptr) cell->wire = 0;
    owners_.prune();
    lane.activeNote = -1;
    lane.activeCount = 0;
    lane.pendingRelease = false;
    transport_.flush();
    return true;
}

bool UsbMidiOutput::replaceActiveNote(MidiVoiceLane& lane,
                                      uint8_t note,
                                      uint8_t velocity) {
    if (lane.pendingRelease && !releaseActiveNote(lane)) return false;
    if (lane.activeNote >= 0 && !releaseActiveNote(lane)) return false;
    return acquireActiveNote(lane, note, velocity);
}

bool UsbMidiOutput::acquirePercussiveNote(MidiVoiceLane& lane,
                                          uint8_t note,
                                          uint8_t velocity) {
    note = clampDataByte(note);
    velocity = clampDataByte(velocity);
    if (velocity < 1) velocity = 1;

    if (lane.pendingRelease && !releasePercussiveLane(lane)) return false;
    if (lane.activeNote >= 0 && lane.activeNote != static_cast<int16_t>(note) &&
        !releasePercussiveLane(lane)) {
        return false;
    }

    auto* cell = owners_.open(lane.channel, note);
    if (cell == nullptr) return false;
    if (lane.activeCount == 255 || cell->wire == 255) {
        owners_.prune();
        return false;
    }
    if (!sendNoteOnAfterCleanup(lane.channel, note, velocity)) {
        owners_.prune();
        return false;
    }
    transport_.flush();

    ++lane.activeCount;
    ++cell->wire;
    lane.activeNote = static_cast<int16_t>(note);
    lane.pendingRelease = false;
    return true;
}

bool UsbMidiOutput::releasePercussiveNote(MidiVoiceLane& lane,
                                          uint8_t velocity) {
    if (lane.activeNote < 0 || lane.activeCount == 0) {
        lane.activeNote = -1;
        lane.activeCount = 0;
        lane.pendingRelease = false;
        return true;
    }

    const uint8_t note = clampDataByte(static_cast<uint8_t>(lane.activeNote));
    auto* cell = owners_.peek(lane.channel, note);
    const uint8_t owners = cell ? cell->wire : 0;
    if (owners == 0) {
        lane.activeNote = -1;
        lane.activeCount = 0;
        lane.pendingRelease = false;
        return true;
    }

    if (owners > 1) {
        --cell->wire;
        --lane.activeCount;
        if (lane.activeCount == 0) lane.activeNote = -1;
        lane.pendingRelease = false;
        return true;
    }

    velocity = clampDataByte(velocity);
    if (!mounted_ || !transport_.sendNoteOff(lane.channel, note, velocity)) {
        lane.pendingRelease = true;
        return false;
    }

    cell->wire = 0;
    owners_.prune();
    lane.activeCount = 0;
    lane.activeNote = -1;
    lane.pendingRelease = false;
    transport_.flush();
    return true;
}

bool UsbMidiOutput::releasePercussiveLane(MidiVoiceLane& lane,
                                          uint8_t velocity) {
    if (lane.activeNote < 0 || lane.activeCount == 0) {
        lane.activeNote = -1;
        lane.activeCount = 0;
        lane.pendingRelease = false;
        return true;
    }

    const uint8_t note = clampDataByte(static_cast<uint8_t>(lane.activeNote));
    auto* cell = owners_.peek(lane.channel, note);
    const uint8_t owners = cell ? cell->wire : 0;
    const uint8_t laneOwners = lane.activeCount;
    const uint8_t otherOwners = owners > laneOwners
        ? static_cast<uint8_t>(owners - laneOwners)
        : 0;

    if (otherOwners > 0) {
        cell->wire = otherOwners;
        lane.activeNote = -1;
        lane.activeCount = 0;
        lane.pendingRelease = false;
        return true;
    }

    velocity = clampDataByte(velocity);
    if (owners > 0 &&
        (!mounted_ || !transport_.sendNoteOff(lane.channel, note, velocity))) {
        lane.pendingRelease = true;
        return false;
    }
    if (owners > 0) transport_.flush();

    if (cell != nullptr) cell->wire = 0;
    owners_.prune();
    lane.activeNote = -1;
    lane.activeCount = 0;
    lane.pendingRelease = false;
    return true;
}

bool UsbMidiOutput::retryGeneratedPendingReleases(
    MusicalEventTarget target) {
    const int targetIndex = generatedTargetIndex(target);
    if (targetIndex < 0) return false;
    bool allReleased = true;
    for (std::size_t note = 0; note < kMidiNoteCount; ++note) {
        const uint8_t midiNote = static_cast<uint8_t>(note);
        if (!generatedNotePendingRelease(targetIndex, midiNote)) continue;
        if (!releaseGeneratedNote(target, midiNote)) allReleased = false;
    }
    return allReleased;
}

bool UsbMidiOutput::acquireGeneratedNote(MusicalEventTarget target,
                                         uint8_t note,
                                         uint8_t velocity) {
    const int targetIndex = generatedTargetIndex(target);
    if (!enabled_ || !begun_ || !mounted_ ||
        !config_.performanceKeyboardEnabled || targetIndex < 0) {
        return false;
    }

    note = clampDataByte(note);
    velocity = clampDataByte(velocity);
    if (velocity < 1) velocity = 1;
    const uint8_t channel = generatedChannel(target);

    if (generatedNoteActive(targetIndex, note)) {
        // A ratchet cannot send a wire NoteOff through another owner's gate.
        if (owners_.wireOwnerCount(channel, note) > 1u) return true;
        // Generated tools may intentionally retrigger the same tone (ratchet).
        // Direct physical keys normally have unique pitches; the shared bounded
        // domain preserves existing no-allocation ownership behavior.
        if (!transport_.sendNoteOff(channel, note, 0)) {
            setGeneratedNotePendingRelease(targetIndex, note, true);
            return false;
        }
        if (!sendNoteOnAfterCleanup(channel, note, velocity)) {
            // The previous note was released; retain a retryable release so
            // bookkeeping is cleared before the next onset.
            setGeneratedNotePendingRelease(targetIndex, note, true);
            return false;
        }
        transport_.flush();
        setGeneratedNotePendingRelease(targetIndex, note, false);
        return true;
    }

    // Reserved only once the retrigger path above is ruled out, so a
    // bitset/table disagreement cannot leave an empty cell behind.
    auto* cell = owners_.open(channel, note);
    if (cell == nullptr) return false;
    if (cell->wire == 255u) {
        owners_.prune();
        return false;
    }
    if (cell->wire == 0u) {
        if (!sendNoteOnAfterCleanup(channel, note, velocity)) {
            owners_.prune();
            return false;
        }
        transport_.flush();
    }
    ++cell->wire;
    setGeneratedNoteActive(targetIndex, note, true);
    setGeneratedNotePendingRelease(targetIndex, note, false);
    return true;
}

bool UsbMidiOutput::releaseGeneratedNote(MusicalEventTarget target,
                                         uint8_t note,
                                         uint8_t velocity) {
    const int targetIndex = generatedTargetIndex(target);
    if (targetIndex < 0) return true;
    note = clampDataByte(note);
    if (!generatedNoteActive(targetIndex, note)) {
        setGeneratedNotePendingRelease(targetIndex, note, false);
        return true;
    }

    const uint8_t channel = generatedChannel(target);
    auto* cell = owners_.peek(channel, note);
    const uint8_t owners = cell ? cell->wire : 0;
    if (owners > 1u) {
        --cell->wire;
        setGeneratedNoteActive(targetIndex, note, false);
        setGeneratedNotePendingRelease(targetIndex, note, false);
        return true;
    }
    if (owners == 0u) {
        setGeneratedNoteActive(targetIndex, note, false);
        setGeneratedNotePendingRelease(targetIndex, note, false);
        return true;
    }

    velocity = clampDataByte(velocity);
    if (!mounted_ || !transport_.sendNoteOff(channel, note, velocity)) {
        setGeneratedNotePendingRelease(targetIndex, note, true);
        return false;
    }
    transport_.flush();
    if (cell != nullptr) cell->wire = 0;
    owners_.prune();
    setGeneratedNoteActive(targetIndex, note, false);
    setGeneratedNotePendingRelease(targetIndex, note, false);
    return true;
}

bool UsbMidiOutput::releaseGeneratedTarget(MusicalEventTarget target) {
    const int targetIndex = generatedTargetIndex(target);
    if (targetIndex < 0) return true;
    bool allReleased = true;
    for (std::size_t note = 0; note < kMidiNoteCount; ++note) {
        const uint8_t midiNote = static_cast<uint8_t>(note);
        if (!generatedNoteActive(targetIndex, midiNote)) continue;
        if (!releaseGeneratedNote(target, midiNote)) allReleased = false;
    }
    return allReleased;
}

bool UsbMidiOutput::sendNoteOnAfterCleanup(uint8_t channel, uint8_t note, uint8_t velocity,
                                           bool melodicPattern) {
    // A refused reconnect cleanup must not be overtaken by a fresh NoteOn.
    // Other channels and scoped stops with shared owners keep working.
    if (reconnectChannels_ & (1u << channel)) return false;
    if (melodicPattern) return transport_.sendPatternNoteOn(channel, note, velocity);
    return transport_.sendNoteOn(channel, note, velocity);
}

void UsbMidiOutput::requestChannelPanic(uint8_t channel) {
    pendingChannelPanics_ |=
        static_cast<uint16_t>(1u << clampChannel(channel));
}

void UsbMidiOutput::releaseTargetAllNotes(MusicalEventSource source,
                                          MusicalEventTarget target) {
    if (target != MusicalEventTarget::Drums &&
        isSynthPerformanceSource(source)) {
        // A Dx panic (also the control-queue overflow fallback for a dropped
        // answer NoteOff) closes the CALL/RESPONSE answer lane too.
        if (target == MusicalEventTarget::Dx) {
            releaseAnswerLane();
            releaseLoopNotes();
        }
        requestChannelPanic(generatedChannel(target));
        releaseGeneratedTarget(target);
        releasePendingChannelPanics();
        return;
    }

    for (std::size_t i = 0; i < kLaneCount; ++i) {
        if (lanes_[i].source != source || lanes_[i].target != target) continue;
        // A DX stop belongs to the sequencer only. Never send channel-wide
        // controls for an idle/disabled lane or disturb a held PERFORM/LOOP key.
        if (source == MusicalEventSource::PatternPlayer && target == MusicalEventTarget::Dx) {
            releaseActiveNote(lanes_[i]);
            releasePatternChordNotes(lanes_[i], patternChordIndex(target));
            continue;
        }
        if (source == MusicalEventSource::PatternPlayer) {
            releasePatternPortamento(lanes_[i].channel);
        }
        requestChannelPanic(lanes_[i].channel);
        if (target == MusicalEventTarget::Drums) {
            releasePercussiveLane(lanes_[i]);
        } else {
            releaseActiveNote(lanes_[i]);
            if (source == MusicalEventSource::PatternPlayer) {
                const int chord = patternChordIndex(target);
                if (chord >= 0) releasePatternChordNotes(lanes_[i], chord);
            }
        }
    }
    releasePendingChannelPanics();
}

void UsbMidiOutput::panicLiveOutputs() {
    // Explicit Panic also reaches a reconnected DIN receiver whose NoteOff
    // was accepted locally with the cable out. Ordinary Stop stays scoped.
    if (begun_ && enabled_) pendingChannelPanics_ = 0xffffu;
    releaseAllActiveNotes();
}

void UsbMidiOutput::releaseAllActiveNotes() {
    if (!begun_) return;
    pendingPitchBendMask_ = 0;
    for (std::size_t i = 0; i < kLaneCount; ++i) {
        if (lanes_[i].target == MusicalEventTarget::Drums) {
            releasePercussiveLane(lanes_[i]);
        } else {
            releaseActiveNote(lanes_[i]);
            if (lanes_[i].source == MusicalEventSource::PatternPlayer) {
                const int chord = patternChordIndex(lanes_[i].target);
                if (chord >= 0) releasePatternChordNotes(lanes_[i], chord);
            }
        }
    }
    releaseGeneratedTarget(MusicalEventTarget::SynthA);
    releaseGeneratedTarget(MusicalEventTarget::SynthB);
    releaseGeneratedTarget(MusicalEventTarget::Dx);
    releaseAnswerLane();
    releaseLoopNotes();
    releasePendingChannelPanics();
}

bool UsbMidiOutput::releaseAnswerLane() {
    return releaseActiveNote(answerLane_);
}

bool UsbMidiOutput::releaseLoopNote(uint8_t channel, uint8_t note, uint8_t velocity) {
    for (auto& entry : loopNotes_) {
        if (!entry.count || entry.channel != channel || entry.note != note) continue;
        auto* cell = owners_.peek(channel, note);
        if (cell && cell->wire == 1u) {
            if (!mounted_ || !transport_.sendNoteOff(channel, note, velocity)) {
                entry.pending = true;
                return false;
            }
            transport_.flush();
        }
        if (cell && cell->wire) --cell->wire;
        owners_.prune();
        entry.count = 0;
        entry.pending = false;
        return true;
    }
    return true;
}

bool UsbMidiOutput::releaseLoopNotes(bool pendingOnly) {
    bool released = true;
    for (auto& entry : loopNotes_) {
        if (entry.count && (!pendingOnly || entry.pending)) {
            if (!releaseLoopNote(entry.channel, entry.note)) released = false;
        }
    }
    return released;
}

void UsbMidiOutput::handleLoopLaneEvent(const MusicalEvent& event) {
    if (!enabled_ || !begun_ || !mounted_ || !config_.performanceKeyboardEnabled) return;
    const bool pendingReleased = releaseLoopNotes(true);
    const uint8_t channel = (event.flags & kMusicalEventAnswerFollowDx)
        ? generatedChannel(MusicalEventTarget::Dx) : clampChannel(event.channel);
    const uint8_t note = clampDataByte(event.note);
    LoopNote* found = nullptr;
    LoopNote* vacant = nullptr;
    for (auto& entry : loopNotes_) {
        if (entry.count && entry.channel == channel && entry.note == note) found = &entry;
        if (!entry.count && !vacant) vacant = &entry;
    }
    if (event.type == MusicalEventType::NoteOff) {
        if (found && found->count > 1u) --found->count;
        else releaseLoopNote(channel, note, clampDataByte(event.velocity));
        return;
    }
    if (event.type != MusicalEventType::NoteOn || !pendingReleased) return;
    const uint8_t velocity = event.velocity ? clampDataByte(event.velocity) : 1;
    if (found) {
        if (found->count == 255u) return;
        if (owners_.wireOwnerCount(channel, note) > 1u) {
            ++found->count;
            return;
        }
        if (!transport_.sendNoteOff(channel, note, 0)) {
            found->pending = true;
            return;
        }
        if (!sendNoteOnAfterCleanup(channel, note, velocity)) {
            found->pending = true;
            return;
        }
        transport_.flush();
        ++found->count;
        return;
    }
    if (!vacant) return;
    auto* cell = owners_.open(channel, note);
    if (!cell || cell->wire == 255u) return;
    if (cell->wire == 0 && !sendNoteOnAfterCleanup(channel, note, velocity)) {
        owners_.prune();
        return;
    }
    if (cell->wire == 0) transport_.flush();
    ++cell->wire;
    *vacant = LoopNote{channel, note, 1, false};
}

void UsbMidiOutput::handleAnswerLaneEvent(const MusicalEvent& event) {
    if (!accepts(&answerLane_)) return;
    // A NoteOff that did not reach the wire is retried before anything else.
    if (answerLane_.pendingRelease && !releaseActiveNote(answerLane_)) return;
    const uint8_t channel = (event.flags & kMusicalEventAnswerFollowDx)
        ? generatedChannel(MusicalEventTarget::Dx) : clampChannel(event.channel);
    const uint8_t note = clampDataByte(event.note);
    switch (event.type) {
        case MusicalEventType::NoteOn:
            // One note at a time: the previous answer note (any channel) ends
            // on its own channel before the lane moves to the new one.
            if (answerLane_.activeNote >= 0 && !releaseActiveNote(answerLane_)) return;
            answerLane_.channel = channel;
            acquireActiveNote(answerLane_, note, event.velocity);
            break;
        case MusicalEventType::NoteOff:
            if (answerLane_.activeNote == static_cast<int16_t>(note) &&
                answerLane_.channel == channel) {
                releaseActiveNote(answerLane_, event.velocity);
            }
            break;
        case MusicalEventType::AllNotesOff:
        case MusicalEventType::PitchBend:
            break;
        case MusicalEventType::ControlChange:
            break;
    }
}

int UsbMidiOutput::patternChordIndex(MusicalEventTarget target) {
    if (target == MusicalEventTarget::SynthA) return 0;
    if (target == MusicalEventTarget::SynthB) return 1;
    if (target == MusicalEventTarget::Dx) return 2;
    return -1;
}

bool UsbMidiOutput::patternChordNoteActive(int index, uint8_t note) const {
    if (index < 0 || index >= kChordLanes) return false;
    note = clampDataByte(note);
    return (patternChordActive_[index][note >> 3u] &
            static_cast<uint8_t>(1u << (note & 7u))) != 0u;
}

void UsbMidiOutput::setPatternChordNote(
    uint8_t (&set)[kChordLanes][kGeneratedBitsetBytes], int index, uint8_t note,
    bool value) {
    if (index < 0 || index >= kChordLanes) return;
    note = clampDataByte(note);
    const uint8_t mask = static_cast<uint8_t>(1u << (note & 7u));
    if (value) {
        set[index][note >> 3u] |= mask;
    } else {
        set[index][note >> 3u] &= static_cast<uint8_t>(~mask);
    }
}

// A chord needs a polyphonic receiver. GroovePuter cannot read the receiver's
// mode, and SEQTRAK keeps MONO across a GroovePuter reconnect (every flash):
// waiting for "we put it into MONO" left chords sounding as one note. So the
// first chord after a (re)connect or after a Pattern slide's MONO sends POLY
// once; a later slide note sends MONO again because patternSlideReady_ is
// cleared here.
void UsbMidiOutput::ensurePatternChordPoly(uint8_t channel) {
    if (!seqtrakReceiverModeControl_ || !mounted_) return;
    const uint16_t bit = static_cast<uint16_t>(1u << clampChannel(channel));
    if ((patternPolyKnown_ & bit) != 0) return;
    if ((patternSlideReady_ & bit) != 0) applyPatternSlide(channel, false);
    if (!transport_.sendControlChange(
            channel, kSeqtrakMonoPolyController, kSeqtrakPolyValue)) {
        return;  // retried on the next chord note
    }
    transport_.flush();
    patternSlideReady_ &= static_cast<uint16_t>(~bit);
    patternPolyKnown_ |= bit;
    for (MusicalEventTarget target :
         {MusicalEventTarget::SynthA, MusicalEventTarget::SynthB,
          MusicalEventTarget::Dx}) {
        const int index = generatedTargetIndex(target);
        if (index >= 0 && generatedChannel(target) == channel) {
            performanceReceiverMode_[index] = PerformanceReceiverMode::Poly;
        }
    }
}

bool UsbMidiOutput::acquirePatternChordNote(MidiVoiceLane& lane, int index,
                                            uint8_t note, uint8_t velocity) {
    if (index < 0 || index >= kChordLanes) return false;
    note = clampDataByte(note);
    velocity = clampDataByte(velocity);
    if (velocity < 1) velocity = 1;

    // Retire our previous onset first. A shared note must stay sounding,
    // and a refused replacement must not leave a phantom owner.
    if (patternChordNoteActive(index, note) &&
        !releasePatternChordNote(lane, index, note, 0)) return false;
    auto* cell = owners_.open(lane.channel, note);
    if (cell == nullptr) return false;
    if (cell->wire == 255u) {
        owners_.prune();
        return false;
    }
    if (cell->wire == 0u) {
        if (!sendNoteOnAfterCleanup(lane.channel, note, velocity,
                                    lane.source == MusicalEventSource::PatternPlayer)) {
            owners_.prune();
            return false;
        }
        transport_.flush();
    }
    ++cell->wire;
    setPatternChordNote(patternChordActive_, index, note, true);
    setPatternChordNote(patternChordPending_, index, note, false);
    return true;
}

bool UsbMidiOutput::releasePatternChordNote(MidiVoiceLane& lane, int index,
                                            uint8_t note, uint8_t velocity) {
    if (index < 0 || index >= kChordLanes) return true;
    note = clampDataByte(note);
    if (!patternChordNoteActive(index, note)) {
        setPatternChordNote(patternChordPending_, index, note, false);
        return true;
    }
    auto* cell = owners_.peek(lane.channel, note);
    const uint8_t owners = cell ? cell->wire : 0;
    if (owners != 1u) {
        // Another owner keeps the note on the wire, or nobody does any more.
        if (owners > 1u) --cell->wire;
        setPatternChordNote(patternChordActive_, index, note, false);
        setPatternChordNote(patternChordPending_, index, note, false);
        return true;
    }
    velocity = clampDataByte(velocity);
    if (!mounted_ || !transport_.sendNoteOff(lane.channel, note, velocity)) {
        setPatternChordNote(patternChordPending_, index, note, true);
        return false;
    }
    transport_.flush();
    cell->wire = 0;
    owners_.prune();
    setPatternChordNote(patternChordActive_, index, note, false);
    setPatternChordNote(patternChordPending_, index, note, false);
    return true;
}

bool UsbMidiOutput::releasePatternChordNotes(MidiVoiceLane& lane, int index) {
    if (index < 0 || index >= kChordLanes) return true;
    bool allReleased = true;
    for (std::size_t note = 0; note < kMidiNoteCount; ++note) {
        const uint8_t midiNote = static_cast<uint8_t>(note);
        if (!patternChordNoteActive(index, midiNote)) continue;
        if (!releasePatternChordNote(lane, index, midiNote)) allReleased = false;
    }
    return allReleased;
}

bool UsbMidiOutput::handleSmfNoteOn(uint8_t zeroBasedChannel,
                                    uint8_t note,
                                    uint8_t velocity) {
    pollConnection();
    if (!enabled_ || !begun_ || !mounted_) return false;
    releasePendingChannelPanics();

    const uint8_t channel = clampChannel(zeroBasedChannel);
    note = clampDataByte(note);
    velocity = clampDataByte(velocity);
    if (velocity < 1) velocity = 1;

    // Reserve the ownership cell before the wire write. If the table is full
    // the NoteOn is refused outright rather than sounding a note nothing owns.
    auto* cell = owners_.open(channel, note);
    if (cell == nullptr) return false;

    if (cell->wire > 0) {
        if (cell->wire > cell->smf) {
            // Another owner (PERFORM/Pattern) already sounds this note. Never
            // cut it and never stack a second NoteOn: join without a write.
            if (cell->smf < 255) ++cell->smf;
            if (cell->wire < 255) ++cell->wire;
            return true;
        }
        // Only SMF owners sound it: retrigger with NoteOff first so the
        // receiver never sees ON ON. A refused NoteOff changes nothing.
        if (!transport_.sendNoteOff(channel, note, 0)) return false;
        transport_.flush();
        // The wire is silent now; keep the books honest before the NoteOn so
        // a refused NoteOn leaves the owners matching the receiver.
        cell->wire = 0;
    }

    if (!sendNoteOnAfterCleanup(channel, note, velocity)) {
        owners_.prune();
        return false;
    }
    transport_.flush();

    if (cell->smf < 255) ++cell->smf;
    // After a retrigger every owner is SMF again: wire follows smf.
    cell->wire = cell->wire == 0 ? cell->smf
                                 : static_cast<uint8_t>(cell->wire < 255 ? cell->wire + 1 : 255);
    return true;
}

bool UsbMidiOutput::handleSmfNoteOff(uint8_t zeroBasedChannel,
                                     uint8_t note,
                                     uint8_t velocity) {
    pollConnection();
    const uint8_t channel = clampChannel(zeroBasedChannel);
    note = clampDataByte(note);
    velocity = clampDataByte(velocity);

    auto* cell = owners_.peek(channel, note);
    if (cell == nullptr || cell->smf == 0) {
        releasePendingChannelPanics();
        return true;
    }

    if (cell->wire > 1) {
        --cell->smf;
        --cell->wire;
        owners_.prune();
        releasePendingChannelPanics();
        return true;
    }

    if (cell->wire == 0) {
        cell->smf = 0;
        owners_.prune();
        releasePendingChannelPanics();
        return true;
    }

    if (!mounted_ || !transport_.sendNoteOff(channel, note, velocity)) {
        return false;
    }
    transport_.flush();
    cell->smf = 0;
    cell->wire = 0;
    owners_.prune();
    releasePendingChannelPanics();
    return true;
}

bool UsbMidiOutput::releaseAllSmfNotes() {
    pollConnection();
    bool allReleased = true;
    // Only cells with a live owner exist, so this walks the notes that are
    // actually sounding instead of the 2048-cell address space. Cells are
    // mutated in place; nothing is inserted or pruned until the walk ends.
    for (auto& cell : owners_) {
        if (cell.smf == 0) continue;

        const uint8_t otherOwners = cell.wire > cell.smf
            ? static_cast<uint8_t>(cell.wire - cell.smf)
            : 0;

        if (otherOwners > 0) {
            cell.wire = otherOwners;
            cell.smf = 0;
            continue;
        }

        // A terminal SMF boundary closes the whole SMF channel after the
        // precise release. Use the shared owner-aware deferred panic so a
        // failed write is retried and a known non-SMF wire owner is never cut.
        requestChannelPanic(cell.channel);
        if (!mounted_ || !transport_.sendNoteOff(cell.channel, cell.note, 0)) {
            allReleased = false;
            continue;
        }
        transport_.flush();
        cell.wire = 0;
        cell.smf = 0;
    }
    owners_.prune();
    return releasePendingChannelPanics() && allReleased;
}

void UsbMidiOutput::abandonAllSmfNotes() {
    for (auto& cell : owners_) {
        if (cell.smf == 0) continue;

        if (cell.wire <= cell.smf) {
            pendingChannelPanics_ |=
                static_cast<uint16_t>(1u << cell.channel);
        }
        cell.wire = cell.wire > cell.smf
            ? static_cast<uint8_t>(cell.wire - cell.smf)
            : 0;
        cell.smf = 0;
    }
    owners_.prune();
}

bool UsbMidiOutput::releasePendingChannelPanics() {
    if (pendingChannelPanics_ == 0) return true;
    if (!mounted_) return false;

    bool allReleased = true;
    for (std::size_t channel = 0; channel < kMidiChannelCount; ++channel) {
        const uint16_t mask = static_cast<uint16_t>(1u << channel);
        if ((pendingChannelPanics_ & mask) == 0) continue;

        // Another live owner (PERFORM, pattern) keeps this channel. Its own
        // NoteOff clears the wait and the next release pass sends CC123. The
        // wait is not a failed write, so it must not fail the SMF cleanup.
        if (owners_.channelHasWireOwner(static_cast<uint8_t>(channel))) continue;
        if (!transport_.sendControlChange(static_cast<uint8_t>(channel),
                                          123,
                                          0)) {
            allReleased = false;
            continue;
        }
        transport_.flush();
        pendingChannelPanics_ &= static_cast<uint16_t>(~mask);
        reconnectChannels_ &= static_cast<uint16_t>(~mask);
    }
    return allReleased;
}

void UsbMidiOutput::clearActiveState() {
    // After (re)connection the receiver state is unknown again.
    patternSlideReady_ = 0;
    patternPolyKnown_ = 0;
    patternPortamentoOn_ = 0;
    for (std::size_t index = 0; index < kChordLanes; ++index) {
        for (std::size_t byte = 0; byte < kGeneratedBitsetBytes; ++byte) {
            patternChordActive_[index][byte] = 0;
            patternChordPending_[index][byte] = 0;
        }
    }
    for (std::size_t i = 0; i < kLaneCount; ++i) {
        lanes_[i].activeNote = -1;
        lanes_[i].activeCount = 0;
        lanes_[i].pendingRelease = false;
    }
    answerLane_.activeNote = -1;
    answerLane_.activeCount = 0;
    answerLane_.pendingRelease = false;
    for (auto& entry : loopNotes_) { entry.count = 0; entry.pending = false; }
    for (std::size_t target = 0; target < kGeneratedTargetCount; ++target) {
        performanceReceiverMode_[target] = PerformanceReceiverMode::Unknown;
        for (std::size_t byte = 0; byte < kGeneratedBitsetBytes; ++byte) {
            generatedActive_[target][byte] = 0;
            generatedPendingRelease_[target][byte] = 0;
        }
    }
    owners_.clear();
    pendingPitchBendMask_ = 0;
    for (uint16_t& value : pendingPitchBends_) value = 8192u;
    clearCutoffKnowledge();
}

void UsbMidiOutput::clearCutoffKnowledge() {
#ifdef GROOVEPUTER_TILT
    GroovePuterMidi::clearLayerWireValues();
#endif
    // Receiver controller levels are unknown after endpoint recovery. The
    // next level check resends each value once it is known.
    for (auto& slotSent : cutoffSent_) {
        for (bool& sent : slotSent) sent = false;
    }
}

void UsbMidiOutput::handleMusicalEvent(const MusicalEvent& event) {
    if (!begun_) return;
    pollConnection();
    releasePendingChannelPanics();

    if (event.type == MusicalEventType::AllNotesOff) {
        // MIDI-input drums sound on the PERFORM drum lanes, so a panic releases those.
        const MusicalEventSource panicSource =
            (event.source == MusicalEventSource::MidiInput &&
             event.target == MusicalEventTarget::Drums)
                ? MusicalEventSource::PerformanceKeyboard
                : event.source;
        releaseTargetAllNotes(panicSource, event.target);
        return;
    }

    if (event.type == MusicalEventType::ControlChange) {
        handleCutoffControlChange(event);
        releasePendingChannelPanics();
        return;
    }

    if (event.type == MusicalEventType::PitchBend) {
        if (event.target == MusicalEventTarget::Drums || !enabled_ || !mounted_) return;
        const bool performance = isSynthPerformanceSource(event.source);
        const auto source = performance ? MusicalEventSource::PerformanceKeyboard
                                        : event.source;
        const MidiVoiceLane* lane = laneFor(source, event.target, event.channel);
        if (!accepts(lane) || !GroovePuterOutput::allowsMidi(
                event.target, performance ? GroovePuterOutput::SourceClass::Performance
                                          : GroovePuterOutput::SourceClass::Pattern)) return;
        const uint8_t channel = lane->channel;
        const uint16_t value14 = event.pitchBend14 > 16383u
            ? 16383u : event.pitchBend14;
        if (transport_.sendPitchBend(channel, value14)) {
            pendingPitchBendMask_ &= static_cast<uint16_t>(~(1u << channel));
            transport_.flush();
        } else {
            pendingPitchBends_[channel] = value14;
            pitchBendRetriesLeft_[channel] = kPitchBendRetryLimit;
            pendingPitchBendMask_ |= static_cast<uint16_t>(1u << channel);
        }
        return;
    }

    if (event.source != MusicalEventSource::PatternPlayer &&
        (event.flags & (kMusicalEventWireChannel | kMusicalEventAnswerFollowDx)) != 0 &&
        event.target != MusicalEventTarget::Drums) {
        if ((event.flags & kMusicalEventLoopLane) != 0) handleLoopLaneEvent(event);
        else handleAnswerLaneEvent(event);
        releasePendingChannelPanics();
        return;
    }
    if (answerLane_.pendingRelease) releaseActiveNote(answerLane_);

    if (event.target != MusicalEventTarget::Drums &&
        isSynthPerformanceSource(event.source)) {
        if (!retryGeneratedPendingReleases(event.target)) return;
        releasePendingChannelPanics();
        switch (event.type) {
            case MusicalEventType::NoteOn:
                ensurePerformanceReceiverMode(
                    event.target, sourceRequestsPolyReceiver(event.source));
                acquireGeneratedNote(event.target, event.note, event.velocity);
                break;
            case MusicalEventType::NoteOff:
                releaseGeneratedNote(event.target, event.note, event.velocity);
                break;
            case MusicalEventType::AllNotesOff:
                break;
            case MusicalEventType::PitchBend:
                break;
            case MusicalEventType::ControlChange:
                break;
        }
        releasePendingChannelPanics();
        return;
    }

    MusicalEvent drumEvent = event;
    if (event.source == MusicalEventSource::MidiInput &&
        event.target == MusicalEventTarget::Drums) {
        // External keyboard drums (Host MIDI IN + thru): the note class picks the
        // SEQTRAK lane and the lane's own route note is used, exactly like PERFORM.
        // The PERFORM drum lane owns the NoteOff; there is no second owner.
        // NoteOff always passes: turning thru off must not strand a held drum note.
        if (event.type == MusicalEventType::NoteOn &&
            !g_midiInputThru.load(std::memory_order_relaxed)) {
            return;
        }
        uint8_t drumLane = 0;
        if (!GroovePuterInput::externalDrumLaneForNote(event.note, drumLane)) return;
        drumEvent.source = MusicalEventSource::PerformanceKeyboard;
        drumEvent.channel = drumLane;
        drumEvent.note = kSeqtrakDrumNote;
    }
    MidiVoiceLane* lane = laneFor(drumEvent.source, drumEvent.target, drumEvent.channel);
    if (!accepts(lane)) return;
    if (lane->pendingRelease) {
        const bool released = event.target == MusicalEventTarget::Drums
            ? releasePercussiveLane(*lane)
            : releaseActiveNote(*lane);
        if (!released) return;
        releasePendingChannelPanics();
    }

    if (event.target == MusicalEventTarget::Drums) {
        const uint8_t wireNote = wireNoteFor(*lane, drumEvent.note);
        switch (event.type) {
            case MusicalEventType::NoteOn:
                acquirePercussiveNote(*lane, wireNote, event.velocity);
                break;
            case MusicalEventType::NoteOff:
                if (lane->activeNote == static_cast<int16_t>(wireNote)) {
                    releasePercussiveNote(*lane, event.velocity);
                }
                break;
            case MusicalEventType::AllNotesOff:
                break;
            case MusicalEventType::PitchBend:
                break;
            case MusicalEventType::ControlChange:
                break;
        }
        releasePendingChannelPanics();
        return;
    }

    const int chord = event.source == MusicalEventSource::PatternPlayer
        ? patternChordIndex(event.target)
        : -1;
    const bool chordNote = chord >= 0 && (event.flags & kMusicalEventChord) != 0;
    if (chord >= 0) {
        // NoteOffs that did not reach the wire are retried first.
        for (std::size_t note = 0; note < kMidiNoteCount; ++note) {
            const uint8_t midiNote = static_cast<uint8_t>(note);
            const uint8_t mask = static_cast<uint8_t>(1u << (midiNote & 7u));
            if ((patternChordPending_[chord][midiNote >> 3u] & mask) != 0u) {
                releasePatternChordNote(*lane, chord, midiNote);
            }
        }
    }

    switch (event.type) {
        case MusicalEventType::NoteOn:
            if (chordNote) {
                if (lane->activeNote >= 0) releaseActiveNote(*lane);
                ensurePatternChordPoly(lane->channel);
                acquirePatternChordNote(*lane, chord, event.note, event.velocity);
                break;
            }
            // A one-note Pattern/Melody onset ends any chord left on the lane.
            if (chord >= 0) releasePatternChordNotes(*lane, chord);
            if (event.source == MusicalEventSource::PatternPlayer &&
                event.target != MusicalEventTarget::Dx) {
                applyPatternSlide(
                    lane->channel, (event.flags & kMusicalEventSlide) != 0);
            }
            replaceActiveNote(*lane, event.note, event.velocity);
            break;
        case MusicalEventType::NoteOff:
            if (chordNote) {
                releasePatternChordNote(*lane, chord, event.note, event.velocity);
                break;
            }
            if (lane->activeNote == static_cast<int16_t>(clampDataByte(event.note))) {
                releaseActiveNote(*lane, event.velocity);
            }
            break;
        case MusicalEventType::AllNotesOff:
            break;
        case MusicalEventType::PitchBend:
            break;
        case MusicalEventType::ControlChange:
            break;
    }
    releasePendingChannelPanics();
}

bool UsbMidiOutput::retryPendingReleasesOnce() {
    if (!releaseLoopNotes(true)) return false;
    for (std::size_t i = 0; i < kLaneCount; ++i) {
        if (!lanes_[i].pendingRelease) continue;
        const bool released = lanes_[i].target == MusicalEventTarget::Drums
            ? releasePercussiveLane(lanes_[i])
            : releaseActiveNote(lanes_[i]);
        if (!released) return false;
    }
    if (answerLane_.pendingRelease && !releaseAnswerLane()) return false;

    const MusicalEventTarget generated[kGeneratedTargetCount] = {
        MusicalEventTarget::SynthA,
        MusicalEventTarget::SynthB,
        MusicalEventTarget::Dx,
    };
    for (const MusicalEventTarget target : generated) {
        if (!retryGeneratedPendingReleases(target)) return false;
    }

    // Melody chord NoteOffs are released on the chord's own Pattern lane. A
    // pending bit with no lane to release it on cannot be retried, so it is
    // skipped rather than blocking every other release.
    for (int index = 0; index < kChordLanes; ++index) {
        for (std::size_t note = 0; note < kMidiNoteCount; ++note) {
            const uint8_t midiNote = static_cast<uint8_t>(note);
            if ((patternChordPending_[index][midiNote >> 3u] &
                 static_cast<uint8_t>(1u << (midiNote & 7u))) == 0u) {
                continue;
            }
            MidiVoiceLane* owner = nullptr;
            for (std::size_t i = 0; i < kLaneCount && owner == nullptr; ++i) {
                if (lanes_[i].source == MusicalEventSource::PatternPlayer &&
                    patternChordIndex(lanes_[i].target) == index) {
                    owner = &lanes_[i];
                }
            }
            if (owner != nullptr &&
                !releasePatternChordNote(*owner, index, midiNote)) {
                return false;
            }
        }
    }

    return releasePendingChannelPanics();
}

bool UsbMidiOutput::servicePendingReleases(uint32_t nowUs) {
    if (!begun_ || !mounted_) {
        // Keep the cadence anchored to now. Otherwise a long unmounted spell
        // leaves the next attempt far in the future, and after a remount the
        // signed comparison below would hold retries back for the whole gap.
        nextPendingReleaseUs_ = nowUs;
        return true;
    }
    // Signed difference keeps the cadence correct across micros() wrap.
    if (static_cast<int32_t>(nowUs - nextPendingReleaseUs_) < 0) return true;

    if (retryPendingReleasesOnce() && transport_.servicePendingCleanup()) {
        pendingReleaseIntervalUs_ = kPendingReleaseMinIntervalUs;
        nextPendingReleaseUs_ = nowUs + pendingReleaseIntervalUs_;
        return true;
    }
    // The wire refused. Stop at once (the rest would be refused too) and back
    // off so a full FIFO is not paced against every five milliseconds.
    pendingReleaseIntervalUs_ = pendingReleaseIntervalUs_ * 2u;
    if (pendingReleaseIntervalUs_ > kPendingReleaseMaxIntervalUs) {
        pendingReleaseIntervalUs_ = kPendingReleaseMaxIntervalUs;
    }
    nextPendingReleaseUs_ = nowUs + pendingReleaseIntervalUs_;
    return false;
}

void UsbMidiOutput::sendSynthController(uint8_t voice, uint8_t controllerIndex, uint8_t value) {
    static constexpr MusicalEventTarget targets[] = {
        MusicalEventTarget::SynthA, MusicalEventTarget::SynthB, MusicalEventTarget::Dx};
    static_assert(GroovePuterMidi::kCutoffVoiceCount == sizeof(targets) / sizeof(targets[0]));
    if (voice >= GroovePuterMidi::kCutoffVoiceCount ||
        controllerIndex >= GroovePuterMidi::kControllerCount) return;
    const auto source = voice == GroovePuterMidi::kDxControlVoice
        ? MusicalEventSource::PatternPlayer : MusicalEventSource::PerformanceKeyboard;
    handleMusicalEvent({MusicalEventType::ControlChange, source, targets[voice], 0,
                        GroovePuterMidi::kControllers[controllerIndex].number, value, 0});
}

void UsbMidiOutput::handleCutoffControlChange(const MusicalEvent& event) {
    const int index = GroovePuterMidi::controllerIndex(event.note);
    if (index < 0) return;
    // Vendor-only controllers (EQ) reach the wire only with the SEQTRAK profile.
    if (GroovePuterMidi::kControllers[index].vendor && !vendorControls_) return;
    const int slot = generatedTargetIndex(event.target);
    if (slot < 0 || !begun_) return;
    // A dedicated DX lane is bound only for supported Pattern profiles. Never
    // fall back to the independently routed PERFORM keyboard or a drum lane.
    const bool dx = event.target == MusicalEventTarget::Dx;
    if (dx && event.source != MusicalEventSource::PatternPlayer) return;
    const auto source = dx ? MusicalEventSource::PatternPlayer
                           : MusicalEventSource::PerformanceKeyboard;
    const auto* lane = laneFor(source, event.target, 0);
    if (!accepts(lane) || !GroovePuterOutput::allowsMidi(event.target,
            dx ? GroovePuterOutput::SourceClass::Pattern
               : GroovePuterOutput::SourceClass::Performance)) return;

    const uint8_t value = GroovePuterMidi::clampForController(index, event.velocity);
    if (cutoffSent_[slot][index] && cutoffLast_[slot][index] == value) return;
    if (!transport_.sendControlChange(lane->channel,
                                      GroovePuterMidi::kControllers[index].number, value)) {
        return;  // not recorded: the next level check retries the same value
    }
    transport_.flush();
    cutoffSent_[slot][index] = true;
    cutoffLast_[slot][index] = value;
#ifdef GROOVEPUTER_TILT
    GroovePuterMidi::publishLayerWireValue(slot, index, value);
#endif
}

void UsbMidiOutput::servicePitchBendRetries() {
    if (pendingPitchBendMask_ == 0 || !begun_ || !enabled_ || !mounted_) return;
    for (uint8_t channel = 0; channel < 16u; ++channel) {
        const uint16_t mask = static_cast<uint16_t>(1u << channel);
        if ((pendingPitchBendMask_ & mask) == 0u) continue;
        if (transport_.sendPitchBend(channel, pendingPitchBends_[channel])) {
            transport_.flush();
        } else if (--pitchBendRetriesLeft_[channel] != 0) {
            continue;
        }
        pendingPitchBendMask_ &= static_cast<uint16_t>(~mask);
    }
}
