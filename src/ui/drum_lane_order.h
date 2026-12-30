#pragma once

namespace GroovePuterUi {

// Display order is independent of the existing project, mixer and MIDI IDs.
// PERC 1 has two backing voices so old simultaneous hits remain independent.
constexpr int kDrumLaneCount = 7;
constexpr int kPerc1Lane = 5;
constexpr int kPerc2Lane = 6;

constexpr int drumLaneVoice(int lane) {
    constexpr int voices[] = {0, 1, 7, 2, 3, 4, 5};
    return lane >= 0 && lane < kDrumLaneCount ? voices[lane] : -1;
}

constexpr int drumVoiceLane(int voice) {
    constexpr int lanes[] = {0, 1, 3, 4, 5, 6, 5, 2};
    return voice >= 0 && voice < 8 ? lanes[voice] : -1;
}

}  // namespace GroovePuterUi
