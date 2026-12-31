#pragma once

#include <cstddef>
#include <cstdint>
#include "src/midi/midi_realtime_word.h"

// Monitor only. The main loop publishes the latest beat; the audio callback
// adds a short decaying pulse AFTER recording and before the device output.
// No note events, project state, transport mutations, or DSP voice ownership.
class MonitorClick {
public:
    void request(uint8_t beat) {
        if (!beat) return;
        command_.storeRelease(((command_.loadRelaxed() + 2u) & ~1u) | (beat == 2));
    }

    void mix(int16_t* pcm, std::size_t frames) {
        const uint32_t command = command_.loadAcquire();
        if (command != seen_) {
            seen_ = command;
            remaining_ = 256;  // about 12 ms at the device's 22.05 kHz
        }
        // Beat and bar have distinct pitches. Fade to zero and saturate.
        const unsigned halfPeriod = (seen_ & 1u) ? 6u : 9u;
        for (std::size_t i = 0; i < frames && remaining_; ++i, --remaining_) {
            const int pulse = ((remaining_ / halfPeriod) & 1u) ? 13 : -13;
            const int sample = pcm[i] + pulse * remaining_;
            pcm[i] = static_cast<int16_t>(sample < -32768 ? -32768 : sample > 32767 ? 32767 : sample);
        }
    }
private:
    MidiRealtimeWord command_{};
    uint32_t seen_{0};
    uint16_t remaining_{0};
};
