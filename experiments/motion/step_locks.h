#pragma once
#include "src/performance/knob_automation.h"

namespace Motion {
// One 4/4 bar, 24 PPQN. No interpolation from a neighbouring step.
inline int valueAt(const KnobMotion::Take& t, unsigned lane, unsigned tick) {
    if (lane >= 2 || tick >= 96) return -1;
    for (unsigned i = 0; i < t.count; ++i) {
        const auto& p = t.points[i];
        if (p.lane == lane && p.tick == tick / 6 * 6) return p.value;
    }
    return -1;
}
}
