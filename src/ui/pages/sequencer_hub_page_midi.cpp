#define GROOVEPUTER_SEQUENCER_HUB_WRAPPER_CONSUMER 1
#include "sequencer_hub_page.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>

#include "../arrangement_style.h"
#include "src/phrase/runtime_synth_events.h"
#include "../player_hub_navigation.h"
#include "../ui_common.h"
#include "../ui_input.h"
#include "smf_loop_keys.h"
#include "synth_sequencer_page.h"
#include "src/state/generation_shape_state.h"
#include "src/state/phrase_generation_request_state.h"
#include "src/midi/smf_effective_route.h"
#include "src/midi/smf_player_service.h"
#include "src/midi/smf_session_generation.h"
#include "src/midi/smf_structural_inspector.h"
#include "src/midi/smf_track_inspector.h"
#include "src/midi/smf_track_level.h"
#include "src/midi/smf_track_mute.h"
#include "src/midi/smf_track_output_route.h"
#include "src/midi/transport_clock_runtime.h"

namespace {
using namespace GroovePuterMidi;
constexpr uint8_t kVisibleMidiRows = 5u;

struct HubMidiProjection {
    SmfStructuralInspectorSnapshot layers{};
    SmfTrackInspectorSnapshot tracks{};
    SmfTrackMuteSnapshot mute{};
    SmfTrackOutputRouteSnapshot routes{};
    uint32_t generation{0};

    bool ready() const {
        return smfSnapshotGenerationsMatch(
                   generation,
                   layers.generation,
                   tracks.generation,
                   mute.generation) &&
               routes.generation == generation;
    }
};

struct HubMidiSoloState {
    uint32_t generation{0};
    uint16_t track{0};
    uint64_t restoreMask{0};
    bool active{false};
};

HubMidiSoloState& hubMidiSoloState() {
    static HubMidiSoloState state{};
    return state;
}

void syncHubMidiSoloGeneration(uint32_t generation) {
    HubMidiSoloState& solo = hubMidiSoloState();
    if (solo.active && solo.generation != generation) {
        solo = HubMidiSoloState{};
    }
}

void clearHubMidiSoloTracking() {
    hubMidiSoloState() = HubMidiSoloState{};
}

bool restoreHubMidiSoloBeforeManualMute(uint32_t generation) {
    HubMidiSoloState& solo = hubMidiSoloState();
    if (!solo.active) return true;
    if (solo.generation != generation) {
        solo = HubMidiSoloState{};
        return true;
    }
    const uint64_t restoreMask = solo.restoreMask;
    if (!smfTrackMuteState().replaceMutedMask(restoreMask, generation)) {
        return false;
    }
    solo = HubMidiSoloState{};
    return true;
}

bool selectedTrackIsSolo(uint32_t generation, uint16_t track) {
    const HubMidiSoloState& solo = hubMidiSoloState();
    return solo.active && solo.generation == generation && solo.track == track;
}

uint64_t allSmfTracksMask(uint16_t trackCount) {
    if (trackCount == 0u) return 0u;
    if (trackCount >= 64u) return ~uint64_t{0};
    return (uint64_t{1} << trackCount) - 1u;
}

HubMidiProjection captureHubMidiProjection() {
    HubMidiProjection projection{};
    projection.layers = smfStructuralInspectorState().snapshot();
    projection.tracks = smfTrackInspectorState().snapshot();
    projection.mute = smfTrackMuteState().snapshot();
    projection.routes = smfTrackOutputRouteState().snapshot(
        projection.mute.trackCount);
    projection.generation = smfSessionGeneration();
    return projection;
}

bool playerExpectsMidiProjection(SmfPlayerState state) {
    return state == SmfPlayerState::Loading ||
           state == SmfPlayerState::Stopped ||
           state == SmfPlayerState::Armed ||
           state == SmfPlayerState::Playing ||
           state == SmfPlayerState::Paused;
}

bool projectionIsSyncing(const SmfPlayerSnapshot& player,
                         const HubMidiProjection& projection) {
    return player.state == SmfPlayerState::Loading ||
           (playerExpectsMidiProjection(player.state) && !projection.ready());
}

bool smfStateIsActive(SmfPlayerState state) {
    return state == SmfPlayerState::Playing ||
           state == SmfPlayerState::Armed;
}

bool toggleHubMidiTransport(MiniAcid& miniAcid) {
    ISmfPlayerService* service = smfPlayerService();
    if (!service) {
        UI::showToast("SMF player unavailable", 1200);
        return true;
    }

    const SmfPlayerSnapshot state = service->snapshot();
    if (state.state == SmfPlayerState::Unloaded ||
        state.state == SmfPlayerState::Error) {
        UI::showToast("LOAD MIDI IN PLAYER", 900);
        return true;
    }

    const bool wasActive = smfStateIsActive(state.state);
    // Same rule as the Player page: while following MIDI IN a playing file is
    // silenced in place with the rest of GroovePuter, never paused.
    if (wasActive && externalClockOwnsTransport()) {
        UI::showToast(toggleFollowOutputMute(), 900);
        return true;
    }
    const TransportClockRuntimeSnapshot clock = transportClockRuntime().snapshot();
    if (!wasActive && state.tempoMode == SmfTempoMode::Project &&
        !miniAcid.isPlaying() &&
        clock.source == TransportClockSource::GroovePuterInternal) {
        UI::showToast("G START FIRST / THEN SPACE", 1100);
        return true;
    }

    const bool queued = service->togglePlayPause();
    if (!queued) {
        UI::showToast(smfCommandBusyToast(service), 800);
    } else if (wasActive) {
        UI::showToast("MIDI: PAUSE", 700);
    } else if (state.tempoMode == SmfTempoMode::Project) {
        UI::showToast(clock.source == TransportClockSource::SeqtrakExternal
                          ? (!clock.externalFollowEnabled
                                 ? "MIDI ARMED / FOLLOW OFF"
                                 : (clock.externalRunning
                                        ? "MIDI: ARM NEXT BAR"
                                        : "MIDI ARMED / PLAY MASTER"))
                          : "MIDI: ARM NEXT BAR",
                      900);
    } else {
        UI::showToast("MIDI: PLAY", 700);
    }
    return true;
}

bool muted(const SmfTrackMuteSnapshot& state, uint16_t track) {
    return track < 64u &&
           (state.mutedMask & (uint64_t{1} << track)) != 0u;
}

const char* roleLabel(SmfStructuralRole role) {
    switch (role) {
        case SmfStructuralRole::Drums: return "DRUMS";
        case SmfStructuralRole::Bass: return "BASS";
        case SmfStructuralRole::Chords: return "CHORD";
        case SmfStructuralRole::Pad: return "PAD";
        case SmfStructuralRole::Lead: return "LEAD";
        default: return "MIDI";
    }
}

const char* seqtrakDestinationName(int8_t destinationChannel) {
    static constexpr const char* kNames[kSmfSeqtrakOutputChannelCount] = {
        "KICK", "SNARE", "CLAP", "HAT-C", "HAT-O",
        "PERC", "CYM", "SYN1", "SYN2", "DX",
    };
    if (destinationChannel < 0 ||
        destinationChannel >=
            static_cast<int8_t>(kSmfSeqtrakOutputChannelCount)) {
        return "AUTO";
    }
    return kNames[static_cast<uint8_t>(destinationChannel)];
}

void formatTrackChannel(const SmfTrackInfoSnapshot* info,
                        char* output,
                        std::size_t outputSize) {
    if (!output || outputSize == 0u) return;
    if (!info || info->channelMask == 0u) {
        std::snprintf(output, outputSize, "CH--");
        return;
    }
    if (info->usesMultipleChannels()) {
        std::snprintf(output, outputSize, "MULTI");
        return;
    }
    const int channel = info->primaryChannel();
    if (channel < 0) std::snprintf(output, outputSize, "CH--");
    else std::snprintf(output, outputSize, "CH%d", channel + 1);
}

void formatRouteDestination(int8_t destinationChannel,
                            bool detailed,
                            char* output,
                            std::size_t outputSize) {
    if (!output || outputSize == 0u) return;
    if (destinationChannel == kSmfTrackOutputRouteAuto) {
        std::snprintf(output, outputSize, "AUTO");
        return;
    }
    if (destinationChannel < 0 ||
        destinationChannel >=
            static_cast<int8_t>(kSmfSeqtrakOutputChannelCount)) {
        std::snprintf(output, outputSize, "?");
        return;
    }
    if (detailed) {
        std::snprintf(output,
                      outputSize,
                      "CH%d %s",
                      static_cast<int>(destinationChannel) + 1,
                      seqtrakDestinationName(destinationChannel));
    } else {
        std::snprintf(output,
                      outputSize,
                      "CH%d",
                      static_cast<int>(destinationChannel) + 1);
    }
}

int8_t cycleRouteDestination(int8_t current, int delta) {
    constexpr int kChoiceCount = kSmfSeqtrakOutputChannelCount + 1;
    int choice = static_cast<int>(current) + 1;
    choice = (choice + delta) % kChoiceCount;
    if (choice < 0) choice += kChoiceCount;
    return static_cast<int8_t>(choice - 1);
}

// Unmuted tracks per SEQTRAK output, to flag two parts on one melodic voice.
struct HubOutputLoad {
    uint8_t unmuted[kSmfSeqtrakOutputChannelCount]{};
};

SmfEffectiveRoute hubTrackRoute(const HubMidiProjection& projection,
                                bool rawRouting,
                                uint16_t track) {
    const SmfTrackInfoSnapshot* info = track < projection.tracks.trackCount
        ? &projection.tracks.tracks[track]
        : nullptr;
    return effectiveSmfTrackRoute(rawRouting, info,
                                  projection.routes.destinationFor(track));
}

HubOutputLoad hubOutputLoad(const HubMidiProjection& projection, bool rawRouting) {
    HubOutputLoad load{};
    const uint16_t count = std::min<uint16_t>(
        projection.tracks.trackCount,
        static_cast<uint16_t>(kSmfTrackInspectorMaxTracks));
    for (uint16_t track = 0u; track < count; ++track) {
        if (!projection.tracks.tracks[track].audible()) continue;
        if (muted(projection.mute, track)) continue;
        const SmfEffectiveRoute route = hubTrackRoute(projection, rawRouting, track);
        if (route.kind == SmfEffectiveRouteKind::Output && route.output >= 0) {
            ++load.unmuted[route.output];
        }
    }
    return load;
}

bool hubRouteWarns(const SmfEffectiveRoute& route,
                   const HubOutputLoad& load,
                   bool isMuted) {
    if (isMuted) return false;
    if (route.kind == SmfEffectiveRouteKind::Off) return true;
    return route.kind == SmfEffectiveRouteKind::Output &&
           smfOutputIsMelodic(route.output) && load.unmuted[route.output] > 1u;
}

IGfxColor hubRouteColor(const SmfEffectiveRoute& route,
                        const HubOutputLoad& load,
                        bool isMuted) {
    const auto p = UI::arrangementStyle();
    if (isMuted) return p.secondary;
    if (hubRouteWarns(route, load, false)) return p.warning;
    return route.overridden ? p.ink : p.secondary;
}

void formatHubTrackName(const SmfTrackInfoSnapshot* info,
                        uint16_t track,
                        int width,
                        char* output,
                        std::size_t outputSize) {
    if (info && info->hasName()) {
        std::snprintf(output, outputSize, "%.*s", width, info->name);
    } else {
        std::snprintf(output, outputSize, "T%02u", static_cast<unsigned>(track + 1u));
    }
}

struct GrabRange {
    uint32_t first;
    uint32_t last;
    bool section;

    uint32_t bars() const { return last - first + 1u; }
};

// Keep the on-screen brackets and the actual extraction on the same bars.
GrabRange grabRange(const SmfPlayerSnapshot& player) {
    const uint32_t total = std::max<uint32_t>(1u, player.totalBars);
    if (player.loopMode == SmfLoopMode::Section && player.loopStartBar != 0u &&
        player.loopEndBar >= player.loopStartBar) {
        return {std::min(total, player.loopStartBar), std::min(total, player.loopEndBar), true};
    }
    const uint32_t first = std::min(total, std::max<uint32_t>(1u, player.bar));
    const uint32_t bars = std::max<uint32_t>(1u, GroovePuterState::requestedPhraseBars());
    return {first, first + std::min(total - first, bars - 1u), false};
}

// A Melody holds 8 bars of 4/4. The player measures A-B in ticks, so sixteen
// 2/4 bars fit although the file counts more than eight.
bool grabTooLong(const SmfPlayerSnapshot& player, const GrabRange& range) {
    return range.bars() > PhraseRuntime::kMaxPhraseBars &&
           !(range.section && player.loopFitsMelody);
}

bool canGrab(const SmfPlayerSnapshot& player) {
    return player.state == SmfPlayerState::Paused || player.state == SmfPlayerState::Stopped;
}

void drawProjectionMessage(IGfx& gfx, const char* title, const char* hint) {
    const auto p = UI::arrangementStyle();
    gfx.setTextColor(p.text);
    gfx.drawText(4, 48, title);
    gfx.setTextColor(p.secondary);
    gfx.drawText(4, 64, hint);
}

constexpr int kStripX = 92;
constexpr int kBarWidth = 9;
constexpr int kWindowBars = 16;

uint32_t windowFirstBar(uint32_t focus, uint32_t total) {
    const uint32_t group = (focus - 1u) / 4u;
    const uint32_t first = group > 0u ? (group - 1u) * 4u + 1u : 1u;
    return total <= kWindowBars ? 1u : std::min(first, total - kWindowBars + 1u);
}

void drawBarRuler(IGfx& gfx, const SmfPlayerSnapshot& player,
                  const GrabRange& range, uint32_t first) {
    const auto p = UI::arrangementStyle();
    char label[12]{};
    for (int i = 0; i < kWindowBars; i += 4) {
        const uint32_t bar = first + i;
        if (bar > player.totalBars) break;
        std::snprintf(label, sizeof(label), "%lu", static_cast<unsigned long>(bar));
        gfx.setTextColor(bar >= range.first && bar <= range.last ? p.cursor : p.secondary);
        Widgets::drawClippedText(gfx, kStripX + i * kBarWidth - 1, 19, 35, label);
    }
    if (!range.section && player.loopStartBar >= first &&
        player.loopStartBar - first < kWindowBars) {
        const int x = kStripX + (player.loopStartBar - first) * kBarWidth;
        gfx.drawLine(x, 27, x + 6, 27, p.ink);
    }
    if (player.bar >= first && player.bar - first < kWindowBars) {
        const int x = kStripX + (player.bar - first) * kBarWidth + 3;
        gfx.drawLine(x - 2, 27, x + 2, 27, p.live);
        gfx.drawPixel(x, 28, p.live);
    }
}

// Use the displayed layer number throughout, including files with a separate
// conductor track. Only the player request uses the physical track index.
void formatLayerLabel(const HubMidiProjection& projection, uint8_t index,
                      char* output, std::size_t size) {
    const auto& layer = projection.layers.layers[index];
    const auto* info = layer.trackIndex < projection.tracks.trackCount
        ? &projection.tracks.tracks[layer.trackIndex] : nullptr;
    const char* name = info && info->hasName() ? info->name : roleLabel(layer.role);
    std::snprintf(output, size, "%02u %s", unsigned(index + 1u), name);
    for (char* c = output; *c; ++c) {
        if (*c >= 'a' && *c <= 'z') *c -= 'a' - 'A';
    }
}

void drawArrangementRow(IGfx& gfx, const HubMidiProjection& projection,
                        uint8_t index, int y, bool selected, bool conflict,
                        uint32_t first, uint32_t total, const GrabRange& range) {
    const auto p = UI::arrangementStyle();
    const auto& layer = projection.layers.layers[index];
    const bool silent = muted(projection.mute, layer.trackIndex);
    const bool solo = selectedTrackIsSolo(projection.generation, layer.trackIndex);
    char label[14]{};
    formatLayerLabel(projection, index, label, sizeof(label));
    if (selected) gfx.fillRect(3, y - 2, 79, 11, p.cursor);
    gfx.setTextColor(selected ? p.background : silent ? p.secondary : p.text);
    gfx.drawText(4, y, label);
    if (silent || solo || conflict) {
        gfx.setTextColor(silent ? p.secondary : solo ? p.ink : p.warning);
        gfx.drawText(84, y, silent ? "M" : solo ? "S" : "!");
    }

    const auto& layers = smfStructuralInspectorState();
    for (int i = 0; i < kWindowBars; ++i) {
        const uint32_t bar = first + i;
        if (bar > total) break;
        const int x = kStripX + i * kBarWidth;
        if (bar > projection.layers.analyzedBars || bar > kSmfStructuralBarLimit) {
            gfx.drawPixel(x + 3, y + 3, p.rule);
            continue;
        }
        const bool on = layers.layerHasNotesInBar(index, static_cast<uint16_t>(bar - 1u));
        const bool inside = bar >= range.first && bar <= range.last;
        const IGfxColor ink = selected ? (inside ? p.cursor : p.ink) : p.divider;
        if (on) gfx.fillRect(x, y + 2, 7, silent ? 2 : 3, silent ? p.rule : ink);
        else gfx.drawLine(x, y + 3, x + 6, y + 3, p.rule);
    }
    const int left = kStripX + static_cast<int>(range.first - first) * kBarWidth - 2;
    const bool continues = range.last - first >= kWindowBars;
    const int right = kStripX + static_cast<int>(
        std::min<uint32_t>(range.last - first + 1u, kWindowBars)) * kBarWidth - 1;
    if (selected) {
        gfx.drawLine(left, y - 2, right, y - 2, p.cursor);
        gfx.drawLine(left, y + 8, right, y + 8, p.cursor);
        gfx.drawLine(left, y - 2, left, y + 8, p.cursor);
        if (!continues) gfx.drawLine(right, y - 2, right, y + 8, p.cursor);
    } else {
        for (int dy = 0; dy < 9; dy += 4) {
            gfx.drawPixel(left, y + dy, p.rule);
            if (!continues) gfx.drawPixel(right, y + dy, p.rule);
        }
    }
}

void drawGrabRoll(IGfx& gfx, const PhraseRuntime::RuntimeSynthEventBuffer& melody,
                  uint32_t first, uint32_t last, unsigned filledPermille, int voice) {
    const auto p = UI::arrangementStyle();
    constexpr int width = 232;
    const int bars = std::max<int>(1, melody.lengthTicks / PhraseRuntime::kTicksPerBar);
    // Beats of the Melody, which is always 4/4.
    for (int beat = 0; beat < bars * 4; ++beat) {
        const int x = 4 + beat * width / (bars * 4);
        for (int y = 44; y <= 84; y += 8) gfx.drawPixel(x, y, p.rule);
    }
    // Bar lines and numbers of the file: its bars may be shorter than 4/4.
    const int count = static_cast<int>(last - first) + 1;
    const int filled = filledPermille ? static_cast<int>(filledPermille) * width / 1000
                                      : std::min(count, bars) * width / bars;
    int labelEnd = 0;
    for (int i = 0; i < count; ++i) {
        const int x = 4 + i * filled / count;
        gfx.drawLine(x, 44, x, 84, p.rule);
        char label[12];
        std::snprintf(label, sizeof(label), "%lu", static_cast<unsigned long>(first + i));
        if (x < labelEnd || x + gfx.textWidth(label) > 236) continue;
        gfx.setTextColor(p.secondary);
        gfx.drawText(x, 34, label);
        labelEnd = x + gfx.textWidth(label) + 3;
    }
    if (filled < width) {  // nothing from the file sounds here
        const int x = 4 + filled;
        gfx.drawLine(x, 44, x, 84, p.divider);
        if (x >= labelEnd && x + gfx.textWidth("REST") <= 236) {
            gfx.setTextColor(p.rule);
            gfx.drawText(x, 34, "REST");
        }
    }
    gfx.drawLine(235, 44, 235, 84, p.rule);
    int low = 127;
    int high = 0;
    for (unsigned i = 0; i < melody.count; ++i) {
        low = std::min<int>(low, melody.events[i].note);
        high = std::max<int>(high, melody.events[i].note);
    }
    const int span = std::max(12, high - low);
    const int length = melody.lengthTicks * PhraseRuntime::kSubticksPerTick;
    if (length == 0) return;
    for (unsigned i = 0; i < melody.count; ++i) {
        const auto& note = melody.events[i];
        const int x = 4 + note.startTick * width / melody.lengthTicks;
        const int y = 63 - (2 * note.note - low - high) * 18 / span;
        const int w = std::max(2, (note.durationSubticks * width + length / 2) / length - 1);
        if (x < 236) gfx.fillRect(x, y, std::min(w, 236 - x), 3, p.track(voice));
    }
}

bool selectProjectedLayer(const HubMidiProjection& projection,
                          uint8_t layerIndex) {
    if (!projection.ready() || layerIndex >= projection.layers.layerCount) {
        return false;
    }
    return smfTrackMuteState().selectTrack(
        projection.layers.layers[layerIndex].trackIndex,
        projection.generation);
}

// O: who occupies which SEQTRAK output, so a free voice can be chosen at a
// glance. Muted tracks are counted but not named; two unmuted parts on one
// SYN1/SYN2/DX, and tracks that reach nothing (OFF), are flagged.
void drawHubMidiOutputs(IGfx& gfx,
                        const SmfPlayerSnapshot& player,
                        const HubMidiProjection& projection) {
    UI::publishPanel(UI::Panel::MidiOutputs);
    UI::publishShellInfo(player.rawRouting ? "O LAYERS  RAW" : "O LAYERS  SEQTRAK", "ESC BACK");
    const auto p = UI::arrangementStyle();
    if (player.rawRouting) {
        gfx.setTextColor(p.text);
        gfx.drawText(3, 24, "RAW ROUTING:");
        gfx.drawText(3, 36, "SOURCE CHANNELS PASS THROUGH");
        return;
    }

    const HubOutputLoad load = hubOutputLoad(projection, false);
    const uint16_t count = std::min<uint16_t>(
        projection.tracks.trackCount,
        static_cast<uint16_t>(kSmfTrackInspectorMaxTracks));
    constexpr int kLineHeight = 8;
    constexpr int kTop = Layout::CONTENT.y + 2;
    char line[64]{};
    char name[8]{};

    bool anyDrumSplit = false;
    for (uint16_t track = 0u; track < count; ++track) {
        if (!projection.tracks.tracks[track].audible()) continue;
        if (hubTrackRoute(projection, false, track).kind ==
            SmfEffectiveRouteKind::DrumSplit) {
            anyDrumSplit = true;
        }
    }

    for (int8_t output = 0;
         output < static_cast<int8_t>(kSmfSeqtrakOutputChannelCount);
         ++output) {
        int used = std::snprintf(line, sizeof(line), "%-5s ", seqtrakOutputName(output));
        unsigned mutedCount = 0u;
        bool any = false;
        for (uint16_t track = 0u; track < count; ++track) {
            if (!projection.tracks.tracks[track].audible()) continue;
            const SmfEffectiveRoute route = hubTrackRoute(projection, false, track);
            if (route.kind != SmfEffectiveRouteKind::Output || route.output != output) continue;
            any = true;
            if (muted(projection.mute, track)) {
                ++mutedCount;
                continue;
            }
            formatHubTrackName(&projection.tracks.tracks[track], track, 6, name, sizeof(name));
            if (used < static_cast<int>(sizeof(line)) - 1) {
                used += std::snprintf(line + used, sizeof(line) - used, "%s ", name);
            }
        }
        if (output <= 6 && anyDrumSplit && used < static_cast<int>(sizeof(line)) - 1) {
            used += std::snprintf(line + used, sizeof(line) - used, "+GM ");
            any = true;
        }
        if (mutedCount > 0u && used < static_cast<int>(sizeof(line)) - 1) {
            used += std::snprintf(line + used, sizeof(line) - used, "(%uM)", mutedCount);
        }
        if (!any && used < static_cast<int>(sizeof(line)) - 1) {
            std::snprintf(line + used, sizeof(line) - used, "--");
        }
        const bool clash = smfOutputIsMelodic(output) && load.unmuted[output] > 1u;
        gfx.setTextColor(clash ? p.warning : (any ? p.text : p.secondary));
        Widgets::drawClippedText(gfx, 4, kTop + output * kLineHeight, 232, line);
    }

    // Tracks that reach nothing, and GM drum tracks split over KICK..CYM.
    int used = std::snprintf(line, sizeof(line), "OFF   ");
    bool anyOff = false;
    for (uint16_t track = 0u; track < count; ++track) {
        if (!projection.tracks.tracks[track].audible()) continue;
        if (muted(projection.mute, track)) continue;
        const SmfEffectiveRoute route = hubTrackRoute(projection, false, track);
        if (route.kind != SmfEffectiveRouteKind::Off &&
            route.kind != SmfEffectiveRouteKind::Multi) {
            continue;
        }
        anyOff = true;
        formatHubTrackName(&projection.tracks.tracks[track], track, 6, name, sizeof(name));
        if (used < static_cast<int>(sizeof(line)) - 1) {
            used += std::snprintf(line + used, sizeof(line) - used, "%s%s ", name,
                                  route.kind == SmfEffectiveRouteKind::Multi ? "*" : "");
        }
    }
    if (!anyOff) std::snprintf(line + used, sizeof(line) - used, "--");
    gfx.setTextColor(anyOff ? p.warning : p.secondary);
    Widgets::drawClippedText(gfx, 4, kTop + kSmfSeqtrakOutputChannelCount * kLineHeight, 232, line);
}
}  // namespace

void SequencerHubPage::onEnter(int context) {
    midiRouteEdit_ = false;
    midiOutputsView_ = false;
    midiRouteDraft_ = kSmfTrackOutputRouteAuto;
    if (context == PlayerHubNavigation::kOpenMidiFromPlayerContext) {
        midiOverview_ = true;
        midiReturnToPlayer_ = true;
        midiGeneration_ = 0u;
        syncMidiSessionSelection();
        return;
    }
    midiReturnToPlayer_ = false;
}

void SequencerHubPage::draw(IGfx& gfx) {
    if (midiOverview_) {
        UI::publishShellFeelOverlay(false);
        const auto p = UI::arrangementStyle();
        gfx.fillRect(0, Layout::CONTENT.y, gfx.width(), Layout::FOOTER.y - Layout::CONTENT.y, p.background);
        if (midiGrabGeneration_ != 0u) drawGrab(gfx);
        else drawMidiOverview(gfx);
        return;
    }
    SequencerHubPageBase::draw(gfx);
}

bool SequencerHubPage::handleEvent(UIEvent& event) {
    if (midiGrabGeneration_ != 0u) return handleGrabEvent(event);
    if (event.event_type == GROOVEPUTER_KEY_DOWN &&
        !event.alt && !event.ctrl && !event.meta &&
        (event.key == 'm' || event.key == 'M')) {
        midiOverview_ = !midiOverview_;
        midiOutputsView_ = false;
        midiReturnToPlayer_ = false;
        midiRouteEdit_ = false;
        if (midiOverview_) {
            midiGeneration_ = 0u;
            syncMidiSessionSelection();
        }
        UI::showToast(midiOverview_ ? "HUB: MIDI" : "HUB: INTERNAL", 700);
        return true;
    }

    if (midiOverview_) return handleMidiOverviewEvent(event);
    return SequencerHubPageBase::handleEvent(event);
}

void SequencerHubPage::syncMidiSessionSelection() {
    const HubMidiProjection projection = captureHubMidiProjection();
    if (!projection.ready()) return;
    syncHubMidiSoloGeneration(projection.generation);

    if (midiGeneration_ != projection.generation) {
        midiGeneration_ = projection.generation;
        midiSelected_ = 0u;
        midiScroll_ = 0u;
        midiRouteEdit_ = false;
        midiRouteDraft_ = kSmfTrackOutputRouteAuto;
        for (uint8_t index = 0u; index < projection.layers.layerCount; ++index) {
            if (projection.layers.layers[index].trackIndex ==
                projection.mute.selectedTrack) {
                midiSelected_ = index;
                break;
            }
        }
    }

    if (projection.layers.layerCount == 0u) {
        midiSelected_ = 0u;
        midiScroll_ = 0u;
        midiRouteEdit_ = false;
        return;
    }
    if (midiSelected_ >= projection.layers.layerCount) {
        midiSelected_ = static_cast<uint8_t>(projection.layers.layerCount - 1u);
    }
    syncMidiScroll(projection.layers.layerCount);
}

void SequencerHubPage::returnFromMidiOverview() {
    midiRouteEdit_ = false;
    midiOutputsView_ = false;
    midiRouteDraft_ = kSmfTrackOutputRouteAuto;
    if (midiReturnToPlayer_) {
        midiOverview_ = false;
        midiReturnToPlayer_ = false;
        requestPageTransition(PlayerHubNavigation::kPlayerPage);
        return;
    }
    midiOverview_ = false;
}

bool SequencerHubPage::toggleMidiLayer(uint8_t layerIndex) {
    ISmfPlayerService* service = smfPlayerService();
    const SmfPlayerSnapshot player = service ? service->snapshot() : SmfPlayerSnapshot{};
    const HubMidiProjection projection = captureHubMidiProjection();
    if (projectionIsSyncing(player, projection) || !projection.ready() ||
        layerIndex >= projection.layers.layerCount) {
        return false;
    }

    syncHubMidiSoloGeneration(projection.generation);
    if (!restoreHubMidiSoloBeforeManualMute(projection.generation)) return false;

    SmfTrackMuteState& state = smfTrackMuteState();
    const uint16_t track = projection.layers.layers[layerIndex].trackIndex;
    if (!state.toggleTrack(track, projection.generation)) return false;

    const SmfTrackMuteSnapshot after = state.snapshot();
    if (after.generation != projection.generation) return true;

    char toast[32];
    std::snprintf(toast, sizeof(toast), "MIDI %u TRK %02u %s",
                  static_cast<unsigned>(layerIndex + 1u),
                  static_cast<unsigned>(track + 1u),
                  muted(after, track) ? "MUTED" : "ON");
    UI::showToast(toast, 700);
    return true;
}

bool SequencerHubPage::handleMidiOverviewEvent(UIEvent& event) {
    if (event.event_type != GROOVEPUTER_KEY_DOWN) return false;

    const bool hubShortcut =
        !event.alt && !event.ctrl && (event.key == 'h' || event.key == 'H');
    if (midiOutputsView_ && (event.scancode == GROOVEPUTER_ESCAPE || UIInput::isBack(event))) {
        midiOutputsView_ = false;
        return true;
    }
    if (hubShortcut) {
        returnFromMidiOverview();
        return true;
    }
    if (event.scancode == GROOVEPUTER_ESCAPE || UIInput::isBack(event)) {
        returnFromMidiOverview();
        return true;
    }

    if (event.meta && !event.alt && !event.ctrl &&
        (UIInput::isLeft(event) || UIInput::isRight(event))) {
        ISmfPlayerService* levelService = smfPlayerService();
        const SmfPlayerSnapshot levelPlayer =
            levelService ? levelService->snapshot() : SmfPlayerSnapshot{};
        const HubMidiProjection levelProjection = captureHubMidiProjection();
        if (projectionIsSyncing(levelPlayer, levelProjection) ||
            !levelProjection.ready() || levelProjection.layers.layerCount == 0u) {
            UI::showToast("MIDI LAYERS: SYNCING", 800);
            return true;
        }
        if (midiGeneration_ != levelProjection.generation) syncMidiSessionSelection();
        const uint8_t levelSelected = std::min<uint8_t>(
            midiSelected_, levelProjection.layers.layerCount - 1u);
        const uint16_t levelTrack =
            levelProjection.layers.layers[levelSelected].trackIndex;
        uint8_t levelPercent = smfTrackLevelState().levelFor(levelTrack);
        const int delta = UIInput::isRight(event) ? 5 : -5;
        if (!smfTrackLevelState().adjustLevel(
                levelTrack, delta, levelProjection.generation, levelPercent)) {
            UI::showToast("MIDI LAYERS: SYNCING", 800);
            return true;
        }
        char toast[40]{};
        std::snprintf(toast, sizeof(toast), "MIDI TRK %02u VOL %u%%",
                      static_cast<unsigned>(levelTrack + 1u),
                      static_cast<unsigned>(levelPercent));
        UI::showToast(toast, 700);
        return true;
    }

    if (event.alt || event.ctrl || event.meta) return true;

    // Retain the old page aliases without advertising them in the compact Hub UI.
    if (event.key == 'p' || event.key == 'P') {
        midiReturnToPlayer_ = true;
        returnFromMidiOverview();
        return true;
    }
    if (event.key == 'm' || event.key == 'M') {
        midiOverview_ = false;
        midiReturnToPlayer_ = false;
        midiOutputsView_ = false;
        return true;
    }
    if (event.key == 'o' || event.key == 'O') {
        midiOutputsView_ = !midiOutputsView_;
        return true;
    }
    if (event.key == ' ') {
        return toggleHubMidiTransport(mini_acid_);
    }

    if (midiOutputsView_) return true;
    ISmfPlayerService* service = smfPlayerService();
    const SmfPlayerSnapshot player = service ? service->snapshot() : SmfPlayerSnapshot{};
    const HubMidiProjection projection = captureHubMidiProjection();
    if (projectionIsSyncing(player, projection)) {
        midiRouteEdit_ = false;
        UI::showToast("MIDI LAYERS: SYNCING", 800);
        return true;
    }
    if (!projection.ready()) {
        midiRouteEdit_ = false;
        UI::showToast("LOAD MIDI IN PLAYER", 800);
        return true;
    }
    syncHubMidiSoloGeneration(projection.generation);
    if (midiGeneration_ != projection.generation) syncMidiSessionSelection();
    if (projection.layers.layerCount == 0u) return true;

    const uint8_t selected = std::min<uint8_t>(
        midiSelected_, projection.layers.layerCount - 1u);
    const uint16_t selectedTrack =
        projection.layers.layers[selected].trackIndex;

    if (event.key == 's' || event.key == 'S') {
        if (selectedTrack >= projection.mute.trackCount || selectedTrack >= 64u) {
            UI::showToast("MIDI SOLO UNAVAILABLE", 800);
            return true;
        }

        SmfTrackMuteState& muteState = smfTrackMuteState();
        HubMidiSoloState& solo = hubMidiSoloState();
        if (solo.active && solo.generation == projection.generation &&
            solo.track == selectedTrack) {
            const uint64_t restoreMask = solo.restoreMask;
            if (muteState.replaceMutedMask(restoreMask, projection.generation)) {
                clearHubMidiSoloTracking();
                UI::showToast("MIDI SOLO OFF", 700);
            } else {
                clearHubMidiSoloTracking();
                UI::showToast("MIDI LAYERS: SYNCING", 800);
            }
            return true;
        }

        const uint64_t restoreMask =
            solo.active && solo.generation == projection.generation
                ? solo.restoreMask
                : projection.mute.mutedMask;
        uint64_t soloMask = allSmfTracksMask(projection.mute.trackCount);
        soloMask &= ~(uint64_t{1} << selectedTrack);
        if (!muteState.replaceMutedMask(soloMask, projection.generation)) {
            clearHubMidiSoloTracking();
            UI::showToast("MIDI LAYERS: SYNCING", 800);
            return true;
        }

        solo.generation = projection.generation;
        solo.track = selectedTrack;
        solo.restoreMask = restoreMask;
        solo.active = true;
        char toast[32]{};
        std::snprintf(toast,
                      sizeof(toast),
                      "MIDI SOLO TRK %02u",
                      static_cast<unsigned>(selectedTrack + 1u));
        UI::showToast(toast, 700);
        return true;
    }

    int routeMove = 0;
    if (event.scancode == GROOVEPUTER_LEFT) routeMove = -1;
    else if (event.scancode == GROOVEPUTER_RIGHT) routeMove = 1;
    if (routeMove != 0) {
        if (player.rawRouting) {
            UI::showToast("SEQTRAK ROUTING REQUIRED", 900);
            return true;
        }

        const int8_t destination = cycleRouteDestination(
            projection.routes.destinationFor(selectedTrack), routeMove);
        if (!smfTrackOutputRouteState().setDestination(
                selectedTrack,
                destination,
                projection.generation,
                projection.mute.trackCount)) {
            UI::showToast("ROUTE SESSION CHANGED", 900);
            return true;
        }

        const bool saveQueued = service &&
            service->persistTrackOutputRoutes(projection.generation);
        char destinationText[20]{};
        char toast[40]{};
        if (destination == kSmfTrackOutputRouteAuto) {
            // AUTO alone says nothing about the sound: name what it resolves to.
            char resolved[8]{};
            // projection predates this change: resolve the new AUTO directly.
            const SmfTrackInfoSnapshot* info =
                selectedTrack < projection.tracks.trackCount
                    ? &projection.tracks.tracks[selectedTrack]
                    : nullptr;
            formatEffectiveSmfRoute(
                effectiveSmfTrackRoute(false, info, kSmfTrackOutputRouteAuto),
                resolved, sizeof(resolved));
            std::snprintf(destinationText, sizeof(destinationText), "AUTO %s", resolved);
        } else {
            formatRouteDestination(destination,
                                   true,
                                   destinationText,
                                   sizeof(destinationText));
        }
        std::snprintf(toast,
                      sizeof(toast),
                      saveQueued
                          ? "TRK %02u > %s"
                          : "TRK %02u > %s / SAVE BUSY",
                      static_cast<unsigned>(selectedTrack + 1u),
                      destinationText);
        UI::showToast(toast, saveQueued ? 700 : 1000);
        return true;
    }

    // C was the old route-edit entry. Keep it as a harmless reminder rather
    // than reintroducing a hidden Enter-to-commit mode.
    if (event.key == 'c' || event.key == 'C') {
        UI::showToast("ROUTE: USE LEFT / RIGHT", 900);
        return true;
    }

    // The player's loop, set here where the layers are chosen (0.9.19):
    // A marks the start, E the end, L cycles OFF -> SONG -> A-B.
    if ((event.key == 'a' || event.key == 'A' || event.key == 'e' ||
         event.key == 'E' || event.key == 'l' || event.key == 'L') &&
        smfPlayerService() != nullptr) {
        const SmfLoopKey key = (event.key == 'a' || event.key == 'A')
            ? SmfLoopKey::MarkStart
            : (event.key == 'e' || event.key == 'E') ? SmfLoopKey::MarkEnd
                                                     : SmfLoopKey::CycleMode;
        handleSmfLoopKey(*smfPlayerService(), player, key);
        return true;
    }
    // 0 = all tracks on, next to 1..9 that toggle single tracks (was A).
    if (event.key == '0') {
        clearHubMidiSoloTracking();
        if (smfTrackMuteState().clear(projection.generation)) {
            UI::showToast("ALL MIDI TRACKS ON", 800);
        } else {
            UI::showToast("MIDI LAYERS: SYNCING", 800);
        }
        return true;
    }
    // The first Y only asks the player to read. A fresh Y after the preview
    // has actually been displayed is the only path that writes a melody.
    if (event.key == 'y' || event.key == 'Y') {
        if (event.repeat) return true;
        if (!canGrab(player)) {
            UI::showToast(externalClockOwnsTransport() ? "STOP MASTER TO GRAB"
                                                      : "PAUSE TO GRAB (SPACE)", 1000);
            return true;
        }
        const GrabRange range = grabRange(player);
        if (grabTooLong(player, range)) {
            UI::showToast("SHORTEN LOOP TO 8 BARS", 1300);
            return true;
        }
        const auto& layer = projection.layers.layers[selected];
        SmfGrabRequest request{};
        request.generation = projection.generation;
        request.trackIndex = layer.trackIndex;
        request.channelMask = layer.channelMask != 0u ? layer.channelMask : 0xFFFFu;
        request.startBar = range.first;
        request.endBar = range.last;
        if (!service || !service->requestGrab(request)) {
            UI::showToast("GRAB BUSY", 800);
            return true;
        }
        midiGrabGeneration_ = request.generation;
        formatLayerLabel(projection, selected, midiGrabLabel_, sizeof(midiGrabLabel_));
        midiGrabStartBar_ = request.startBar;
        midiGrabEndBar_ = request.endBar;
        midiGrabVoice_ = GroovePuterState::melodyTargetVoice() == 1 ? 1 : 0;
        midiGrabSlot_ = SynthSequencerPage::freeGrabSlot(mini_acid_);
        midiGrabPresented_ = false;
        UI::showToast("", 0);
        return true;
    }
    if (event.key >= '1' && event.key <= '9') {
        if (!toggleMidiLayer(static_cast<uint8_t>(event.key - '1'))) {
            UI::showToast("MIDI LAYER UNAVAILABLE", 800);
        }
        return true;
    }

    int move = 0;
    if (UIInput::isUp(event)) move = -1;
    else if (UIInput::isDown(event)) move = 1;
    if (move != 0) {
        const int count = static_cast<int>(projection.layers.layerCount);
        int movedSelection = (static_cast<int>(midiSelected_) + move) % count;
        if (movedSelection < 0) movedSelection += count;
        midiSelected_ = static_cast<uint8_t>(movedSelection);
        syncMidiScroll(projection.layers.layerCount);
        if (!selectProjectedLayer(projection, midiSelected_)) {
            UI::showToast("MIDI LAYERS: SYNCING", 800);
        }
        return true;
    }
    if (event.key == '\n' || event.key == '\r') {
        if (!toggleMidiLayer(midiSelected_)) {
            UI::showToast("MIDI LAYER UNAVAILABLE", 800);
        }
        return true;
    }
    return true;
}

void SequencerHubPage::syncMidiScroll(uint8_t layerCount) {
    if (layerCount <= kVisibleMidiRows) {
        midiScroll_ = 0u;
        return;
    }
    if (midiSelected_ < midiScroll_) midiScroll_ = midiSelected_;
    const uint8_t end = static_cast<uint8_t>(midiScroll_ + kVisibleMidiRows);
    if (midiSelected_ >= end) {
        midiScroll_ = static_cast<uint8_t>(midiSelected_ - kVisibleMidiRows + 1u);
    }
    const uint8_t maxScroll = static_cast<uint8_t>(layerCount - kVisibleMidiRows);
    if (midiScroll_ > maxScroll) midiScroll_ = maxScroll;
}

void SequencerHubPage::drawMidiOverview(IGfx& gfx) {
    UI::publishPanel(UI::Panel::MidiHub);
    UI::publishShellInfo(nullptr, "ESC BACK");
    ISmfPlayerService* service = smfPlayerService();
    const SmfPlayerSnapshot player = service ? service->snapshot() : SmfPlayerSnapshot{};
    const HubMidiProjection projection = captureHubMidiProjection();

    if (projectionIsSyncing(player, projection)) {
        drawProjectionMessage(gfx, "SYNCING", "CURRENT SMF SESSION");
        return;
    }

    if (!projection.ready()) {
        drawProjectionMessage(
            gfx,
            player.state == SmfPlayerState::Error ? "MIDI LOAD ERROR" : "NO MIDI LAYERS",
            "LOAD FILE IN PLAYER");
        return;
    }

    syncHubMidiSoloGeneration(projection.generation);
    if (midiGeneration_ != projection.generation) syncMidiSessionSelection();
    if (projection.layers.layerCount == 0u) {
        drawProjectionMessage(gfx, "NO AUDIBLE LAYERS", "H/ESC RETURN");
        return;
    }

    const uint8_t selected = std::min<uint8_t>(
        midiSelected_, projection.layers.layerCount - 1u);
    if (midiOutputsView_) {
        drawHubMidiOutputs(gfx, player, projection);
        return;
    }

    const auto p = UI::arrangementStyle();
    const GrabRange range = grabRange(player);
    const uint32_t first = windowFirstBar(range.first, player.totalBars);
    const HubOutputLoad load = hubOutputLoad(projection, player.rawRouting);
    const uint16_t track = projection.layers.layers[selected].trackIndex;
    const auto* info = track < projection.tracks.trackCount ? &projection.tracks.tracks[track] : nullptr;
    const SmfEffectiveRoute route = hubTrackRoute(projection, player.rawRouting, track);
    char destination[8]{};
    if (player.rawRouting) formatTrackChannel(info, destination, sizeof(destination));
    else formatEffectiveSmfRoute(route, destination, sizeof(destination));
    char line[48]{};
    std::snprintf(line, sizeof(line), "%s V%u%s%s", destination,
                  unsigned(smfTrackLevelState().levelFor(track)),
                  route.overridden && !player.rawRouting ? " *" : "",
                  projection.layers.partial ? " +" : "");
    gfx.setTextColor(hubRouteColor(route, load, muted(projection.mute, track)));
    Widgets::drawClippedText(gfx, 4, 19, 82, line);
    drawBarRuler(gfx, player, range, first);
    for (uint8_t row = 0u; row < kVisibleMidiRows; ++row) {
        const uint8_t index = midiScroll_ + row;
        if (index >= projection.layers.layerCount) break;
        const uint16_t rowTrack = projection.layers.layers[index].trackIndex;
        const auto rowRoute = hubTrackRoute(projection, player.rawRouting, rowTrack);
        drawArrangementRow(gfx, projection, index, 33 + row * 13, index == selected,
                           hubRouteWarns(rowRoute, load, muted(projection.mute, rowTrack)),
                           first, player.totalBars, range);
    }
    gfx.drawLine(4, 99, 235, 99, p.rule);
    std::snprintf(line, sizeof(line), "%s %lu-%lu", range.section ? "A-B" : "BAR",
                  static_cast<unsigned long>(range.first), static_cast<unsigned long>(range.last));
    gfx.setTextColor(p.cursor);
    Widgets::drawClippedText(gfx, 4, 105, 106, line);
    const int lengthX = std::max(77, std::min(114, 14 + gfx.textWidth(line)));
    const bool tooLong = grabTooLong(player, range);
    std::snprintf(line, sizeof(line), "%lu BAR%s", static_cast<unsigned long>(range.bars()),
                  range.bars() == 1u ? "" : "S");
    gfx.setTextColor(tooLong ? p.warning : p.text);
    Widgets::drawClippedText(gfx, lengthX, 105, 174 - lengthX, line);
    const char* target = GroovePuterState::melodyTargetVoice() == 1 ? "> SYNTH B" : "> SYNTH A";
    gfx.setTextColor(p.ink);
    gfx.drawText(236 - gfx.textWidth(target), 105, target);
    const char* action = tooLong ? "MAX 8 BARS" : canGrab(player) ? "Y GRAB" :
                         externalClockOwnsTransport() ? "STOP MASTER" : "SPACE PAUSE";
    UI::publishShellInfo(selectedTrackIsSolo(projection.generation, track)
                             ? "S UNSOLO  A/E LOOP" : "S SOLO   A/E LOOP", action);
}

void SequencerHubPage::drawGrab(IGfx& gfx) {
    UI::publishPanel(UI::Panel::MidiGrab);
    UI::publishShellInfo(nullptr, "ESC CANCEL");
    ISmfPlayerService* service = smfPlayerService();
    if (!service || midiGrabGeneration_ != smfSessionGeneration()) return;
    const auto result = service->grabResult();
    const auto* melody = service->previewGrabbedMelody();
    const auto p = UI::arrangementStyle();
    char line[48]{};
    gfx.setTextColor(p.text);
    gfx.drawText(4, 21, midiGrabLabel_);
    const unsigned bars = melody ? melody->lengthTicks / PhraseRuntime::kTicksPerBar
                                 : midiGrabEndBar_ - midiGrabStartBar_ + 1u;
    std::snprintf(line, sizeof(line), "%lu-%lu  %s%u BAR%s",
                  static_cast<unsigned long>(midiGrabStartBar_),
                  static_cast<unsigned long>(midiGrabEndBar_),
                  bars > midiGrabEndBar_ - midiGrabStartBar_ + 1u ? "> " : "",
                  bars, bars == 1u ? "" : "S");
    gfx.setTextColor(p.ink);
    Widgets::drawClippedText(gfx, std::max(98, 236 - gfx.textWidth(line)), 20, 138, line);
    if (!melody || result.state != SmfGrabState::Ready) {
        gfx.setTextColor(p.secondary);
        gfx.drawText(4, 61, "READING MIDI...");
        return;
    }
    drawGrabRoll(gfx, *melody, midiGrabStartBar_, midiGrabEndBar_, result.filledPermille,
                 midiGrabVoice_);
    gfx.drawLine(4, 92, 235, 92, p.rule);
    const bool dirty = SynthSequencerPage::voiceHasUnsavedEdits(mini_acid_, midiGrabVoice_);
    const bool full = midiGrabSlot_ < 0;
    const bool trimmed = result.cutAtEnd || result.startedBefore;
    std::snprintf(line, sizeof(line), "%u NOTE%s%s", unsigned(melody->count),
                  melody->count == 1u ? "" : "S", trimmed ? "*" : "");
    gfx.setTextColor(trimmed ? p.warning : p.secondary);
    gfx.drawText(4, 102, line);
    if (full || dirty) {
        std::snprintf(line, sizeof(line), "%s", full ? "PAGE FULL" : "UNSAVED");
    } else {
        constexpr int perBank = Bank<SynthPattern>::kPatterns;
        std::snprintf(line, sizeof(line), "NEW SLOT %c%d",
                      'A' + midiGrabSlot_ / perBank, midiGrabSlot_ % perBank + 1);
    }
    gfx.setTextColor(full || dirty ? p.warning : p.text);
    gfx.drawText(80, 102, line);
    gfx.fillRect(163, 99, 73, 13, p.cursor);
    gfx.setTextColor(p.background);
    const char* voice = midiGrabVoice_ == 1 ? "SYNTH B" : "SYNTH A";
    gfx.drawText(163 + (73 - gfx.textWidth(voice)) / 2, 102, voice);
    UI::publishShellInfo(full || dirty ? (midiGrabVoice_ ? "TAB SYNTH A" : "TAB SYNTH B")
                                       : "Y SAVE  TAB A/B", "ESC BACK");
    midiGrabPresented_ = true;
}

void SequencerHubPage::cancelGrab() {
    if (midiGrabGeneration_ == 0u) return;
    if (auto* service = smfPlayerService()) service->cancelGrab();
    midiGrabGeneration_ = 0u;
    midiGrabPresented_ = false;
}

void SequencerHubPage::onExit() {
    cancelGrab();
    SequencerHubPageBase::onExit();
}

bool SequencerHubPage::handleGrabEvent(UIEvent& event) {
    if (event.event_type != GROOVEPUTER_KEY_DOWN) return false;
    if (event.scancode == GROOVEPUTER_ESCAPE || UIInput::isBack(event)) {
        cancelGrab();
        UI::showToast("", 0);
        return true;
    }
    if (event.repeat || event.alt || event.meta || event.ctrl) return true;
    if (UIInput::isTab(event)) {
        midiGrabVoice_ ^= 1u;
        midiGrabPresented_ = false;
        UI::showToast("", 0);
    } else if ((event.key == 'y' || event.key == 'Y') && midiGrabPresented_) {
        saveGrab();
    }
    return true;
}

void SequencerHubPage::tick() {
    SequencerHubPageBase::tick();
    if (!midiGrabGeneration_) return;
    ISmfPlayerService* service = smfPlayerService();
    if (!service || midiGrabGeneration_ != smfSessionGeneration() || !canGrab(service->snapshot())) {
        cancelGrab();
        UI::showToast("GRAB CANCELLED", 900);
        return;
    }
    const SmfGrabResult result = service->grabResult();
    if (result.state == SmfGrabState::Working || result.state == SmfGrabState::Ready) return;
    cancelGrab();
    UI::showToast(result.message[0] ? result.message : "GRAB FAILED", 1400);
}

void SequencerHubPage::saveGrab() {
    ISmfPlayerService* service = smfPlayerService();
    if (!service || midiGrabGeneration_ != smfSessionGeneration() || !canGrab(service->snapshot())) {
        cancelGrab();
        UI::showToast("GRAB CANCELLED", 900);
        return;
    }
    const auto* melody = service->previewGrabbedMelody();
    if (!melody) return;
    const int voice = midiGrabVoice_;
    const unsigned notes = melody->count;
    char toast[40]{};
    int bank = 0;
    int pattern = 0;
    using Result = SynthSequencerPage::GrabSlotResult;
    const Result saved = SynthSequencerPage::grabIntoFreeSlot(
        mini_acid_, audio_guard_, voice, *melody, bank, pattern);
    switch (saved) {
        case Result::Saved:
            // Slot named as on the synth page: bank letter + Q..I position.
            std::snprintf(toast, sizeof(toast), "GRAB %uN > SYN %c %c%d",
                          notes,
                          static_cast<char>('A' + voice),
                          static_cast<char>('A' + bank), pattern + 1);
            break;
        case Result::AcceptFailed:
            std::snprintf(toast, sizeof(toast), "GRAB IN %c%d: ALT+ENT SAVE",
                          static_cast<char>('A' + bank), pattern + 1);
            break;
        case Result::NoFreeSlot:
            std::snprintf(toast, sizeof(toast), "NO FREE SLOT ON THIS PAGE");
            break;
        case Result::Unsaved:
            std::snprintf(toast, sizeof(toast), "SAVE OR DISCARD %c FIRST",
                          static_cast<char>('A' + voice));
            break;
        case Result::MoveFailed:
        case Result::MelodyFailed:
        default:
            std::snprintf(toast, sizeof(toast), "GRAB: SLOT BUSY, RETRY");
            break;
    }
    if (saved == Result::Saved || saved == Result::AcceptFailed) {
        service->acknowledgeGrab();
        midiGrabGeneration_ = 0u;
        midiGrabPresented_ = false;
        requestPageTransition(voice == 1 ? WorkflowPages::kSynthB : WorkflowPages::kSynthA,
                              PlayerHubNavigation::kOpenGrabbedMelodyContext);
    } else {
        midiGrabSlot_ = SynthSequencerPage::freeGrabSlot(mini_acid_);
    }
    UI::showToast(toast, 1800);
}
