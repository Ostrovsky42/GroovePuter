#include <cassert>
#include <cstdint>
#include <cstring>

#include "src/midi/transport_clock_source.h"

using namespace GroovePuterMidi;

int main() {
    assert(normalizeTransportClockSource(0) ==
           TransportClockSource::GroovePuterInternal);
    assert(normalizeTransportClockSource(1) ==
           TransportClockSource::SeqtrakExternal);
    assert(normalizeTransportClockSource(1) == TransportClockSource::UsbExternal);
    assert(normalizeTransportClockSource(2) == TransportClockSource::DinExternal);
    assert(normalizeTransportClockSource(3) ==
           TransportClockSource::GroovePuterInternal);
    assert(normalizeTransportClockSource(255) ==
           TransportClockSource::GroovePuterInternal);

    assert(std::strcmp(
               transportClockSourceName(
                   TransportClockSource::GroovePuterInternal),
               "GP MASTER") == 0);
    assert(std::strcmp(
               transportClockSourceName(
                   TransportClockSource::SeqtrakExternal),
               "USB MASTER") == 0);

    assert(std::strcmp(transportClockSourceName(TransportClockSource::DinExternal),
                       "DIN MASTER") == 0);
    assert(!isExternalClockSource(TransportClockSource::GroovePuterInternal));
    assert(!isExternalClockSource(static_cast<TransportClockSource>(255)));
    assert(isExternalClockSource(TransportClockSource::UsbExternal));
    assert(isExternalClockSource(TransportClockSource::DinExternal));
    assert(!transportClockSourcePublishesOutboundClock(
        TransportClockSource::DinExternal));
    assert(transportClockSourcePublishesOutboundClock(
        TransportClockSource::GroovePuterInternal));
    assert(!transportClockSourcePublishesOutboundClock(
        TransportClockSource::SeqtrakExternal));
    return 0;
}
