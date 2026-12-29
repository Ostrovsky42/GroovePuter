#pragma once

#include <cstdint>

namespace GroovePuterMidi {

// All scheduled sources share this frame projection. Deadlines use wrapping
// microseconds, just like the hardware timer. A future block has no anchor yet.
inline bool midiEventDeadline(uint32_t sequence, uint16_t frame,
                              uint32_t anchorSequence, uint32_t anchorUs,
                              uint32_t blockUs, uint32_t sampleRate,
                              uint32_t& deadlineUs) {
    const auto delta = static_cast<int32_t>(sequence - anchorSequence);
    if (delta > 0) return false;
    const auto frameUs = static_cast<uint32_t>(1000000ULL * frame / sampleRate);
    deadlineUs = anchorUs + static_cast<uint32_t>(delta) * blockUs + frameUs;
    return true;
}

// deadlineFor() projects every pending event from the latest audio block.
// When I2S catches up after a long render, two callbacks can be much closer
// than a block. Pulling the whole timeline back in one jump then makes a
// previously future Clock look stale. Limit the pull per callback during
// internal playback only. There is no independent timer or pulse synthesis.
class MidiPlaybackAnchor {
public:
    uint32_t advance(uint32_t sequence, uint32_t rawUs, uint32_t blockUs,
                     bool internalPlayback) {
        // Match the dispatcher's final wait window, well below the 5 ms
        // expiry threshold. Never extend a stopped or externally locked run.
        constexpr uint32_t kMaxPullUs = 1500;
        uint32_t result = rawUs;
        if (active_ && internalPlayback && sequence == lastSequence_ + 1u) {
            const uint32_t projected = lastUs_ + blockUs;
            const int32_t pull = static_cast<int32_t>(projected - rawUs);
            if (pull > static_cast<int32_t>(kMaxPullUs)) {
                // A queue prefill or a sustained burst of short callbacks
                // cannot accumulate more than one block of phase correction.
                const uint32_t correction = static_cast<uint32_t>(pull) - kMaxPullUs;
                result += correction < blockUs ? correction : blockUs;
            }
        }
        lastSequence_ = sequence;
        lastUs_ = result;
        active_ = internalPlayback;
        return result;
    }

private:
    uint32_t lastSequence_{};
    uint32_t lastUs_{};
    bool active_{};
};

}  // namespace GroovePuterMidi
