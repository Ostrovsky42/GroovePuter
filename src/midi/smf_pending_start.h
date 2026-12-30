#pragma once
#ifndef GROOVEPUTER_SMF_PENDING_START_H
#define GROOVEPUTER_SMF_PENDING_START_H

#include <cstdint>

namespace GroovePuterMidi {

// A loaded file may not sound before the UI task has restored its track routes.
// A Play that arrives in that gap used to be refused, so Space pressed while the
// screen still said LOADING was lost. Keep the request and start when the routes
// arrive. Owned by the player task only.
class SmfPendingStart {
public:
    enum class Poll : uint8_t { Idle = 0, Wait, Start, Expired };

    // Restoring routes takes one UI frame. Past this the file will not start.
    static constexpr uint32_t kTimeoutMs = 3000;

    void request(uint32_t tick, uint32_t nowMs) {
        if (!pending_) sinceMs_ = nowMs;
        pending_ = true;
        tick_ = tick;
    }

    // A seek moves the position the waiting start will use.
    void retarget(uint32_t tick) {
        if (pending_) tick_ = tick;
    }

    void clear() { pending_ = false; }
    bool pending() const { return pending_; }
    uint32_t tick() const { return tick_; }

    Poll poll(bool routesReady, uint32_t nowMs) {
        if (!pending_) return Poll::Idle;
        if (routesReady) {
            pending_ = false;
            return Poll::Start;
        }
        if (nowMs - sinceMs_ < kTimeoutMs) return Poll::Wait;
        pending_ = false;
        return Poll::Expired;
    }

private:
    uint32_t tick_{0};
    uint32_t sinceMs_{0};
    bool pending_{false};
};

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_SMF_PENDING_START_H
