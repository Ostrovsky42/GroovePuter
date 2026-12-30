#pragma once
#ifndef GROOVEPUTER_SMF_EFFECTIVE_ROUTE_H
#define GROOVEPUTER_SMF_EFFECTIVE_ROUTE_H

#include <cstdint>
#include <cstdio>

#include "smf_routing.h"
#include "smf_track_inspector.h"
#include "smf_track_output_route.h"

// Where a SMF track actually sounds, for display: AUTO resolved through the
// same rule the producer applies (routeSmfNote), so a track whose source
// channel has no SEQTRAK destination reads OFF instead of AUTO. Display only;
// routing itself stays in smf_routing.h / the producer.
namespace GroovePuterMidi {

enum class SmfEffectiveRouteKind : uint8_t {
    Off = 0,     // nothing reaches the wire (SEQTRAK, unmapped source channel)
    Output,      // one SEQTRAK output 0..9
    DrumSplit,   // GM drums (CH10) split over the drum outputs 0..6
    Multi,       // several source channels, routed per channel
    Raw,         // RAW routing: source channel passes through
};

struct SmfEffectiveRoute {
    SmfEffectiveRouteKind kind{SmfEffectiveRouteKind::Off};
    int8_t output{-1};        // Output: 0..9
    int8_t rawChannel{-1};    // Raw: 0..15, -1 when several channels
    bool overridden{false};   // a per-track choice, not AUTO
};

inline constexpr SmfEffectiveRoute resolveSmfEffectiveRouteWithMap(
        bool rawRouting,
        const SmfProfileMap& map,
        int8_t primaryChannel,
        bool multiChannel,
        int8_t destinationOverride) {
    SmfEffectiveRoute route{};
    if (rawRouting) {
        route.kind = SmfEffectiveRouteKind::Raw;
        route.rawChannel = primaryChannel;
        return route;
    }
    const uint8_t maxOverrideCount =
        map.drumKind == SmfDrumTargetKind::SeqtrakFixedChannels
            ? kSmfSeqtrakOutputChannelCount
            : (map.destinationCount > 16u ? 16u : map.destinationCount);
    if (destinationOverride >= 0 &&
        static_cast<uint8_t>(destinationOverride) < maxOverrideCount) {
        route.kind = SmfEffectiveRouteKind::Output;
        route.output = destinationOverride;
        route.overridden = true;
        return route;
    }
    if (multiChannel) {
        route.kind = SmfEffectiveRouteKind::Multi;
        return route;
    }
    if (primaryChannel < 0 || primaryChannel > 15) return route;
    if (primaryChannel == 9 &&
        map.drumKind == SmfDrumTargetKind::SeqtrakFixedChannels) {
        route.kind = SmfEffectiveRouteKind::DrumSplit;
        return route;
    }
    const SmfRoutedNote routed = routeSmfNoteWithMap(
        SmfRoutingMode::Seqtrak,
        map,
        static_cast<uint8_t>(primaryChannel),
        60);
    if (!routed.mapped) return route;
    route.kind = SmfEffectiveRouteKind::Output;
    route.output = static_cast<int8_t>(routed.channel);
    return route;
}

inline SmfEffectiveRoute resolveSmfEffectiveRouteWithMap(
        bool rawRouting,
        const SmfProfileMap& map,
        const SmfTrackInfoSnapshot* info,
        int8_t destinationOverride) {
    const int8_t primary =
        info ? static_cast<int8_t>(info->primaryChannel()) : -1;
    const bool multi = info && info->usesMultipleChannels();
    return resolveSmfEffectiveRouteWithMap(
        rawRouting, map, primary, multi, destinationOverride);
}

inline SmfEffectiveRoute effectiveSmfTrackRoute(bool rawRouting,
                                                const SmfProfileMap& map,
                                                const SmfTrackInfoSnapshot* info,
                                                int8_t destinationOverride) {
    return resolveSmfEffectiveRouteWithMap(
        rawRouting, map, info, destinationOverride);
}

inline SmfEffectiveRoute effectiveSmfTrackRoute(bool rawRouting,
                                                const SmfTrackInfoSnapshot* info,
                                                int8_t destinationOverride) {
    return resolveSmfEffectiveRouteWithMap(
        rawRouting, seqtrakSmfProfileMap(), info, destinationOverride);
}

// How much of a track leaves the device. SEQTRAK AUTO has no output for most
// source channels, and those notes are dropped without a trace.
enum class SmfTrackReach : uint8_t { None = 0, Part, All };

inline SmfTrackReach smfTrackReach(bool rawRouting,
                                   const SmfTrackInfoSnapshot& info,
                                   int8_t destinationOverride) {
    const SmfEffectiveRoute route =
        effectiveSmfTrackRoute(rawRouting, &info, destinationOverride);
    if (route.kind == SmfEffectiveRouteKind::Off) return SmfTrackReach::None;
    if (route.kind != SmfEffectiveRouteKind::Multi) return SmfTrackReach::All;
    bool any = false;
    bool all = true;
    for (uint8_t channel = 0; channel < 16u; ++channel) {
        if ((info.channelMask & (uint16_t{1} << channel)) == 0u) continue;
        const bool mapped =
            routeSmfNote(SmfRoutingMode::Seqtrak, channel, 60).mapped;
        any |= mapped;
        all &= mapped;
    }
    return !any ? SmfTrackReach::None : all ? SmfTrackReach::All : SmfTrackReach::Part;
}

inline const char* seqtrakOutputName(int8_t output) {
    static constexpr const char* kNames[kSmfSeqtrakOutputChannelCount] = {
        "KICK", "SNARE", "CLAP", "HAT-C", "HAT-O",
        "PERC", "CYM", "SYN1", "SYN2", "DX",
    };
    if (output < 0 || output >= static_cast<int8_t>(kSmfSeqtrakOutputChannelCount)) {
        return "?";
    }
    return kNames[output];
}

// Short label (at most 5 characters): SYN1, DX, KICK, DRUM, MULTI, OFF, C03.
inline void formatEffectiveSmfRoute(const SmfEffectiveRoute& route,
                                    char* output,
                                    std::size_t outputSize) {
    if (!output || outputSize == 0u) return;
    switch (route.kind) {
        case SmfEffectiveRouteKind::Output:
            std::snprintf(output, outputSize, "%s", seqtrakOutputName(route.output));
            return;
        case SmfEffectiveRouteKind::DrumSplit:
            std::snprintf(output, outputSize, "DRUM");
            return;
        case SmfEffectiveRouteKind::Multi:
            std::snprintf(output, outputSize, "MULTI");
            return;
        case SmfEffectiveRouteKind::Raw:
            if (route.rawChannel < 0) std::snprintf(output, outputSize, "C--");
            else std::snprintf(output, outputSize, "C%02d", route.rawChannel + 1);
            return;
        case SmfEffectiveRouteKind::Off:
        default:
            std::snprintf(output, outputSize, "OFF");
            return;
    }
}

inline void formatEffectiveSmfRoute(const SmfEffectiveRoute& route,
                                    const SmfProfileMap& map,
                                    char* output,
                                    std::size_t outputSize) {
    if (!output || outputSize == 0u) return;
    if (route.kind == SmfEffectiveRouteKind::Output) {
        if (route.output < 0 || route.output >= 16) {
            std::snprintf(output, outputSize, "?");
            return;
        }
        const char* label = smfDestinationLabelForMap(
            map, static_cast<uint8_t>(route.output));
        if (label) {
            std::snprintf(output, outputSize, "%s", label);
        } else {
            std::snprintf(output, outputSize, "C%02d", route.output + 1);
        }
        return;
    }
    formatEffectiveSmfRoute(route, output, outputSize);
}

inline void formatEffectiveSmfRouteWithMap(const SmfEffectiveRoute& route,
                                           const SmfProfileMap& map,
                                           char* output,
                                           std::size_t outputSize) {
    formatEffectiveSmfRoute(route, map, output, outputSize);
}

// SYN1/SYN2/DX play one part each: two unmuted tracks on one of them mix two
// parts into one instrument, which is what used to be found by ear.
inline bool smfOutputIsMelodic(int8_t output) {
    return output >= 7 && output <= 9;
}

inline constexpr bool smfOutputIsMelodic(const SmfProfileMap& map,
                                         int8_t output) {
    if (output < 0 || output >= 16) return false;
    const uint8_t ch = static_cast<uint8_t>(output);
    switch (map.drumKind) {
        case SmfDrumTargetKind::SeqtrakFixedChannels:
            return ch == map.synth1Channel ||
                   ch == map.synth2Channel ||
                   ch == map.dxChannel;
        case SmfDrumTargetKind::GeneralMidiCh10:
            return ch != 9u;
        case SmfDrumTargetKind::SingleChannelNotes:
            return ch != map.drumChannel;
        case SmfDrumTargetKind::None:
            return true;
        default:
            return false;
    }
}

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_SMF_EFFECTIVE_ROUTE_H
