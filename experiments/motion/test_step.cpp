// One sparse gesture cannot be replayed by interpolating around the whole loop.
#include "src/performance/knob_automation.h"
#include <cstdio>
#ifndef BEFORE_LOCKS
#include "step_locks.h"
#endif

int main() {
    auto& r = KnobMotion::recorder();
    const uint8_t params[] = {0, 12, 0, 0};
    r.arm(1, 0, params, 3);
    r.advance(0);
    r.manual(0, 0, 103, 30);
    r.manual(0, 12, 79, 90);
    r.advance(96);
    int errors = 0;
    for (int tick = 0; tick < 96; ++tick) {
        for (int lane = 0; lane < 2; ++lane) {
#ifdef BEFORE_LOCKS
            int actual = r.take.at(lane, tick);
#else
            int actual = Motion::valueAt(r.take, lane, tick);
#endif
            const int expected = tick / 6 == (lane ? 15 : 5) ? (lane ? 79 : 103) : -1;
            errors += actual != expected;
        }
    }
    std::printf("sparse lock mismatches=%d/192\n", errors);
    return errors != 0;
}
