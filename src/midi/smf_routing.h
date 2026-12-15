#pragma once
#ifndef GROOVEPUTER_SMF_ROUTING_H
#define GROOVEPUTER_SMF_ROUTING_H

#include <cstdint>

namespace GroovePuterMidi {

enum class SmfRoutingMode : uint8_t {
    Seqtrak = 0,
    Raw,
};

struct SmfRoutedNote {
    uint8_t channel{0};
    uint8_t note{0};
    bool mapped{true};
};

enum class SmfDrumTargetKind : uint8_t {
    SeqtrakFixedChannels = 0,
    GeneralMidiCh10 = 1,
    SingleChannelNotes = 2,
    None = 3,
    CircuitTracksCh10 = 4,
};

struct SmfProfileMap {
    uint8_t synth1Channel{7};
    uint8_t synth2Channel{8};
    uint8_t dxChannel{9};
    SmfDrumTargetKind drumKind{SmfDrumTargetKind::SeqtrakFixedChannels};
    uint8_t drumChannel{9};
    uint8_t destinationCount{10};
};

inline constexpr SmfProfileMap seqtrakSmfProfileMap() {
    return SmfProfileMap{7, 8, 9, SmfDrumTargetKind::SeqtrakFixedChannels, 0, 10};
}

inline constexpr SmfProfileMap generalMidiSmfProfileMap() {
    return SmfProfileMap{0, 1, 2, SmfDrumTargetKind::GeneralMidiCh10, 9, 16};
}

inline constexpr SmfProfileMap reaperSmfProfileMap() {
    return SmfProfileMap{1, 3, 2, SmfDrumTargetKind::SingleChannelNotes, 0, 16};
}

inline constexpr SmfProfileMap genericMelodicSmfProfileMap() {
    return SmfProfileMap{0, 1, 2, SmfDrumTargetKind::None, 0, 16};
}

inline constexpr SmfProfileMap rolandS1SmfProfileMap() {
    return SmfProfileMap{2, 3, 2, SmfDrumTargetKind::None, 0, 16};
}

inline constexpr SmfProfileMap rolandP6SmfProfileMap() {
    return SmfProfileMap{3, 2, 3, SmfDrumTargetKind::SingleChannelNotes, 10, 16};
}

inline constexpr SmfProfileMap circuitTracksSmfProfileMap() {
    return SmfProfileMap{0, 1, 2, SmfDrumTargetKind::CircuitTracksCh10, 9, 16};
}

inline constexpr uint8_t applySmfVelocityBoost(uint8_t velocity,
                                                uint8_t boost) {
    if (velocity == 0) return 0;
    const uint16_t boosted = static_cast<uint16_t>(velocity) + boost;
    return static_cast<uint8_t>(boosted > 127u ? 127u : boosted);
}

inline constexpr uint8_t nextSmfVelocityBoost(uint8_t current) {
    switch (current) {
        case 0: return 8;
        case 8: return 16;
        case 16: return 24;
        case 24: return 32;
        case 32: return 48;
        default: return 0;
    }
}

inline constexpr SmfRoutedNote routeSmfNote(SmfRoutingMode mode,
                                             uint8_t sourceChannel,
                                             uint8_t sourceNote) {
    sourceChannel = sourceChannel > 15 ? 15 : sourceChannel;
    if (mode == SmfRoutingMode::Raw) {
        return SmfRoutedNote{sourceChannel, sourceNote};
    }

    // General MIDI drums use CH10. SEQTRAK Native uses one fixed-note track
    // per drum role on CH1..7.
    if (sourceChannel == 9) {
        switch (sourceNote) {
            case 35:
            case 36: return SmfRoutedNote{0, 60};  // kick
            case 38:
            case 40: return SmfRoutedNote{1, 60};  // snare
            case 39: return SmfRoutedNote{2, 60};  // clap
            case 42:
            case 44: return SmfRoutedNote{3, 60};  // closed/pedal hat
            case 46: return SmfRoutedNote{4, 60};  // open hat
            case 47:
            case 48:
            case 50:
            case 49:
            case 51:
            case 52:
            case 53:
            case 55:
            case 57:
            case 59: return SmfRoutedNote{6, 60};  // high tom/cymbal
            default: return SmfRoutedNote{5, 60};  // tom/percussion
        }
    }

    // SEQTRAK melodic destinations are distinct instruments. DX is never a
    // generic catch-all: source CH1/CH2/CH3 explicitly select SYNTH1/SYNTH2/DX.
    // Extra source channels have no deterministic SEQTRAK destination. Drop
    // them before the scheduler queue instead of spending USB bandwidth on an
    // unused channel. A per-track override can expose them explicitly.
    if (sourceChannel == 0) return SmfRoutedNote{7, sourceNote};   // SYNTH1
    if (sourceChannel == 1) return SmfRoutedNote{8, sourceNote};   // SYNTH2
    if (sourceChannel == 2) return SmfRoutedNote{9, sourceNote};   // DX
    return SmfRoutedNote{0, sourceNote, false};                    // UNMAPPED
}

inline constexpr SmfRoutedNote routeSmfNoteToSeqtrakDestination(
        int8_t destinationChannel,
        uint8_t sourceNote) {
    if (destinationChannel < 0 || destinationChannel > 9) {
        return SmfRoutedNote{0, sourceNote, false};
    }
    const uint8_t channel = static_cast<uint8_t>(destinationChannel);
    const uint8_t note = channel <= 6u ? 60u : sourceNote;
    return SmfRoutedNote{channel, note};
}

inline constexpr SmfRoutedNote routeSmfTrackNote(
        SmfRoutingMode mode,
        uint8_t sourceChannel,
        uint8_t sourceNote,
        int8_t destinationOverride) {
    if (mode == SmfRoutingMode::Seqtrak && destinationOverride >= 0) {
        return routeSmfNoteToSeqtrakDestination(destinationOverride, sourceNote);
    }
    return routeSmfNote(mode, sourceChannel, sourceNote);
}

inline constexpr SmfRoutedNote routeSmfNoteWithMap(SmfRoutingMode mode,
                                                    const SmfProfileMap& map,
                                                    uint8_t sourceChannel,
                                                    uint8_t sourceNote) {
    sourceChannel = sourceChannel > 15 ? 15 : sourceChannel;
    if (mode == SmfRoutingMode::Raw) {
        return SmfRoutedNote{sourceChannel, sourceNote, true};
    }

    if (sourceChannel == 9) {
        switch (map.drumKind) {
            case SmfDrumTargetKind::SeqtrakFixedChannels:
                return routeSmfNote(SmfRoutingMode::Seqtrak, 9, sourceNote);
            case SmfDrumTargetKind::GeneralMidiCh10:
                return SmfRoutedNote{9, sourceNote, true};
            case SmfDrumTargetKind::SingleChannelNotes:
                return SmfRoutedNote{
                    static_cast<uint8_t>(map.drumChannel > 15 ? 0 : map.drumChannel),
                    (map.drumChannel == 10u)
                        ? static_cast<uint8_t>(48u + (sourceNote % 8u))
                        : sourceNote,
                    true};
            case SmfDrumTargetKind::CircuitTracksCh10: {
                uint8_t circuitNote = 65u;  // OpenHat / Toms / Cymbals (Drum 4)
                switch (sourceNote) {
                    case 35:
                    case 36:
                        circuitNote = 60u;  // Kick (Drum 1)
                        break;
                    case 37:
                    case 38:
                    case 39:
                    case 40:
                        circuitNote = 62u;  // Snare / Clap / Rim (Drum 2)
                        break;
                    case 42:
                    case 44:
                        circuitNote = 64u;  // ClosedHat / PedalHat (Drum 3)
                        break;
                    default:
                        circuitNote = 65u;
                        break;
                }
                return SmfRoutedNote{9u, circuitNote, true};
            }
            case SmfDrumTargetKind::None:
            default:
                return SmfRoutedNote{0, sourceNote, false};
        }
    }

    if (sourceChannel == 0) return SmfRoutedNote{map.synth1Channel, sourceNote, true};
    if (sourceChannel == 1) return SmfRoutedNote{map.synth2Channel, sourceNote, true};
    if (sourceChannel == 2) return SmfRoutedNote{map.dxChannel, sourceNote, true};
    return SmfRoutedNote{0, sourceNote, false};
}

inline constexpr SmfRoutedNote routeSmfTrackNoteWithMap(
        SmfRoutingMode mode,
        const SmfProfileMap& map,
        uint8_t sourceChannel,
        uint8_t sourceNote,
        int8_t destinationOverride) {
    if (mode == SmfRoutingMode::Raw) {
        return routeSmfNoteWithMap(mode, map, sourceChannel, sourceNote);
    }
    if (destinationOverride >= 0) {
        if (map.drumKind == SmfDrumTargetKind::SeqtrakFixedChannels) {
            return routeSmfNoteToSeqtrakDestination(destinationOverride, sourceNote);
        }
        const uint8_t dest = static_cast<uint8_t>(destinationOverride);
        if (dest < map.destinationCount && dest < 16u) {
            return SmfRoutedNote{dest, sourceNote, true};
        }
        return SmfRoutedNote{0, sourceNote, false};
    }
    return routeSmfNoteWithMap(mode, map, sourceChannel, sourceNote);
}

inline constexpr const char* smfDestinationLabelForMap(const SmfProfileMap& map,
                                                       uint8_t channel) {
    if (map.drumKind == SmfDrumTargetKind::SeqtrakFixedChannels) {
        switch (channel) {
            case 0: return "KICK";
            case 1: return "SNARE";
            case 2: return "CLAP";
            case 3: return "HAT-C";
            case 4: return "HAT-O";
            case 5: return "PERC";
            case 6: return "CYM";
            case 7: return "SYN1";
            case 8: return "SYN2";
            case 9: return "DX";
            default: return nullptr;
        }
    }
    if (map.drumKind == SmfDrumTargetKind::SingleChannelNotes &&
        map.drumChannel == 0u &&
        map.synth1Channel == 1u) {
        switch (channel) {
            case 0: return "DRUMS";
            case 1: return "BASS";
            case 2: return "CHORDS";
            case 3: return "MELODY";
            default: return nullptr;
        }
    }
    if (map.drumKind == SmfDrumTargetKind::SingleChannelNotes &&
        map.drumChannel == 10u &&
        map.synth1Channel == 3u) {
        if (channel == 3u) return "GRAN";
        if (channel == 10u) return "PADS";
        return nullptr;
    }
    if (map.drumKind == SmfDrumTargetKind::None &&
        map.synth1Channel == 2u &&
        map.synth2Channel == 3u) {
        return channel == 2u ? "S-1" : nullptr;
    }
    if (map.drumKind == SmfDrumTargetKind::CircuitTracksCh10) {
        switch (channel) {
            case 0: return "SYN1";
            case 1: return "SYN2";
            case 2: return "MIDI1";
            case 9: return "DRUMS";
            default: return nullptr;
        }
    }
    if (map.drumKind == SmfDrumTargetKind::GeneralMidiCh10) {
        return channel == 9u ? "DRUMS" : nullptr;
    }
    return nullptr;
}

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_SMF_ROUTING_H
