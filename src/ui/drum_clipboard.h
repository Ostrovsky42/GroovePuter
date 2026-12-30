#pragma once

#include "scenes.h"

namespace GroovePuterUi {

// Paste musical fields, never Song ownership or a tone belonging to another
// lane. An explicit cross-lane paste starts on the receiving lane's main tone.
inline void pasteDrumStep(DrumStep& dest, const DrumStep& src, int voice, bool sameLane) {
    const auto flags = dest.unused;
    dest = src;
    dest.unused = flags;
    if (voice == 4) dest.setPrefersRim(sameLane && src.prefersRim());
    if (voice == 5) dest.setCymbal(sameLane && src.isCymbal());
}

inline void pasteDrumSteps(DrumPatternSet& dest, const DrumPatternSet& src) {
    for (int v = 0; v < DrumPatternSet::kVoices; ++v)
        for (int s = 0; s < DrumPattern::kSteps; ++s)
            pasteDrumStep(dest.voices[v].steps[s], src.voices[v].steps[s], v, true);
}

}  // namespace GroovePuterUi
