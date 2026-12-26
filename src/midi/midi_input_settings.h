#pragma once
#ifndef GROOVEPUTER_MIDI_INPUT_SETTINGS_H
#define GROOVEPUTER_MIDI_INPUT_SETTINGS_H

#include <cstdint>
#include "midi_input_dispatcher.h"

namespace GroovePuterMidi::MidiInputSettings {
constexpr uint8_t kSettingsVersion = 1u;
constexpr uint8_t kSettingsMagic = 0xA7u;

inline MidiInputRoutingConfig defaultRoutingConfig() {
    return MidiInputRoutingConfig{};
}

inline uint32_t encodeRoutingConfig(const MidiInputRoutingConfig& config) {
    const uint8_t payload = static_cast<uint8_t>(
        (config.enabled ? 0x01u : 0u) |
        (config.channelMode == MidiInputChannelMode::Single ? 0x02u : 0u) |
        ((config.channel & 0x0Fu) << 2u) |
        ((static_cast<uint8_t>(config.target) & 0x03u) << 6u));
    return (static_cast<uint32_t>(kSettingsMagic) << 24u) |
           (static_cast<uint32_t>(kSettingsVersion) << 16u) |
           payload;
}

inline bool decodeRoutingConfig(uint32_t word, MidiInputRoutingConfig& out) {
    if (static_cast<uint8_t>(word >> 24u) != kSettingsMagic ||
        static_cast<uint8_t>(word >> 16u) != kSettingsVersion ||
        (word & 0x0000FF00u) != 0u) {
        out = defaultRoutingConfig();
        return false;
    }
    const uint8_t payload = static_cast<uint8_t>(word & 0xFFu);
    MidiInputRoutingConfig candidate{};
    candidate.enabled = (payload & 0x01u) != 0u;
    candidate.channelMode = (payload & 0x02u) != 0u
        ? MidiInputChannelMode::Single : MidiInputChannelMode::Omni;
    candidate.channel = static_cast<uint8_t>((payload >> 2u) & 0x0Fu);
    const uint8_t target = static_cast<uint8_t>((payload >> 6u) & 0x03u);
    if (target > static_cast<uint8_t>(MidiInputTarget::Perform)) {
        out = defaultRoutingConfig();
        return false;
    }
    candidate.target = static_cast<MidiInputTarget>(target);
    if (!MidiInputDispatcher::isValidConfig(candidate)) {
        out = defaultRoutingConfig();
        return false;
    }
    out = candidate;
    return true;
}

// Stable byte layout, independent of enum size, alignment and host endianness.
using RouteRecord = std::array<uint8_t, 37>;
inline uint8_t routeChecksum(const RouteRecord& data) {
    uint8_t crc = 0;
    for (size_t i = 0; i + 1 < data.size(); ++i) {
        crc ^= data[i];
        for (int j = 0; j < 8; ++j) crc = (crc << 1) ^ ((crc & 0x80) ? 7 : 0);
    }
    return crc;
}

inline RouteRecord encodeRoutes(const MidiInputRoutingConfig& config) {
    RouteRecord data{kSettingsMagic, 2, static_cast<uint8_t>(encodeRoutingConfig(config)),
                     static_cast<uint8_t>(config.multi | (config.stepEntry << 1))};
    size_t i = 4;
    for (auto& port : config.routes) for (auto route : port) data[i++] = route;
    data.back() = routeChecksum(data);
    return data;
}

inline bool decodeRoutes(const RouteRecord& data, MidiInputRoutingConfig& out) {
    out = {};
    if (data[0] != kSettingsMagic || data[1] != 2 || data[3] > 3 ||
        data.back() != routeChecksum(data)) return false;
    MidiInputRoutingConfig candidate{};
    if (!decodeRoutingConfig(encodeRoutingConfig({}) | data[2], candidate)) return false;
    candidate.multi = data[3] & 1;
    candidate.stepEntry = data[3] & 2;
    size_t i = 4;
    for (auto& port : candidate.routes) for (auto& route : port) route = data[i++];
    if (!MidiInputDispatcher::isValidConfig(candidate)) return false;
    out = candidate;
    return true;
}
}  // namespace GroovePuterMidi::MidiInputSettings

#endif
