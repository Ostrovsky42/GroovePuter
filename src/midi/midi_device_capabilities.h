#pragma once
#ifndef GROOVEPUTER_MIDI_DEVICE_CAPABILITIES_H
#define GROOVEPUTER_MIDI_DEVICE_CAPABILITIES_H

#include <cstdint>

#include "midi_companion_settings.h"
#include "midi_device_profile_descriptor.h"
#include "midi_transport_capabilities.h"

namespace GroovePuterMidi {

enum class MidiDrumMappingKind : uint8_t {
    None = 0,
    SeqtrakNative,
    GeneralMidiPercussion,
    UserDefined,
    DeviceSpecific,
};

enum class MidiReceiverModeControl : uint8_t {
    None = 0,
    SeqtrakCc26,
};

struct MidiDeviceCapabilities {
    MidiDeviceProfile profile{MidiDeviceProfile::Custom};
    MidiDrumMappingKind drumMapping{MidiDrumMappingKind::UserDefined};
    MidiTransportCapabilities transport{};
    MidiReceiverModeControl receiverModeControl{MidiReceiverModeControl::None};
    bool fixedSynthChannelDefaults{false};
    bool vendorSpecificControls{false};
    bool supportsStandardSoundPresets{false};
    bool hasDeepStudio{false};
    MidiPhysicalTopology topology{MidiPhysicalTopology::BridgeRequired};
    MidiRecommendedWire recommendedWire{MidiRecommendedWire::UsbAndDin};
};

constexpr MidiDeviceCapabilities midiDeviceCapabilitiesForProfile(
        MidiDeviceProfile profile) {
    MidiDeviceCapabilities capabilities{};
    const bool known = isKnownMidiDeviceProfile(static_cast<uint8_t>(profile));
    capabilities.profile = known ? profile : MidiDeviceProfile::Custom;
    capabilities.transport = known
        ? midiTransportCapabilitiesForProfile(capabilities.profile)
        : conservativeCustomTransportCapabilities();

    const DeviceProfileDescriptor& descriptor =
        deviceProfileDescriptor(capabilities.profile);
    capabilities.fixedSynthChannelDefaults = descriptor.fixedSynthChannelDefaults;
    capabilities.vendorSpecificControls = descriptor.vendorSpecificControls;
    capabilities.supportsStandardSoundPresets =
        descriptor.supportsStandardSoundPresets;
    capabilities.hasDeepStudio = descriptor.hasDeepStudio;
    capabilities.topology = descriptor.topology;
    capabilities.recommendedWire = descriptor.recommendedWire;

    switch (capabilities.profile) {
        case MidiDeviceProfile::SeqtrakNative:
            capabilities.drumMapping = MidiDrumMappingKind::SeqtrakNative;
            capabilities.receiverModeControl = MidiReceiverModeControl::SeqtrakCc26;
            return capabilities;
        case MidiDeviceProfile::GeneralMidi:
            capabilities.drumMapping = MidiDrumMappingKind::GeneralMidiPercussion;
            return capabilities;
        case MidiDeviceProfile::GenericMidi:
            capabilities.drumMapping = MidiDrumMappingKind::None;
            return capabilities;
        case MidiDeviceProfile::Custom:
            capabilities.drumMapping = MidiDrumMappingKind::UserDefined;
            return capabilities;
        case MidiDeviceProfile::Reaper:
            capabilities.drumMapping = MidiDrumMappingKind::GeneralMidiPercussion;
            return capabilities;
        case MidiDeviceProfile::Fm1:
            capabilities.drumMapping = MidiDrumMappingKind::None;
            return capabilities;
        case MidiDeviceProfile::RolandS1:
            capabilities.drumMapping = MidiDrumMappingKind::None;
            return capabilities;
        case MidiDeviceProfile::RolandP6:
            capabilities.drumMapping = MidiDrumMappingKind::DeviceSpecific;
            return capabilities;
        case MidiDeviceProfile::CircuitTracks:
            capabilities.drumMapping = MidiDrumMappingKind::DeviceSpecific;
            return capabilities;
    }

    capabilities.drumMapping = MidiDrumMappingKind::UserDefined;
    return capabilities;
}

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_MIDI_DEVICE_CAPABILITIES_H
