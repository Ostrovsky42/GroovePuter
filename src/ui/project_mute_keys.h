#pragma once

#include <cstdint>
#include "drum_lane_order.h"

namespace GroovePuterUi {

// Only the visible order changes. Scene flags, mixer bits and MIDI keep their IDs.
constexpr char kProjectMuteKeys[] = "1234567890";
constexpr int kProjectMuteCount = sizeof(kProjectMuteKeys) - 1;
constexpr int kDxMuteTrack = 10;
constexpr int kPerc1Track = 2 + drumLaneVoice(kPerc1Lane);
constexpr int kRimTrack = 2 + 6;
static_assert(kProjectMuteCount == 3 + kDrumLaneCount, "One digit per row");

constexpr bool isProjectMuteKey(char key) {
    return key >= '0' && key <= '9';
}

constexpr int projectRowTrack(int row) {
    if (row < 0 || row >= kProjectMuteCount) return -1;
    if (row < 2) return row;
    return row == 2 ? kDxMuteTrack : 2 + drumLaneVoice(row - 3);
}

constexpr char projectMuteKey(int track) {
    if (track < 0 || track > kDxMuteTrack) return 0;
    if (track == kDxMuteTrack) return '3';
    return kProjectMuteKeys[track < 2 ? track : 3 + drumVoiceLane(track - 2)];
}

constexpr int projectMuteTrack(char key) {
    if (!isProjectMuteKey(key)) return -1;
    return projectRowTrack(key == '0' ? 9 : key - '1');
}

constexpr uint16_t projectTrackMask(int track) {
    if (track < 0 || track > kDxMuteTrack) return 0;
    return (1u << track) | (track == kPerc1Track ? (1u << kRimTrack) : 0);
}

// Hardware key-up reconciliation reports positions, not physical mixer bits.
constexpr uint16_t projectSoloMask(uint16_t digits) {
    uint16_t mask = 0;
    for (int row = 0; row < kProjectMuteCount; ++row)
        if (digits & (1u << row)) mask |= projectTrackMask(projectRowTrack(row));
    return mask;
}

}  // namespace GroovePuterUi
