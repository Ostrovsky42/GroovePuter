#pragma once
#ifndef GROOVEPUTER_TRANSPORT_CLOCK_SOURCE_H
#define GROOVEPUTER_TRANSPORT_CLOCK_SOURCE_H

#include <cstdint>

namespace GroovePuterMidi {

enum class TransportClockSource : uint8_t {
    GroovePuterInternal = 0,
    UsbExternal = 1,
    SeqtrakExternal = UsbExternal,  // Legacy schema-v2 external clock.
    DinExternal = 2,
};

inline constexpr bool isExternalClockSource(TransportClockSource source) {
    return source == TransportClockSource::UsbExternal ||
           source == TransportClockSource::DinExternal;
}

inline constexpr TransportClockSource normalizeTransportClockSource(
        uint8_t raw) {
    const auto source = static_cast<TransportClockSource>(raw);
    return isExternalClockSource(source) ? source
                                         : TransportClockSource::GroovePuterInternal;
}

inline constexpr TransportClockSource nextTransportClockSource(
        TransportClockSource source) {
    if (source == TransportClockSource::GroovePuterInternal)
        return TransportClockSource::UsbExternal;
    if (source == TransportClockSource::UsbExternal)
        return TransportClockSource::DinExternal;
    return TransportClockSource::GroovePuterInternal;
}

inline constexpr const char* transportClockSourceName(
        TransportClockSource source) {
    if (source == TransportClockSource::UsbExternal) return "USB MASTER";
    if (source == TransportClockSource::DinExternal) return "DIN MASTER";
    return "GP MASTER";
}

inline constexpr const char* transportClockSourceNameForExternalLabel(
        TransportClockSource source,
        const char* externalLabel) {
    return isExternalClockSource(source)
        ? (externalLabel != nullptr ? externalLabel : "EXT MASTER")
        : "GP MASTER";
}

inline constexpr bool transportClockSourcePublishesOutboundClock(
        TransportClockSource source) {
    return source == TransportClockSource::GroovePuterInternal;
}

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_TRANSPORT_CLOCK_SOURCE_H
