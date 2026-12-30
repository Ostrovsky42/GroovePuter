#pragma once
#ifndef GROOVEPUTER_EXTERNAL_DRUM_LANE_H
#define GROOVEPUTER_EXTERNAL_DRUM_LANE_H

#include <cstdint>

namespace GroovePuterInput {

enum class ExternalDrumMapKind : uint8_t {
    Seqtrak7Lane = 0,
    GeneralMidiCh10 = 1,
    SingleChannelCh1 = 2,
    Disabled = 3,
};

struct ExternalDrumRoute {
    bool mapped{false};
    uint8_t lane{0};
    uint8_t channel{0};
    uint8_t note{60};
};

// Shared pitch-class -> 7-lane drum index layout used by every external
// keyboard and drum-routing path.
inline constexpr int8_t externalDrumLaneIndexForNote(uint8_t note) {
    switch (note % 12u) {
        case 0: case 1: return 0;              // kick
        case 2: return 1;                      // snare
        case 3: case 4: return 2;              // clap
        case 5: case 6: return 3;              // hat 1
        case 7: case 8: case 10: return 4;     // hat 2 / open hat
        case 9: return 5;                      // perc 1
        case 11: return 6;                     // perc 2
        default: return -1;
    }
}

inline constexpr uint8_t externalDrumGmNoteForLane(uint8_t lane) {
    switch (lane) {
        case 0: return 36;
        case 1: return 38;
        case 2: return 39;
        case 3: return 42;
        case 4: return 46;
        case 5: return 43;
        case 6: return 47;
        default: return 60;
    }
}

// One note-class -> SEQTRAK drum lane layout for every external keyboard path
// (PERFORM, Host MIDI IN dispatcher, USB output thru). Pure, no state.
inline constexpr bool externalDrumLaneForNote(uint8_t note, uint8_t& zeroBasedLane) {
    const int8_t lane = externalDrumLaneIndexForNote(note);
    if (lane < 0) return false;
    zeroBasedLane = static_cast<uint8_t>(lane);
    return true;
}

inline constexpr ExternalDrumRoute externalDrumRouteForNote(
        ExternalDrumMapKind kind,
        uint8_t note) {
    if (kind == ExternalDrumMapKind::Disabled) {
        return ExternalDrumRoute{false, 0, 0, 60};
    }
    const int8_t laneIndex = externalDrumLaneIndexForNote(note);
    if (laneIndex < 0) {
        return ExternalDrumRoute{false, 0, 0, 60};
    }
    const uint8_t lane = static_cast<uint8_t>(laneIndex);
    switch (kind) {
        case ExternalDrumMapKind::Seqtrak7Lane:
            return ExternalDrumRoute{true, lane, lane, 60};
        case ExternalDrumMapKind::GeneralMidiCh10:
            return ExternalDrumRoute{true, lane, 9, externalDrumGmNoteForLane(lane)};
        case ExternalDrumMapKind::SingleChannelCh1:
            return ExternalDrumRoute{true, lane, 0, externalDrumGmNoteForLane(lane)};
        case ExternalDrumMapKind::Disabled:
        default:
            return ExternalDrumRoute{false, 0, 0, 60};
    }
}

}  // namespace GroovePuterInput

#endif  // GROOVEPUTER_EXTERNAL_DRUM_LANE_H
