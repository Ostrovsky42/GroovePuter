#include "smf_player_page.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#include "../components/music_visuals.h"
#include "../arrangement_style.h"
#include "smf_loop_keys.h"
#include "smf_player_output.h"
#include "src/dsp/miniacid_engine.h"
#include "src/midi/midi_device_profile_descriptor.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/midi/transport_clock_runtime.h"
#include "src/midi/smf_effective_route.h"
#include "src/midi/smf_track_inspector.h"
#include "src/midi/smf_track_mute.h"
#include "src/midi/smf_track_output_route.h"
#include "src/platform/cardputer_usb_midi_service.h"

#ifdef ARDUINO
#include <SD.h>
#include "../../platform/cardputer_sd.h"
#endif
#if defined(ESP32) || defined(ESP_PLATFORM)
#include <esp_heap_caps.h>
#endif

namespace {
void showClockToast(GroovePuterMidi::TransportClockSource source,
                    const char* suffix, int durationMs) {
    char toast[40];
    std::snprintf(toast, sizeof(toast), "%s%s",
                  GroovePuterMidi::transportClockSourceName(source), suffix);
    UI::showToast(toast, durationMs);
}

// Clock and loading instructions only help once the master output is enabled.
void showPlayerStartHint(const char* hint, int durationMs) {
    if (GroovePuterUi::playerMidiEnabled()) UI::showToast(hint, durationMs);
    else UI::showToast(GroovePuterUi::kPlayerMidiDisabled, GroovePuterUi::kPlayerProblemToastMs);
}

bool smfStateIsActive(GroovePuterMidi::SmfPlayerState state) {
    return state == GroovePuterMidi::SmfPlayerState::Playing ||
           state == GroovePuterMidi::SmfPlayerState::Armed;
}

void formatMidiNote(uint8_t note, char* dst, std::size_t size) {
    static constexpr const char* kNames[] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    const int octave = static_cast<int>(note / 12u) - 1;
    std::snprintf(dst, size, "%s%d", kNames[note % 12u], octave);
}

const char* inspectorRouteLabel(bool raw, uint8_t sourceChannel) {
    if (raw) return "RAW";
    if (sourceChannel == 0) return "S1";
    if (sourceChannel == 1) return "S2";
    if (sourceChannel == 2) return "DX";
    if (sourceChannel == 9) return "DRM";
    return "OFF";
}

bool trackMuted(const GroovePuterMidi::SmfTrackMuteSnapshot& tracks,
                uint16_t trackIndex) {
    return trackIndex < 64u &&
           (tracks.mutedMask & (uint64_t{1} << trackIndex)) != 0;
}

int collectAudibleTracks(
        const GroovePuterMidi::SmfTrackInspectorSnapshot& inspector,
        uint16_t* output,
        int capacity) {
    if (!output || capacity <= 0) return 0;
    const uint16_t bounded = std::min<uint16_t>(
        inspector.trackCount,
        static_cast<uint16_t>(GroovePuterMidi::kSmfTrackInspectorMaxTracks));
    int count = 0;
    for (uint16_t track = 0; track < bounded && count < capacity; ++track) {
        if (inspector.tracks[track].audible()) output[count++] = track;
    }
    return count;
}

int audibleTrackPosition(const uint16_t* tracks,
                         int trackCount,
                         uint16_t physicalTrack) {
    for (int index = 0; index < trackCount; ++index) {
        if (tracks[index] == physicalTrack) return index;
    }
    return -1;
}

bool selectAudibleTrackRelative(
        const GroovePuterMidi::SmfTrackInspectorSnapshot& inspector,
        int delta) {
    uint16_t audible[GroovePuterMidi::kSmfTrackInspectorMaxTracks]{};
    const int count = collectAudibleTracks(
        inspector,
        audible,
        static_cast<int>(GroovePuterMidi::kSmfTrackInspectorMaxTracks));
    if (count == 0) return false;

    const GroovePuterMidi::SmfTrackMuteSnapshot mute =
        GroovePuterMidi::smfTrackMuteState().snapshot();
    int position = audibleTrackPosition(audible, count, mute.selectedTrack);
    if (position < 0) position = 0;
    else if (delta != 0) {
        position = (position + delta) % count;
        if (position < 0) position += count;
    }
    return GroovePuterMidi::smfTrackMuteState().selectTrack(audible[position]);
}

bool toggleAudibleTrackHotkey(
        const GroovePuterMidi::SmfTrackInspectorSnapshot& inspector,
        int hotkeyIndex,
        uint16_t* toggledTrack,
        bool* mutedAfterToggle) {
    uint16_t audible[GroovePuterMidi::kSmfTrackInspectorMaxTracks]{};
    const int count = collectAudibleTracks(
        inspector,
        audible,
        static_cast<int>(GroovePuterMidi::kSmfTrackInspectorMaxTracks));
    if (hotkeyIndex < 0 || hotkeyIndex >= count) return false;

    GroovePuterMidi::SmfTrackMuteState& muteState =
        GroovePuterMidi::smfTrackMuteState();
    const uint16_t trackIndex = audible[hotkeyIndex];
    if (!muteState.selectTrack(trackIndex) || !muteState.toggleSelected()) {
        return false;
    }

    const GroovePuterMidi::SmfTrackMuteSnapshot snapshot =
        muteState.snapshot();
    if (toggledTrack) *toggledTrack = trackIndex;
    if (mutedAfterToggle) {
        *mutedAfterToggle = trackMuted(snapshot, trackIndex);
    }
    return true;
}

unsigned mutedAudibleTrackCount(
        const GroovePuterMidi::SmfTrackMuteSnapshot& mute,
        const GroovePuterMidi::SmfTrackInspectorSnapshot& inspector) {
    unsigned count = 0;
    const uint16_t bounded = std::min<uint16_t>(
        inspector.trackCount,
        static_cast<uint16_t>(GroovePuterMidi::kSmfTrackInspectorMaxTracks));
    for (uint16_t track = 0; track < bounded; ++track) {
        if (inspector.tracks[track].audible() && trackMuted(mute, track)) ++count;
    }
    return count;
}

void formatTrackChannel(const GroovePuterMidi::SmfTrackInfoSnapshot& info,
                        char* output,
                        std::size_t outputSize) {
    if (!output || outputSize == 0) return;
    if (info.usesMultipleChannels()) {
        std::snprintf(output, outputSize, "MIX");
        return;
    }
    const int channel = info.primaryChannel();
    if (channel < 0) std::snprintf(output, outputSize, "--");
    else std::snprintf(output, outputSize, "C%02d", channel + 1);
}

}  // namespace

using namespace GroovePuterMidi;

SmfPlayerPage::SmfPlayerPage(IGfx& gfx,
                             MiniAcid& miniAcid,
                             AudioGuard audioGuard)
    : miniAcid_(miniAcid),
      audioGuard_(audioGuard),
      player_(smfPlayerService()) {
    (void)gfx;
}

void SmfPlayerPage::onEnter(int context) {
    (void)context;
    player_ = smfPlayerService();
    const SmfPlayerSnapshot state = player_ ? player_->snapshot() : SmfPlayerSnapshot{};
    browserVisible_ = state.state == SmfPlayerState::Unloaded ||
                      state.state == SmfPlayerState::Error;
    if (browserVisible_) {
        performanceVisible_ = false;
        GroovePuterUi::midiFileManager().open();
    }
}

void SmfPlayerPage::openBrowser() {
    browserVisible_ = true;
    performanceVisible_ = false;
    channelInspectorVisible_ = false;
    muteMixerVisible_ = false;
    GroovePuterUi::midiFileManager().open();
}

bool SmfPlayerPage::waitsForGroovePuterStart(const SmfPlayerSnapshot& state) const {
    return state.tempoMode == SmfTempoMode::Project && !miniAcid_.isPlaying() &&
           transportClockRuntime().source() == TransportClockSource::GroovePuterInternal;
}

// Enter loads the file and plays it. Play is its own command behind the load, so
// the player starts as soon as the file and its track routes are ready.
bool SmfPlayerPage::loadMidiPath(const char* path) {
    if (!path || path[0] == '\0') {
        UI::showToast("MIDI entry unavailable", 900);
        return true;
    }

    player_ = smfPlayerService();
    if (!player_) {
        UI::showToast("SMF player unavailable", 1200);
        return true;
    }
    const SmfPlayerSnapshot playerState = player_->snapshot();
    if (!player_->requestLoad(path)) {
        // A player that failed to start keeps its reason; otherwise the queue is busy.
        const char* startFailure = player_->lastStartFailure();
        if (startFailure) {
            UI::showToast(startFailure, 1500);
        } else {
            UI::showToast("Player queue busy", 1000);
        }
        return true;
    }
    browserVisible_ = false;
    muteMixerVisible_ = false;
    if (waitsForGroovePuterStart(playerState)) {
        showPlayerStartHint("LOADING / G THEN SPACE", 1200);
        return true;
    }
    if (!player_->play()) {
        showPlayerStartHint("LOADING / SPACE TO PLAY", 1200);
        return true;
    }
    const TransportClockRuntimeSnapshot clock = transportClockRuntime().snapshot();
    if (playerState.tempoMode == SmfTempoMode::Project) {
        showPlayerStartHint(!isExternalClockSource(clock.source) ? "LOADING / JOINS NEXT BAR"
                      : clock.externalFollowEnabled ? "LOADING / PLAY MASTER"
                                                    : "LOADING / FOLLOW OFF",
                      1200);
    } else {
        constexpr const char* kNormal = "LOADING / WILL PLAY";
        const char* toast =
            GroovePuterUi::playerStartToast(snapshotCardputerUsbMidiStatus(), kNormal);
        UI::showToast(toast, toast == kNormal ? 900 : GroovePuterUi::kPlayerProblemToastMs);
    }
    return true;
}

bool SmfPlayerPage::togglePlayerTransport() {
    player_ = smfPlayerService();
    if (!player_) {
        UI::showToast("SMF player unavailable", 1200);
        return true;
    }

    const SmfPlayerSnapshot state = player_->snapshot();
    if (state.state == SmfPlayerState::Unloaded ||
        state.state == SmfPlayerState::Error) {
        // Nothing to toggle yet: Space plays the file under the cursor.
        char path[GroovePuterUi::MidiFileManager::kPathBytes]{};
        if (browserVisible_ && !performanceVisible_ &&
            GroovePuterUi::midiFileManager().selectedFilePath(path, sizeof(path))) {
            return loadMidiPath(path);
        }
        UI::showToast(browserVisible_ ? "SELECT A MIDI FILE" : "ENTER: CHOOSE A FILE", 900);
        return true;
    }

    const bool wasActive = smfStateIsActive(state.state);
    // While following MIDI IN the master owns Start/Stop. Once the file plays,
    // Space silences all of GroovePuter in place, like on every other page;
    // pausing would let the file fall out of step with the master.
    if (wasActive && externalClockOwnsTransport()) {
        UI::showToast(toggleFollowOutputMute(), 900);
        return true;
    }
    const TransportClockRuntimeSnapshot clock = transportClockRuntime().snapshot();
    if (!wasActive && waitsForGroovePuterStart(state)) {
        showPlayerStartHint("G START FIRST / THEN SPACE", 1100);
        return true;
    }
    if (state.state == SmfPlayerState::Loading) {
        // Kept behind the load. A second Space must not cancel the first.
        if (player_->play()) showPlayerStartHint("LOADING / WILL PLAY", 900);
        else UI::showToast(smfCommandBusyToast(player_), 900);
        return true;
    }
    // STARTING still reports Stopped while the player prepares its first block.
    // A queued toggle could then pause the file after it starts.
    const bool queued = wasActive ? player_->togglePlayPause() : player_->play();
    if (!queued) {
        UI::showToast(smfCommandBusyToast(player_), 800);
    } else if (wasActive) {
        UI::showToast("MIDI: PAUSE", 700);
    } else if (state.tempoMode == SmfTempoMode::Project) {
        // An armed file joins a running master on the next bar; only a
        // stopped master needs its own Play.
        showPlayerStartHint(isExternalClockSource(clock.source)
                          ? (!clock.externalFollowEnabled
                                 ? "MIDI ARMED / FOLLOW OFF"
                                 : (clock.externalRunning
                                        ? "MIDI: ARM NEXT BAR"
                                        : "MIDI ARMED / PLAY MASTER"))
                          : "MIDI: ARM NEXT BAR",
                      900);
    } else {
        constexpr const char* kNormal = "MIDI: PLAY";
        const char* toast =
            GroovePuterUi::playerStartToast(snapshotCardputerUsbMidiStatus(), kNormal);
        UI::showToast(toast, toast == kNormal ? 700 : GroovePuterUi::kPlayerProblemToastMs);
    }
    return true;
}

void SmfPlayerPage::toggleGrooveTransport() {
    TransportClockRuntime& clockRuntime = transportClockRuntime();
    if (isExternalClockSource(clockRuntime.source())) {
        const bool enabled = clockRuntime.toggleExternalFollowEnabled();
        if (enabled) showClockToast(clockRuntime.source(), " / FOLLOW ON", 1000);
        else UI::showToast("EXT FOLLOW OFF / STOP", 1000);
        return;
    }
    player_ = smfPlayerService();
    if (miniAcid_.isPlaying()) {
        bool playerPauseQueued = true;
        if (player_) {
            const SmfPlayerSnapshot state = player_->snapshot();
            if (state.tempoMode == SmfTempoMode::Project &&
                smfStateIsActive(state.state)) {
                playerPauseQueued = player_->pause();
            }
        }
        withAudioGuard([this]() { miniAcid_.stop(); });
        UI::showToast(playerPauseQueued
                          ? "GROOVE STOP / MIDI PAUSED"
                          : "GROOVE STOP / MIDI BUSY",
                      900);
    } else {
        withAudioGuard([this]() { miniAcid_.start(); });
        UI::showToast("GROOVE PLAY / SPACE MIDI", 900);
    }
}

bool SmfPlayerPage::handleEvent(UIEvent& event) {
    // Fn/Alt+digit is a page jump handled by the display; the page only takes plain keys.
    if (event.event_type != GROOVEPUTER_KEY_DOWN) return false;

    // Rename and delete confirmation own the keyboard, even during playback.
    if (browserDialogOpen()) {
        if (!event.alt && !event.ctrl && !event.meta) {
            GroovePuterUi::midiFileManager().handleEvent(event, nullptr, 0);
        }
        return true;
    }
    if (event.alt || event.ctrl || event.meta) return false;

    player_ = smfPlayerService();

    if (event.key == 'c' || event.key == 'C') {
        const TransportClockSource source = transportClockRuntime().toggleSource();
        const bool followOff = isExternalClockSource(source) &&
                               !transportClockRuntime().externalFollowEnabled();
        showClockToast(source, followOff ? " / FOLLOW OFF" : "", 1000);
        return true;
    }

    if (event.key == ' ') return togglePlayerTransport();
    if (event.key == 'g' || event.key == 'G') {
        toggleGrooveTransport();
        return true;
    }

    if (browserVisible_) {
        // A MIDI file and SD are optional for monitoring a live DAW route.
        // Never pass keys such as X through to a hidden file selection.
        if (event.key == 'd' || event.key == 'D') {
            performanceVisible_ = !performanceVisible_;
            return true;
        }
        if (performanceVisible_) {
            if (event.key == 27 || event.key == '\b') performanceVisible_ = false;
            return true;
        }
        char activatedPath[GroovePuterUi::MidiFileManager::kPathBytes]{};
        const auto result = GroovePuterUi::midiFileManager().handleEvent(
            event, activatedPath, sizeof(activatedPath));
        if (result == GroovePuterUi::MidiFileManager::EventResult::FileActivated) {
            return loadMidiPath(activatedPath);
        }
        if (result == GroovePuterUi::MidiFileManager::EventResult::CloseRequested) {
            if (player_) {
                const SmfPlayerSnapshot state = player_->snapshot();
                if (state.state != SmfPlayerState::Unloaded &&
                    state.state != SmfPlayerState::Error) {
                    browserVisible_ = false;
                    return true;
                }
            }
            return false;
        }
        if (result == GroovePuterUi::MidiFileManager::EventResult::Consumed) {
            return true;
        }
        if (event.key == 'm' || event.key == 'M') {
            if (player_) {
                const SmfPlayerSnapshot state = player_->snapshot();
                const bool queued = player_->toggleRouting();
                UI::showToast(queued
                                  ? (state.rawRouting ? "ROUTE: SEQTRAK SAFE" : "ROUTE: RAW")
                                  : smfCommandBusyToast(player_),
                              850);
            }
            return true;
        }
        if (event.key == 't' || event.key == 'T') {
            if (player_) {
                const SmfPlayerSnapshot state = player_->snapshot();
                const bool toProject = state.tempoMode == SmfTempoMode::Original;
                const bool queued = player_->toggleTempoMode();
                if (!queued) UI::showToast(smfCommandBusyToast(player_), 900);
                else if (toProject) showClockToast(transportClockRuntime().source(), " TEMPO", 900);
                else UI::showToast("TEMPO: FILE ORIGINAL", 900);
            }
            return true;
        }
        // Plain digits do not mute or jump while the browser is open.
        if (event.key >= '0' && event.key <= '9') return true;
        return false;
    }

    // Don't let unused MIDI slots fall through to the groovebox track mutes.
    if (event.key == '0') return true;
    if (!player_) return event.key >= '1' && event.key <= '9';
    if (event.key >= '1' && event.key <= '9') {
        const unsigned hotkeySlot =
            static_cast<unsigned>(event.key - '1');
        uint16_t trackIndex = 0;
        bool muted = false;
        if (toggleAudibleTrackHotkey(
                smfTrackInspectorState().snapshot(),
                static_cast<int>(hotkeySlot),
                &trackIndex,
                &muted)) {
            char toast[32];
            std::snprintf(toast, sizeof(toast),
                          "MIDI %u TRK %02u %s",
                          hotkeySlot + 1u,
                          static_cast<unsigned>(trackIndex + 1u),
                          muted ? "MUTED" : "ON");
            UI::showToast(toast, 700);
        } else {
            char toast[24];
            std::snprintf(toast, sizeof(toast),
                          "MIDI SLOT %u EMPTY",
                          hotkeySlot + 1u);
            UI::showToast(toast, 800);
        }
        return true;
    }

    if (event.key == 'u' || event.key == 'U') {
        muteMixerVisible_ = !muteMixerVisible_;
        if (muteMixerVisible_) {
            performanceVisible_ = false;
            channelInspectorVisible_ = false;
            selectAudibleTrackRelative(smfTrackInspectorState().snapshot(), 0);
        }
        return true;
    }

    if (muteMixerVisible_) {
        if (event.key == 'b' || event.key == 'B' || event.key == '\b') {
            muteMixerVisible_ = false;
            return true;
        }
        if (event.key == 'i' || event.key == 'I') {
            muteMixerVisible_ = false;
            channelInspectorVisible_ = true;
            channelInspectorScroll_ = 0;
            return true;
        }
        if (event.key == 'd' || event.key == 'D') {
            muteMixerVisible_ = false;
            performanceVisible_ = true;
            return true;
        }
        if (event.scancode == GROOVEPUTER_UP ||
            event.scancode == GROOVEPUTER_DOWN ||
            event.scancode == GROOVEPUTER_LEFT ||
            event.scancode == GROOVEPUTER_RIGHT) {
            int delta = 0;
            if (event.scancode == GROOVEPUTER_UP) delta = -1;
            else if (event.scancode == GROOVEPUTER_DOWN) delta = 1;
            else if (event.scancode == GROOVEPUTER_LEFT) delta = -6;
            else delta = 6;
            if (!selectAudibleTrackRelative(
                    smfTrackInspectorState().snapshot(), delta)) {
                UI::showToast("NO AUDIBLE MIDI TRACKS", 800);
            }
            return true;
        }
        const bool toggleRequested =
            event.key == 'k' || event.key == 'K' ||
            event.key == '\n' || event.key == '\r';
        if (toggleRequested) {
            if (smfTrackMuteState().toggleSelected()) {
                const SmfTrackMuteSnapshot tracks = smfTrackMuteState().snapshot();
                UI::showToast(tracks.selectedMuted()
                                  ? "TRACK MUTED"
                                  : "TRACK ON",
                              700);
            } else {
                UI::showToast("NO MIDI TRACKS", 800);
            }
            return true;
        }
        if (event.key == 'a' || event.key == 'A') {
            smfTrackMuteState().clear();
            UI::showToast("ALL MIDI TRACKS ON", 800);
            return true;
        }
        return true;
    }

    if (event.key == 'i' || event.key == 'I') {
        channelInspectorVisible_ = !channelInspectorVisible_;
        if (channelInspectorVisible_) {
            performanceVisible_ = false;
            muteMixerVisible_ = false;
            channelInspectorScroll_ = 0;
        }
        return true;
    }
    if (channelInspectorVisible_) {
        const SmfChannelInspectorSnapshot inspector = player_->channelInspector();
        constexpr int kVisibleRows = 6;
        const int maxScroll = std::max(
            0, static_cast<int>(inspector.usedChannelCount()) - kVisibleRows);
        if (event.scancode == GROOVEPUTER_UP) {
            channelInspectorScroll_ = std::max(0, channelInspectorScroll_ - 1);
            return true;
        }
        if (event.scancode == GROOVEPUTER_DOWN) {
            channelInspectorScroll_ = std::min(maxScroll, channelInspectorScroll_ + 1);
            return true;
        }
        if (event.scancode == GROOVEPUTER_LEFT ||
            event.scancode == GROOVEPUTER_RIGHT) {
            return true;
        }
    }

    if (event.scancode == GROOVEPUTER_LEFT) {
        player_->seekBars(event.ctrl ? -4 : -1);
        return true;
    }
    if (event.scancode == GROOVEPUTER_RIGHT) {
        player_->seekBars(event.ctrl ? 4 : 1);
        return true;
    }
    const SmfPlayerSnapshot state = player_->snapshot();
    if (event.scancode == GROOVEPUTER_UP ||
        event.scancode == GROOVEPUTER_DOWN) {
        const int deltaBpm = event.scancode == GROOVEPUTER_UP ? 1 : -1;
        if (state.tempoMode == SmfTempoMode::Project) {
            if (externalClockOwnsTransport()) {
                showClockToast(transportClockRuntime().source(), " BPM", 700);
            } else {
                withAudioGuard([this, deltaBpm]() {
                    const float targetBpm = std::max(
                        10.0f,
                        std::min(250.0f,
                                 miniAcid_.projectBpm() + static_cast<float>(deltaBpm)));
                    miniAcid_.setBpm(targetBpm);
                });
                UI::showToast("PROJECT BPM", 700);
            }
        } else {
            const bool queued = player_->adjustTempoBpm(deltaBpm);
            UI::showToast(queued ? "MIDI: BPM SET / PAUSE" : "MIDI PLAYER BUSY", 800);
        }
        return true;
    }
    if (event.key == 'o' || event.key == 'O') {
        if (state.tempoMode == SmfTempoMode::Project) {
            if (externalClockOwnsTransport())
                showClockToast(transportClockRuntime().source(), " BPM", 900);
            else
                UI::showToast("PROJECT BPM", 900);
        } else {
            const bool queued = player_->resetTempo();
            UI::showToast(queued ? "MIDI: TEMPO ORIGINAL" : "MIDI PLAYER BUSY", 800);
        }
        return true;
    }
    if (event.key == 't' || event.key == 'T') {
        const bool toProject = state.tempoMode == SmfTempoMode::Original;

        const bool modeQueued = player_->toggleTempoMode();
        if (!modeQueued) {
            UI::showToast("MIDI PLAYER BUSY", 900);
        } else if (toProject) {
            const auto source = transportClockRuntime().source();
            if (isExternalClockSource(source)) {
                showClockToast(source, transportClockRuntime().externalFollowEnabled()
                    ? ": SPACE ARM / PLAY MASTER" : " / FOLLOW OFF", 1000);
            } else {
                UI::showToast(miniAcid_.isPlaying()
                                  ? "GP MASTER: ARM NEXT BAR"
                                  : "GP MASTER: G START FIRST",
                              1000);
            }
        } else {
            UI::showToast("FILE TEMPO / ORIGINAL", 1000);
        }
        return true;
    }
    if (event.key == 'k' || event.key == 'K') {
        if (smfTrackMuteState().toggleSelected()) {
            const SmfTrackMuteSnapshot tracks = smfTrackMuteState().snapshot();
            UI::showToast(tracks.selectedMuted()
                              ? "TRACK MUTED"
                              : "TRACK ON",
                          700);
        } else {
            UI::showToast("NO MIDI TRACKS", 900);
        }
        return true;
    }
    if (event.key == 'v' || event.key == 'V') {
        const bool queued = player_->cycleVelocityBoost();
        UI::showToast(queued ? "MIDI: VELOCITY BOOST" : "MIDI PLAYER BUSY", 800);
        return true;
    }
    if (event.key == 'r' || event.key == 'R') {
        const bool queued = player_->restart(SmfPlayerRestartOrigin::MusicStart);
        const bool external = isExternalClockSource(transportClockRuntime().source());
        UI::showToast(queued
                          ? (state.tempoMode == SmfTempoMode::Project && !miniAcid_.isPlaying()
                                 ? (external
                                        ? "MIDI RESTART ARMED - PLAY MASTER"
                                        : "MIDI RESTART ARMED - G START")
                                 : "MIDI: RESTART")
                          : "MIDI PLAYER BUSY",
                      900);
        return true;
    }
    if (event.key == 'd' || event.key == 'D') {
        performanceVisible_ = !performanceVisible_;
        if (performanceVisible_) {
            channelInspectorVisible_ = false;
            muteMixerVisible_ = false;
        }
        return true;
    }
    if (event.key == 'x' || event.key == 'X') {
        const bool queued = player_->panic();
        UI::showToast(queued ? "MIDI PANIC / PAUSE" : "PANIC QUEUE BUSY", 900);
        return true;
    }
    // Enter plays, like on a file. It never stops the music or hides the player.
    if (event.key == '\n' || event.key == '\r') {
        if (state.state == SmfPlayerState::Unloaded ||
            state.state == SmfPlayerState::Error) openBrowser();
        else if (smfStateIsActive(state.state)) UI::showToast("SPACE: PAUSE  B: FILES", 900);
        else return togglePlayerTransport();
        return true;
    }
    if (event.key == 'b' || event.key == 'B' || event.key == '\b') {
        openBrowser();
        return true;
    }
    // Loop: L cycles OFF -> SONG -> A-B; S or A marks A (start), E marks B
    // (end, and loops A-B). [ and ] stay global page navigation.
    if (event.key == 'l' || event.key == 'L') {
        handleSmfLoopKey(*player_, state, SmfLoopKey::CycleMode);
        return true;
    }
    if (event.key == 's' || event.key == 'S' || event.key == 'a' || event.key == 'A') {
        handleSmfLoopKey(*player_, state, SmfLoopKey::MarkStart);
        return true;
    }
    if (event.key == 'e' || event.key == 'E') {
        handleSmfLoopKey(*player_, state, SmfLoopKey::MarkEnd);
        return true;
    }
    if (event.key == 'm' || event.key == 'M') {
        const bool queued = player_->toggleRouting();
        UI::showToast(queued
                          ? (state.rawRouting ? "ROUTE: SEQTRAK SAFE" : "ROUTE: RAW")
                          : "MIDI PLAYER BUSY",
                      850);
        return true;
    }
    return false;
}

void SmfPlayerPage::drawHeader(IGfx& gfx) {
    UI::drawStandardHeader(gfx, miniAcid_, muteMixerVisible_
        ? "MIDI MUTES"
        : (channelInspectorVisible_
            ? "MIDI CHANNELS"
            : (performanceVisible_ ? "MIDI PERF" : "MIDI PLAYER")));
}

void SmfPlayerPage::drawContent(IGfx& gfx) {
    LayoutManager::clearContent(gfx);
    if (browserVisible_ && performanceVisible_) drawPerformance(gfx);
    else if (browserVisible_) drawBrowser(gfx);
    else if (muteMixerVisible_) drawMuteMixer(gfx);
    else if (channelInspectorVisible_) drawChannelInspector(gfx);
    else if (performanceVisible_) drawPerformance(gfx);
    else drawNowPlaying(gfx);
}

void SmfPlayerPage::drawBrowser(IGfx& gfx) {
    UI::publishPanel(UI::Panel::MidiFiles);
    UI::publishShellFeelOverlay(false);
    const auto& files = GroovePuterUi::midiFileManager();
    using Mode = GroovePuterUi::MidiFileManager::Mode;
    if (files.mode() == Mode::ConfirmDelete) {
        UI::publishShellInfo("Y/N CHOOSE", "ENT OK  ESC CANCEL");
    } else if (files.mode() == Mode::Rename) {
        UI::publishShellInfo("TYPE NAME", "BKSP ERASE");
    } else if (!files.storageReady() || !files.entryCount()) {
        UI::publishShellInfo("D HEALTH  F REFRESH", "ESC BACK");
    } else if (!files.selectionIsFile()) {
        UI::publishShellInfo("ENT OPEN  D HEALTH", "F REFRESH  ESC BACK");
    } else {
        UI::publishShellInfo("ENT PLAY  D HEALTH", "R NAME  X DEL");
    }
    const Rect midiBrowserBounds(Layout::CONTENT.x, Layout::CONTENT.y,
                                 Layout::CONTENT.w, Layout::CONTENT.h);
    GroovePuterUi::midiFileManager().draw(gfx, midiBrowserBounds, "PLAYER");
}

namespace {
const char* playerUsbState(const CardputerUsbMidiStatusSnapshot& usb) {
    if (!usb.usbOutputEnabled) return "OFF";
    if (!usb.registered || !usb.mounted) return "WAIT";
    if (usb.suspended) return "SLEEP";
    return usb.stalled ? "BLOCKED" : "READY";
}

const char* playerSpaceHint(const SmfPlayerSnapshot& state, bool groovePlaying) {
    if (smfStateIsActive(state.state)) {
        if (externalClockOwnsTransport())
            return followOutputSilenced() ? "SPC SOUND  B FILES" : "SPC MUTE  B FILES";
        return "SPC PAUSE  B FILES";
    }
    if (state.tempoMode == SmfTempoMode::Project) {
        if (isExternalClockSource(transportClockRuntime().source())) {
            if (!externalClockOwnsTransport()) return "G FOLLOW  B FILES";
        } else if (!groovePlaying) {
            return "G START  B FILES";
        }
        return "SPC ARM  B FILES";
    }
    return "SPC PLAY  B FILES";
}
}  // namespace

void SmfPlayerPage::drawNowPlaying(IGfx& gfx) {
    player_ = smfPlayerService();
    const SmfPlayerSnapshot state = player_ ? player_->snapshot() : SmfPlayerSnapshot{};
    const SmfTrackMuteSnapshot tracks = smfTrackMuteState().snapshot();
    const bool playing = state.state == SmfPlayerState::Playing;
    const bool error = state.state == SmfPlayerState::Error;
    const bool groovePlaying = miniAcid_.isPlaying();
    UI::publishPanel(UI::Panel::MidiPlayer);
    UI::publishShellFeelOverlay(false);

    const auto style = UI::arrangementStyle();
    const auto& body = Layout::CONTENT;
    gfx.fillRect(body.x, body.y, body.w, body.h, style.background);
    const int left = body.x + 4;
    const int right = body.x + body.w - 4;
    const int top = body.y;
    // During a new load the service may still carry the old filename and bar.
    if (error || state.state == SmfPlayerState::Loading || state.state == SmfPlayerState::Unloaded) {
        UI::publishShellInfo("B FILES", "D STATS");
        const char* title = error ? "MIDI ERROR" :
            state.state == SmfPlayerState::Loading ? "LOADING MIDI" : "SELECT MIDI FILE";
        gfx.setTextColor(error ? COLOR_DANGER : style.ink);
        gfx.drawText(left, top + 29, title);
        gfx.setTextColor(style.text);
        Widgets::drawClippedText(gfx, left, top + 45, right - left, state.message);
        midiWaveEnvelope_ = 0;
        return;
    }
    UI::publishShellInfo(playerSpaceHint(state, groovePlaying), "U TRACKS  L LOOP");
    char line[64];
    auto row = [&](int y, const char* label, IGfxColor color,
                   const char* value, IGfxColor valueColor) {
        const int rx = right - gfx.textWidth(value);
        gfx.setTextColor(color);
        Widgets::drawClippedText(gfx, left, top + y, rx - left - 5, label);
        gfx.setTextColor(valueColor);
        gfx.drawText(rx, top + y, value);
    };

    // The filename stays in the same place across play, pause and stop.
    if (playing) {
        for (int i = 0; i < 5; ++i)
            gfx.drawLine(left + i, top + 3 + i, left + i, top + 11 - i, style.cursor);
    } else if (state.state == SmfPlayerState::Paused) {
        for (int i : {0, 4}) gfx.fillRect(left + i, top + 4, 2, 7, style.cursor);
    } else {
        gfx.fillRect(left, top + 4, 7, 7, style.secondary);
    }
    gfx.setTextColor(style.text);
    Widgets::drawClippedFilename(gfx, left + 12, top + 4, right - left - 12,
                                 state.filename[0] ? state.filename : "SELECT MIDI FILE");

    char loop[32];
    if (state.loopMode == SmfLoopMode::Section) {
        std::snprintf(loop, sizeof(loop), "A-B %lu-%lu",
                      static_cast<unsigned long>(state.loopStartBar),
                      static_cast<unsigned long>(state.loopEndBar));
    } else if (state.loopMode == SmfLoopMode::Off && state.loopStartBar) {
        std::snprintf(loop, sizeof(loop), "OFF  A %lu  E END",
                      static_cast<unsigned long>(state.loopStartBar));
    } else {
        std::snprintf(loop, sizeof(loop), "%s",
                      state.loopMode == SmfLoopMode::Song ? "LOOP SONG" : "LOOP OFF");
    }
    const uint32_t total = std::max<uint32_t>(1u, state.endTick);
    const uint32_t current = std::min(state.currentTick, total);
    const unsigned percent = static_cast<unsigned>((static_cast<uint64_t>(current) * 100u) / total);
    std::snprintf(line, sizeof(line), "BAR %lu.%u / %lu   %u%%",
                  static_cast<unsigned long>(state.bar), static_cast<unsigned>(state.beat),
                  static_cast<unsigned long>(state.totalBars), percent);
    row(17, line, style.ink, loop,
        state.loopMode == SmfLoopMode::Off ? style.secondary : style.cursor);

    const auto out = snapshotCardputerUsbMidiStatus();
    const char* problem = GroovePuterUi::playerOutputProblem(out);

    // Notes drive the trace. Tick position has a separate one-pixel rail,
    // so a silent passage still shows progress without implying an audio signal.
    const Rect wave(left, top + 28, right - left, 15);
    if (problem) {
        // Nothing leaves the device: a moving trace would look like sound.
        midiWaveEnvelope_ = 0;
        lastMidiVisualPulse_ = state.midiVisual.pulseCounter;
        gfx.drawLine(wave.x, wave.y + wave.h / 2, right - 1, wave.y + wave.h / 2, style.rule);
    } else {
        drawMidiWaveOverlay(gfx, state, wave, style.ink);
    }
    const int y = wave.y + wave.h + 4;
    const int head = left + static_cast<int>((uint64_t(current) * (wave.w - 1)) / total);
    gfx.drawLine(left, y, right - 1, y, style.rule);
    gfx.drawLine(left, y, head, y, style.cursor);
    gfx.fillRect(std::clamp(head - 1, left, right - 3), y - 2, 3, 5, style.cursor);

    const TrackSummary summary =
        drawTrackStrip(gfx, left, top + 52, right, state.rawRouting);
    if (summary.selected >= 0) {
        // The same number as the tile and the key, not the track in the file.
        std::snprintf(line, sizeof(line), "TRK %d/%d %s  VEL +%u",
                      summary.selected + 1, summary.audible,
                      tracks.selectedMuted() ? "MUTE" : "ON",
                      static_cast<unsigned>(state.velocityBoost));
    } else {
        std::snprintf(line, sizeof(line), "VEL +%u", static_cast<unsigned>(state.velocityBoost));
    }
    row(68, line, tracks.selectedMuted() ? style.warning : style.text,
        state.rawRouting ? "M RAW" : "M SEQTRAK", style.ink);

    // One line answers "why do I hear nothing", the most serious reason first.
    constexpr int kStatusY = 81;
    const bool usbBlocked = std::strncmp(state.message, "USB MIDI BLOCKED", 16) == 0;
    const bool startRefused = std::strcmp(state.message, kSmfRoutesMissing) == 0;
    const char* notice = problem == GroovePuterUi::kPlayerMidiDisabled ? problem
        : usbBlocked || startRefused ? state.message
        : followOutputSilenced() ? "GP MUTED"
        : problem ? problem
        : (state.state == SmfPlayerState::Armed && state.message[0]) ||
              std::strcmp(state.message, kSmfStarting) == 0 ? state.message
        : nullptr;
    if (notice) {
        gfx.setTextColor(notice == problem || usbBlocked || startRefused ? COLOR_DANGER
                                                                         : style.warning);
        Widgets::drawClippedText(gfx, left, top + kStatusY, right - left, notice);
        return;
    }
    IGfxColor statusColor = style.secondary;
    if (GroovePuterUi::playerDinOnlyByChance(out)) {
        std::snprintf(line, sizeof(line), "NO USB. SOUND ONLY ON DIN");
        statusColor = style.warning;
    } else if (state.tempoMode == SmfTempoMode::Project) {
        const auto clock = transportClockRuntime().snapshot();
        if (isExternalClockSource(clock.source)) {
            std::snprintf(line, sizeof(line), "%s: %s", transportClockSourceName(clock.source),
                          clock.externalFollowEnabled
                              ? externalClockLockStateName(clock.externalState) : "FOLLOW OFF");
        } else {
            std::snprintf(line, sizeof(line), out.usbOutputEnabled
                              ? "GP MASTER: %s > USB CLOCK" : "GP MASTER: %s > DIN CLOCK",
                          groovePlaying ? "RUN" : "STOP");
        }
    } else if (summary.partial && !summary.unrouted) {
        std::snprintf(line, sizeof(line), "SOME CHANNELS: NO OUTPUT");
        statusColor = style.warning;
    } else if (summary.unrouted) {
        std::snprintf(line, sizeof(line), "%d OF %d TRACKS: NO OUTPUT",
                      summary.unrouted, summary.audible);
        statusColor = style.warning;
    } else if (state.tempoScalePermille != 1000u) {
        std::snprintf(line, sizeof(line), "O RESET TO %u.%u BPM",
                      state.originalBpmX10 / 10u, state.originalBpmX10 % 10u);
    } else if (state.state == SmfPlayerState::Paused && state.message[0]) {
        std::snprintf(line, sizeof(line), "%s", state.message);
    } else {
        std::snprintf(line, sizeof(line), "T USE PROJECT BPM");
    }
    row(kStatusY, line, statusColor, GroovePuterUi::playerOutputLabel(out), style.secondary);
}

SmfPlayerPageBase::TrackSummary SmfPlayerPage::drawTrackStrip(
        IGfx& gfx, int x, int y, int right, bool rawRouting) {
    const SmfTrackInspectorSnapshot inspector = smfTrackInspectorState().snapshot();
    const SmfTrackMuteSnapshot mute = smfTrackMuteState().snapshot();
    const SmfTrackOutputRouteSnapshot routes =
        smfTrackOutputRouteState().snapshot(inspector.trackCount);
    uint16_t audible[kSmfTrackInspectorMaxTracks]{};
    TrackSummary summary;
    summary.audible = collectAudibleTracks(
        inspector, audible, static_cast<int>(kSmfTrackInspectorMaxTracks));
    summary.selected = audibleTrackPosition(audible, summary.audible, mute.selectedTrack);

    constexpr int kHotkeys = 9;
    constexpr int kTileH = 11;
    const auto style = UI::arrangementStyle();
    const int shown = std::min(summary.audible, kHotkeys);
    char more[8]{};
    if (summary.audible > kHotkeys)
        std::snprintf(more, sizeof(more), "+%d", summary.audible - kHotkeys);
    const int pitch = (right - x - (more[0] ? gfx.textWidth(more) + 3 : 0)) / kHotkeys;
    for (int i = 0; i < summary.audible; ++i) {
        const uint16_t track = audible[i];
        const SmfTrackReach reach = smfTrackReach(rawRouting, inspector.tracks[track],
                                                  routes.destinationFor(track));
        const bool silent = reach == SmfTrackReach::None;
        summary.unrouted += silent;
        summary.partial += reach == SmfTrackReach::Part;
        if (i >= shown) continue;
        const int left = x + i * pitch;
        const int w = pitch - 2;
        const bool muted = trackMuted(mute, track);
        const bool sounding = !muted && !silent;
        const IGfxColor edge = silent ? style.warning : sounding ? style.ink : style.secondary;
        if (sounding) gfx.fillRect(left, y, w, kTileH, edge);
        else gfx.drawRect(left, y, w, kTileH, edge);
        const char number[2] = {static_cast<char>('1' + i), '\0'};
        gfx.setTextColor(sounding ? style.background : edge);
        gfx.drawText(left + (w - gfx.textWidth(number)) / 2, y + 2, number);
        if (silent) gfx.drawLine(left + 2, y + kTileH / 2, left + w - 3, y + kTileH / 2, edge);
        if (i == summary.selected)
            gfx.fillRect(left, y + kTileH + 1, w, 2, style.cursor);
    }
    if (more[0]) {
        gfx.setTextColor(style.secondary);
        gfx.drawText(right - gfx.textWidth(more), y + 2, more);
    }
    return summary;
}

void SmfPlayerPage::drawMuteMixer(IGfx& gfx) {
    UI::publishPanel(UI::Panel::MidiTracks);
    UI::publishShellFeelOverlay(false);
    UI::publishShellInfo("ENT MUTE  A ALL ON", "H ROUTES  U BACK");
    player_ = smfPlayerService();
    const bool rawRouting = player_ && player_->snapshot().rawRouting;
    const SmfTrackMuteSnapshot mute = smfTrackMuteState().snapshot();
    const SmfTrackInspectorSnapshot inspector = smfTrackInspectorState().snapshot();
    const SmfTrackOutputRouteSnapshot routes =
        smfTrackOutputRouteState().snapshot(inspector.trackCount);
    uint16_t audible[kSmfTrackInspectorMaxTracks]{};
    const int audibleCount = collectAudibleTracks(
        inspector,
        audible,
        static_cast<int>(kSmfTrackInspectorMaxTracks));
    char line[64];

    gfx.setTextColor(MusicVisuals::accentForStyle());
    std::snprintf(line, sizeof(line), "MUTED %u / %u",
                  mutedAudibleTrackCount(mute, inspector),
                  static_cast<unsigned>(audibleCount));
    gfx.drawText(Layout::COL_1, LayoutManager::lineY(0), line);

    if (audibleCount == 0) {
        gfx.setTextColor(COLOR_LABEL);
        gfx.drawText(Layout::COL_1, LayoutManager::lineY(2), "NO AUDIBLE MIDI TRACKS");
        gfx.drawText(Layout::COL_1, LayoutManager::lineY(3), "TEMPO-ONLY TRACKS ARE HIDDEN");
        return;
    }

    constexpr int kVisibleRows = 6;
    int selectedPosition = audibleTrackPosition(
        audible,
        audibleCount,
        mute.selectedTrack);
    if (selectedPosition < 0) selectedPosition = 0;
    int start = selectedPosition - 2;
    start = std::max(
        0,
        std::min(start, std::max(0, audibleCount - kVisibleRows)));

    for (int row = 0; row < kVisibleRows; ++row) {
        const int visibleIndex = start + row;
        if (visibleIndex >= audibleCount) break;
        const uint16_t trackIndex = audible[visibleIndex];
        const SmfTrackInfoSnapshot& info = inspector.tracks[trackIndex];
        const bool selectedRow = visibleIndex == selectedPosition;
        const bool muted = trackMuted(mute, trackIndex);
        const char hotkey = visibleIndex < 9
            ? static_cast<char>('1' + visibleIndex)
            : ' ';
        const int y = LayoutManager::lineY(row + 1);

        if (selectedRow) {
            gfx.fillRect(Layout::COL_1 - 2, y - 1,
                         Layout::CONTENT.w - 10, 11, COLOR_PANEL);
        }

        char fallback[kSmfTrackNameBytes]{};
        std::snprintf(fallback, sizeof(fallback), "TRACK %02u",
                      static_cast<unsigned>(trackIndex + 1u));
        const char* name = info.hasName() ? info.name : fallback;
        char channel[5]{};
        // Where the notes go. OFF: they never leave the device, muted or not.
        char destination[8]{};
        const SmfEffectiveRoute route =
            effectiveSmfTrackRoute(rawRouting, &info, routes.destinationFor(trackIndex));
        formatEffectiveSmfRoute(route, destination, sizeof(destination));
        formatTrackChannel(info, channel, sizeof(channel));
        std::snprintf(line, sizeof(line), "%c%c%02u %-3s %-15.15s %-3s",
                      hotkey,
                      selectedRow ? '>' : ' ',
                      static_cast<unsigned>(trackIndex + 1u),
                      muted ? "MUT" : "ON",
                      name,
                      channel);
        gfx.setTextColor(muted
                             ? COLOR_WARN
                             : (selectedRow
                                  ? MusicVisuals::accentForStyle()
                                  : COLOR_TEXT));
        gfx.drawText(Layout::COL_1, y, line);
        const bool silent = smfTrackReach(rawRouting, info, routes.destinationFor(trackIndex)) ==
                            SmfTrackReach::None;
        if (silent) gfx.setTextColor(COLOR_DANGER);
        gfx.drawText(Layout::CONTENT.w - 12 - gfx.textWidth(destination), y, destination);
    }
}

void SmfPlayerPage::drawMidiWaveOverlay(
        IGfx& gfx,
        const SmfPlayerSnapshot& state,
        const Rect& region,
        IGfxColor color) {
    const SmfMidiVisualSnapshot& visual = state.midiVisual;
    if (visual.epoch != lastMidiVisualEpoch_) {
        lastMidiVisualEpoch_ = visual.epoch;
        lastMidiVisualPulse_ = visual.pulseCounter;
        midiWaveEnvelope_ = 0;
        midiWavePhase_ = 0;
    } else if (state.state == SmfPlayerState::Playing &&
               visual.pulseCounter != lastMidiVisualPulse_) {
        lastMidiVisualPulse_ = visual.pulseCounter;
        // Fast attack: even a quiet accepted NoteOn must visibly move the
        // progress waveform. Velocity still controls the remaining range.
        midiWaveEnvelope_ = std::max<uint8_t>(64, visual.velocity);
        midiWavePhase_ = static_cast<uint16_t>(
            midiWavePhase_ + visual.note * 3u + visual.channel * 11u + 7u);
    } else if (midiWaveEnvelope_ > 0) {
        midiWaveEnvelope_ = midiWaveEnvelope_ > 5u
            ? static_cast<uint8_t>(midiWaveEnvelope_ - 5u)
            : 0u;
    }

    const int midY = region.y + region.h / 2;
    gfx.drawLine(region.x, midY, region.x + region.w - 1, midY, UI::arrangementStyle().rule);
    if (midiWaveEnvelope_ == 0 || region.w < 3 || region.h < 3) return;

    const int maxAmplitude = std::max(1, region.h / 2);
    const int amplitude = std::min(
        maxAmplitude,
        1 + ((maxAmplitude - 1) * static_cast<int>(midiWaveEnvelope_) + 63) / 127);
    const int cycles = 2 + static_cast<int>(visual.note % 7u);
    int previousX = region.x;
    int previousY = midY;
    constexpr int kPoints = 32;
    for (int point = 1; point < kPoints; ++point) {
        const int x = region.x + (point * (region.w - 1)) / (kPoints - 1);
        const int phase = static_cast<int>(
            (midiWavePhase_ + point * cycles * 4u) & 63u);
        const int triangle = phase < 32 ? phase - 16 : 48 - phase;
        const int accent = ((point + static_cast<int>(visual.pulseCounter)) & 7) == 0
            ? (visual.velocity > 96 ? 5 : 2)
            : 0;
        const int y = std::clamp(midY - ((triangle + accent) * amplitude) / 16,
                                 region.y, region.y + region.h - 1);
        gfx.drawLine(previousX, previousY, x, y, color);
        previousX = x;
        previousY = y;
    }
    midiWavePhase_ = static_cast<uint16_t>(midiWavePhase_ + 3u + cycles);
}

void SmfPlayerPage::drawChannelInspector(IGfx& gfx) {
    UI::publishPanel(UI::Panel::MidiChannels);
    UI::publishShellFeelOverlay(false);
    UI::publishShellInfo("UP/DN SCROLL", "I PLAYER  U TRACKS");
    player_ = smfPlayerService();
    const SmfPlayerSnapshot state = player_ ? player_->snapshot() : SmfPlayerSnapshot{};
    const SmfChannelInspectorSnapshot inspector = player_
        ? player_->channelInspector()
        : SmfChannelInspectorSnapshot{};

    char line[64];
    gfx.setTextColor(MusicVisuals::accentForStyle());
    std::snprintf(line, sizeof(line), "F%u PPQN %u TRK %u USED %u",
                  static_cast<unsigned>(inspector.format),
                  static_cast<unsigned>(inspector.division),
                  static_cast<unsigned>(inspector.trackCount),
                  static_cast<unsigned>(inspector.usedChannelCount()));
    gfx.drawText(Layout::COL_1, LayoutManager::lineY(0), line);

    uint8_t used[kSmfMidiChannelCount]{};
    int usedCount = 0;
    for (uint8_t channel = 0; channel < kSmfMidiChannelCount; ++channel) {
        if ((inspector.usedChannelMask & (1u << channel)) != 0) {
            used[usedCount++] = channel;
        }
    }

    constexpr int kVisibleRows = 6;
    const int maxScroll = std::max(0, usedCount - kVisibleRows);
    channelInspectorScroll_ = std::max(0, std::min(channelInspectorScroll_, maxScroll));

    if (usedCount == 0) {
        gfx.setTextColor(COLOR_LABEL);
        gfx.drawText(Layout::COL_1, LayoutManager::lineY(2), "NO NOTE OR PROGRAM CHANNELS");
        gfx.drawText(Layout::COL_1, LayoutManager::lineY(3), "LOAD A MIDI FILE FIRST");
        return;
    }

    for (int row = 0; row < kVisibleRows; ++row) {
        const int index = channelInspectorScroll_ + row;
        if (index >= usedCount) break;
        const uint8_t channel = used[index];
        const SmfChannelInfo& info = inspector.channels[channel];

        char low[5] = "--";
        char high[5] = "--";
        if (info.hasNotes()) {
            formatMidiNote(info.minNote, low, sizeof(low));
            formatMidiNote(info.maxNote, high, sizeof(high));
        }
        char program[6] = "P---";
        if (info.hasProgramChange) {
            std::snprintf(program, sizeof(program), "P%03u",
                          static_cast<unsigned>(info.firstProgram));
        }
        const unsigned shownNotes = static_cast<unsigned>(
            info.noteCount > 9999u ? 9999u : info.noteCount);
        const unsigned shownPoly = static_cast<unsigned>(
            info.maxPolyphony > 99u ? 99u : info.maxPolyphony);
        std::snprintf(line, sizeof(line),
                      "C%02u N%04u %-3s-%-3s V%03u X%02u %s %-3s",
                      static_cast<unsigned>(channel + 1u),
                      shownNotes,
                      low,
                      high,
                      static_cast<unsigned>(info.averageVelocity()),
                      shownPoly,
                      program,
                      inspectorRouteLabel(state.rawRouting, channel));
        gfx.setTextColor(info.likelyDrums
                             ? MusicVisuals::accentForStyle()
                             : COLOR_TEXT);
        gfx.drawText(Layout::COL_1, LayoutManager::lineY(row + 1), line);
    }
}

void SmfPlayerPage::drawPerformance(IGfx& gfx) {
    player_ = smfPlayerService();
    const SmfPlayerSnapshot state = player_ ? player_->snapshot() : SmfPlayerSnapshot{};
    const SmfPlayerPerformanceSnapshot& perf = state.performance;
    const auto usb = snapshotCardputerUsbMidiStatus();
    const auto p = UI::arrangementStyle();
    const auto& r = Layout::CONTENT;
    gfx.fillRect(r.x, r.y, r.w, r.h, p.background);
    UI::publishPanel(UI::Panel::MidiStats);
    UI::publishShellFeelOverlay(false);
    char line[64];
    const auto clock = transportClockRuntime().snapshot();
    const char* profile = deviceProfileDescriptor(midiDeviceProfileRuntime().profile()).shortName;
    const bool external = isExternalClockSource(clock.source);
    const char* source = !external ? "INT" :
        clock.source == TransportClockSource::DinExternal ? "DIN " : "USB ";
    std::snprintf(line, sizeof(line), "%s  CLK %s%s", profile, source,
                  !external ? "" : (clock.externalFollowEnabled
                      ? externalClockLockStateName(clock.externalState) : "OFF"));
    UI::publishShellInfo(browserVisible_ ? "D FILES" : "D PLAYER", line);
    int y = r.y + 2;
    auto print = [&](IGfxColor color, const char* format, auto... values) {
        std::snprintf(line, sizeof(line), format, values...);
        gfx.setTextColor(color);
        Widgets::drawClippedText(gfx, r.x + 4, y, r.w - 8, line);
        y += 9;  // Ten 8px rows fit inside CONTENT, above the performance strip.
    };
    char depth[12] = "--";
    if (perf.minQueueDepth >= 0)
        std::snprintf(depth, sizeof(depth), "%d", static_cast<int>(perf.minQueueDepth));
    // USB is observable. DIN OPEN reports only the local driver and selected
    // route. Each counter pair fits even after a long session.
    const bool midiEnabled = GroovePuterUi::playerMidiEnabled();
    if (midiEnabled) {
        print((usb.usbOutputEnabled && usb.stalled) || (usb.dinOutputEnabled && !usb.dinOpen)
                  ? COLOR_DANGER : p.ink,
              "USB %s M%u  DIN %s  Q%u", playerUsbState(usb), usb.mounted,
              usb.dinStatus(), usb.queuedSmfEvents);
    } else {
        print(COLOR_DANGER, "%s", GroovePuterUi::kPlayerMidiDisabled);
    }
    print(p.text, "USB TX %lu  RX %lu", (unsigned long)usb.txAccepted, (unsigned long)usb.rxPackets);
    print(perf.minQueueDepth >= 0 && perf.minQueueDepth <= 2 ? COLOR_DANGER : p.text,
          "REJECT %lu  QMIN %s/%u", (unsigned long)usb.txRejected, depth, perf.queueFillLimit);
    print(p.text, "BUSY %lu  STALL %lu",
          (unsigned long)usb.txRejectedEndpointBusy, (unsigned long)usb.txRejectedEndpointStalled);
    print(p.text, "OTHER PORT IGNORED %lu", static_cast<unsigned long>(usb.externalRxOtherPortIgnored));
    if (state.state == SmfPlayerState::Unloaded) {
        if (!midiEnabled) {
            print(p.ink, "PROJECT > MIDI > EXTERNAL MIDI");
            print(p.text, "1 SELECT INT + MIDI");
            print(p.text, "2 ENTER TO SAVE");
            print(p.text, "3 REBOOT");
            return;
        }
        print(p.ink, "DIN OPEN = LOCAL PORT ONLY");
        print(p.text, "STUCK NOTES?");
        print(p.text, "1 RECONNECT CABLE");
        print(p.text, "2 PROJECT > MIDI > MIDI OUT");
        print(p.text, "3 ALT+SPACE PANIC");
        return;
    }
    print(p.ink, "2S %u TRK  %u B/TRK  %s", perf.trackCount, perf.cacheBytesPerTrack,
          state.tempoMode == SmfTempoMode::Project ? "PROJECT" : "FILE");
    print(p.text, "READ %lu  SEEK %lu", (unsigned long)perf.reads, (unsigned long)perf.seeks);
    print(p.text, "%lu B  MAX %lu US", (unsigned long)perf.bytes, (unsigned long)perf.maxReadMicros);
    print(p.text, "SCHED %lu  QUEUED %lu", (unsigned long)perf.scheduleCalls, (unsigned long)perf.queuedEvents);
    print(p.text, "MAX %lu US  AHEAD %u MS", (unsigned long)perf.maxScheduleMicros, perf.lookaheadMs);
}

void SmfPlayerPage::drawFooter(IGfx& gfx) {
    const bool external = isExternalClockSource(transportClockRuntime().source());
    if (browserVisible_) {
        UI::drawStandardFooter(gfx, "[ENT]OPEN R:NAME [X]DEL",
                               external ? "F:REFRESH C:MSTR G:FOLLOW"
                                         : "F:REFRESH C:MSTR T:TEMPO");
    } else if (muteMixerVisible_) {
        UI::drawStandardFooter(gfx, "[U/D]SELECT [L/R]PAGE",
                               "1-9:HOT [ENT]SEL A:ALLON");
    } else if (channelInspectorVisible_) {
        UI::drawStandardFooter(gfx, "[U/D]SCROLL I:PLAYER",
                               "U:MUTES D:PERF B Files");
    } else if (performanceVisible_) {
        UI::drawStandardFooter(gfx, "D:PLAYER B Files I:CHANNELS",
                               external ? "U:MUTES G:FOLLOW T:TEMPO"
                                         : "U:MUTES [SPC]MIDI T:TEMPO");
    } else {
        UI::drawStandardFooter(gfx,
                               external ? "[SPC]MIDI G:FOLLOW C:MSTR"
                                         : "[SPC]MIDI C:MSTR R RESTART",
                               "1-9:MUTE U:TABLE I:INFO");
    }
}
