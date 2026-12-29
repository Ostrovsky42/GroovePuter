#pragma once

#include <cstdint>

namespace GroovePuterMidi {

class UsbMidiPacketPacer {
public:
    explicit constexpr UsbMidiPacketPacer(uint32_t spacingMicros)
        : spacingMicros_(spacingMicros) {}

    uint32_t waitMicros(uint32_t nowMicros) const {
        if (!armed_) return 0;
        const uint32_t elapsed = nowMicros - lastAttemptMicros_;
        return elapsed < spacingMicros_ ? spacingMicros_ - elapsed : 0;
    }

    bool ready(uint32_t nowMicros) const { return waitMicros(nowMicros) == 0; }

    void recordAttempt(uint32_t nowMicros) {
        lastAttemptMicros_ = nowMicros;
        armed_ = true;
    }

    void reset() {
        armed_ = false;
        lastAttemptMicros_ = 0;
    }

private:
    uint32_t spacingMicros_{0};
    uint32_t lastAttemptMicros_{0};
    bool armed_{false};
};

}  // namespace GroovePuterMidi
