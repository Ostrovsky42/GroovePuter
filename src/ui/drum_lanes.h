#pragma once

#include <string>
#include "scenes.h"
#include "drum_lane_order.h"

namespace GroovePuterUi {

static_assert(DrumPatternSet::kVoices == 8, "Update the drum lane map");

inline bool drumLayered(const DrumPatternSet& pattern, int step) {
    return step >= 0 && step < DrumPattern::kSteps &&
           pattern.voices[4].steps[step].hit && pattern.voices[6].steps[step].hit;
}

inline int drumCellVoice(const DrumPatternSet& pattern, int lane, int step) {
    if (lane == kPerc1Lane && step >= 0 && step < DrumPattern::kSteps &&
        !pattern.voices[4].steps[step].hit &&
        (pattern.voices[6].steps[step].hit || pattern.voices[4].steps[step].prefersRim()))
        return 6;
    return drumLaneVoice(lane);
}

// KPR-77 has no local Rim. Keep existing hits editable but do not place
// a silent hit when an empty step still remembers Rim from another kit.
inline int drumEditableVoice(const DrumPatternSet& pattern, int lane, int step, const std::string& kit) {
    const int voice = drumCellVoice(pattern, lane, step);
    return voice == 6 && !pattern.voices[6].steps[step].hit && kit == "KPR77" ? 4 : voice;
}

}  // namespace GroovePuterUi
