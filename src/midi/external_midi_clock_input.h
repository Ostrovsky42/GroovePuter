#pragma once

#include "external_midi_transport_event_queue.h"

namespace GroovePuterMidi {

// MidiDispatchTask is the only producer. Count pulses before queue shedding
// so the tracker can distinguish dropped clocks from a slower master.
class ExternalMidiClockInput {
public:
    template<class InvalidateSession>
    bool push(ExternalMidiTransportEventQueue& queue, TransportClockSource selected,
              bool followEnabled, TransportClockSource port,
              ExternalMidiTransportEventType type,
              uint32_t timestampMicros, InvalidateSession invalidateSession) {
        using Type = ExternalMidiTransportEventType;
        // USB Studio writes require a stopped device even when a different
        // clock drives playback. A DIN transport cannot invalidate that read.
        if (port == TransportClockSource::UsbExternal &&
            (type == Type::Start || type == Type::Continue)) {
            invalidateSession();
        }
        if (!isExternalClockSource(selected)) {
            masterIgnored_.incrementRelaxed();
            return false;
        }
        if (port != selected) {
            otherPortIgnored_.incrementRelaxed();
            return false;
        }
        if (type == Type::Clock) {
            return queue.tryPushClock(timestampMicros, ++pulseOrdinal_, port);
        }
        // An action received while FOLLOW was off must not take effect if
        // the user enables FOLLOW before the audio task drains this queue.
        if (!followEnabled) return false;
        return queue.tryPushCritical(type, timestampMicros, pulseOrdinal_, port);
    }

    uint32_t masterIgnoredCount() const { return masterIgnored_.loadRelaxed(); }
    uint32_t otherPortIgnoredCount() const { return otherPortIgnored_.loadRelaxed(); }

private:
    uint32_t pulseOrdinal_{0};
    MidiRealtimeWord masterIgnored_;
    MidiRealtimeWord otherPortIgnored_;
};

}  // namespace GroovePuterMidi
