// Play pressed while a file loads starts it when its routes arrive.
#include <cassert>
#include <cstdio>

#include "src/midi/smf_pending_start.h"
#include "src/midi/smf_track_route_profile_runtime.h"

using namespace GroovePuterMidi;
using Poll = SmfPendingStart::Poll;

int main() {
    SmfPendingStart start;
    assert(start.poll(true, 0) == Poll::Idle);

    // The order on the device: Load, Play, then the UI task restores the routes.
    SmfTrackRouteProfileRuntime routes;
    SmfTrackRouteProfileIdentity identity{};
    identity.pathHash = 1u;
    identity.contentHash = 2u;
    identity.fileSize = 1024u;
    identity.trackCount = 3u;
    assert(routes.requestLoad(identity, 7u));
    start.request(960, 100);
    assert(start.poll(routes.readyFor(7u), 102) == Poll::Wait);
    uint32_t generation = 0;
    assert(routes.takeLoadRequest(identity, generation));
    routes.completeLoad(generation, true);
    assert(start.poll(routes.readyFor(7u), 140) == Poll::Start);
    assert(start.tick() == 960);
    assert(start.poll(true, 141) == Poll::Idle);  // once

    // A seek moves the start. Pressing Space again does not restart the timer.
    start.request(0, 1000);
    start.retarget(1920);
    assert(start.tick() == 1920);
    start.request(1920, 2500);
    assert(start.poll(false, 1000 + SmfPendingStart::kTimeoutMs - 1) == Poll::Wait);
    assert(start.poll(false, 1000 + SmfPendingStart::kTimeoutMs) == Poll::Expired);
    assert(!start.pending() && start.poll(true, 9000) == Poll::Idle);

    // Stop, Pause and Panic drop it, and a later seek cannot bring it back.
    start.request(5, 0);
    start.clear();
    start.retarget(9);
    assert(start.poll(true, 1) == Poll::Idle);

    // millis() wraps after 49 days.
    start.request(1, UINT32_MAX - 10);
    assert(start.poll(false, 20) == Poll::Wait);
    assert(start.poll(true, 21) == Poll::Start);
    std::puts("SMF pending start: PASS");
}
