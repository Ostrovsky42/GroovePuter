#pragma once
#ifndef GROOVEPUTER_MIDI_DEVICE_PROFILE_DESCRIPTOR_H
#define GROOVEPUTER_MIDI_DEVICE_PROFILE_DESCRIPTOR_H

#include <array>
#include <cstddef>
#include <cstdint>

#include "midi_companion_settings.h"
#include "transport_clock_source.h"

namespace GroovePuterMidi {

enum class MidiPhysicalTopology : uint8_t {
    DirectUsb = 0,
    DinTrs = 1,
    BridgeRequired = 2,
};

enum class MidiRecommendedWire : uint8_t {
    Usb = 0,
    Din = 1,
    UsbAndDin = 2,
};

struct DeviceProfileDescriptor {
    MidiDeviceProfile id;
    const char* name;
    const char* shortName;
    const char* externalClockLabel;
    bool selectable;
    MidiPhysicalTopology topology;
    MidiRecommendedWire recommendedWire;
    uint8_t synthAChannel;
    uint8_t synthBChannel;
    uint8_t dxChannel;
    std::array<DrumMidiRoute, kMidiDrumVoiceCount> drumRoutes;
    bool fixedSynthChannelDefaults;
    bool vendorSpecificControls;
    bool supportsStandardSoundPresets;
    bool hasDeepStudio;
};

namespace detail {

constexpr std::array<DrumMidiRoute, kMidiDrumVoiceCount> makeSeqtrakDrumRoutes() {
    return {{
        {true, 0, 60},  // Kick
        {true, 1, 60},  // Snare
        {true, 3, 60},  // ClosedHat
        {true, 4, 60},  // OpenHat
        {true, 5, 60},  // MidTom
        {true, 6, 60},  // HighTom
        {true, 5, 60},  // Rim
        {true, 2, 60},  // Clap
    }};
}

constexpr std::array<DrumMidiRoute, kMidiDrumVoiceCount> makeGmNoteDrumRoutes(
        uint8_t channel) {
    return {{
        {true, channel, 36},  // Kick
        {true, channel, 38},  // Snare
        {true, channel, 42},  // ClosedHat
        {true, channel, 46},  // OpenHat
        {true, channel, 43},  // MidTom
        {true, channel, 47},  // HighTom
        {true, channel, 37},  // Rim
        {true, channel, 39},  // Clap
    }};
}

constexpr std::array<DrumMidiRoute, kMidiDrumVoiceCount> makeRolandP6PadDrumRoutes() {
    // Roland AIRA Compact P-6 sample pads listen on CH11 (0-based 10), notes 48..95.
    constexpr uint8_t kP6PadChannel = 10;
    return {{
        {true, kP6PadChannel, 48},  // Kick (Pad A1)
        {true, kP6PadChannel, 49},  // Snare (Pad A2)
        {true, kP6PadChannel, 50},  // ClosedHat (Pad A3)
        {true, kP6PadChannel, 51},  // OpenHat (Pad A4)
        {true, kP6PadChannel, 52},  // MidTom (Pad A5)
        {true, kP6PadChannel, 53},  // HighTom (Pad A6)
        {true, kP6PadChannel, 54},  // Rim (Pad B1)
        {true, kP6PadChannel, 55},  // Clap (Pad B2)
    }};
}

constexpr std::array<DrumMidiRoute, kMidiDrumVoiceCount> makeCircuitTracksDrumRoutes() {
    // Novation Circuit Tracks drums share CH10 (0-based 9) with notes 60, 62, 64, 65.
    constexpr uint8_t kCircuitDrumChannel = 9;
    return {{
        {true, kCircuitDrumChannel, 60},  // Kick (Drum 1)
        {true, kCircuitDrumChannel, 62},  // Snare (Drum 2)
        {true, kCircuitDrumChannel, 64},  // ClosedHat (Drum 3)
        {true, kCircuitDrumChannel, 65},  // OpenHat (Drum 4)
        {true, kCircuitDrumChannel, 64},  // MidTom (Drum 3)
        {true, kCircuitDrumChannel, 65},  // HighTom (Drum 4)
        {true, kCircuitDrumChannel, 62},  // Rim (Drum 2)
        {true, kCircuitDrumChannel, 62},  // Clap (Drum 2)
    }};
}

constexpr std::array<DrumMidiRoute, kMidiDrumVoiceCount> makeDisabledDrumRoutes() {
    return {{
        {false, 0, 60},
        {false, 0, 60},
        {false, 0, 60},
        {false, 0, 60},
        {false, 0, 60},
        {false, 0, 60},
        {false, 0, 60},
        {false, 0, 60},
    }};
}

}  // namespace detail

constexpr std::size_t kMidiDeviceProfileCount = 9;

inline constexpr std::array<DeviceProfileDescriptor, kMidiDeviceProfileCount>
    kDeviceProfileDescriptors = {{
        {
            MidiDeviceProfile::SeqtrakNative,
            "SEQTRAK NATIVE",
            "SEQTRAK",
            "SEQ MASTER",
            true,
            MidiPhysicalTopology::DirectUsb,
            MidiRecommendedWire::Usb,
            7,
            8,
            9,
            detail::makeSeqtrakDrumRoutes(),
            true,
            true,
            true,
            true,
        },
        {
            MidiDeviceProfile::GeneralMidi,
            "GENERAL MIDI",
            "GM",
            "EXT MASTER",
            true,
            MidiPhysicalTopology::BridgeRequired,
            MidiRecommendedWire::UsbAndDin,
            0,
            1,
            2,
            detail::makeGmNoteDrumRoutes(9),
            true,
            false,
            true,
            false,
        },
        {
            MidiDeviceProfile::Custom,
            "CUSTOM",
            "CUSTOM",
            "EXT MASTER",
            false,
            MidiPhysicalTopology::BridgeRequired,
            MidiRecommendedWire::UsbAndDin,
            7,
            8,
            9,
            detail::makeSeqtrakDrumRoutes(),
            false,
            false,
            false,
            false,
        },
        {
            MidiDeviceProfile::GenericMidi,
            "GENERIC MIDI",
            "GENERIC",
            "EXT MASTER",
            true,
            MidiPhysicalTopology::BridgeRequired,
            MidiRecommendedWire::UsbAndDin,
            0,
            1,
            2,
            detail::makeDisabledDrumRoutes(),
            false,
            false,
            false,
            false,
        },
        {
            MidiDeviceProfile::Reaper,
            "REAPER DAW",
            "REAPER",
            "EXT MASTER",
            true,
            MidiPhysicalTopology::DirectUsb,
            MidiRecommendedWire::Usb,
            1,
            3,
            2,
            detail::makeGmNoteDrumRoutes(0),
            true,
            false,
            true,
            false,
        },
        {
            MidiDeviceProfile::Fm1,
            "FM-1 DIN",
            "FM-1",
            "EXT MASTER",
            true,
            MidiPhysicalTopology::DinTrs,
            MidiRecommendedWire::Din,
            0,
            1,
            2,
            detail::makeDisabledDrumRoutes(),
            true,
            false,
            true,
            false,
        },
        {
            MidiDeviceProfile::RolandS1,
            "ROLAND S-1",
            "S-1",
            "EXT MASTER",
            true,
            MidiPhysicalTopology::DinTrs,
            MidiRecommendedWire::Din,
            2,
            3,
            2,
            detail::makeDisabledDrumRoutes(),
            true,
            false,
            true,
            false,
        },
        {
            MidiDeviceProfile::RolandP6,
            "ROLAND P-6",
            "P-6",
            "EXT MASTER",
            true,
            MidiPhysicalTopology::DinTrs,
            MidiRecommendedWire::Din,
            3,
            2,
            3,
            detail::makeRolandP6PadDrumRoutes(),
            true,
            false,
            false,
            false,
        },
        {
            MidiDeviceProfile::CircuitTracks,
            "CIRCUIT TRACKS",
            "CIRCUIT",
            "EXT MASTER",
            true,
            MidiPhysicalTopology::DinTrs,
            MidiRecommendedWire::Din,
            0,
            1,
            2,
            detail::makeCircuitTracksDrumRoutes(),
            true,
            false,
            false,
            false,
        },
    }};

constexpr bool isKnownMidiDeviceProfile(uint8_t raw) {
    return raw < kMidiDeviceProfileCount;
}

constexpr const DeviceProfileDescriptor& deviceProfileDescriptor(
        MidiDeviceProfile profile) {
    const uint8_t raw = static_cast<uint8_t>(profile);
    if (!isKnownMidiDeviceProfile(raw)) {
        return kDeviceProfileDescriptors[static_cast<std::size_t>(
            MidiDeviceProfile::Custom)];
    }
    return kDeviceProfileDescriptors[raw];
}

inline constexpr MidiDeviceProfile kSelectableMidiDeviceProfiles[] = {
    MidiDeviceProfile::SeqtrakNative,
    MidiDeviceProfile::GeneralMidi,
    MidiDeviceProfile::GenericMidi,
    MidiDeviceProfile::Reaper,
    MidiDeviceProfile::Fm1,
    MidiDeviceProfile::RolandS1,
    MidiDeviceProfile::RolandP6,
    MidiDeviceProfile::CircuitTracks,
};

inline constexpr const char* transportClockSourceNameForProfile(
        TransportClockSource source,
        MidiDeviceProfile profile) {
    return transportClockSourceNameForExternalLabel(
        source, deviceProfileDescriptor(profile).externalClockLabel);
}

static_assert(kDeviceProfileDescriptors[0].id == MidiDeviceProfile::SeqtrakNative,
              "Descriptor index 0 must be SeqtrakNative");
static_assert(kDeviceProfileDescriptors[1].id == MidiDeviceProfile::GeneralMidi,
              "Descriptor index 1 must be GeneralMidi");
static_assert(kDeviceProfileDescriptors[2].id == MidiDeviceProfile::Custom,
              "Descriptor index 2 must be Custom");
static_assert(kDeviceProfileDescriptors[3].id == MidiDeviceProfile::GenericMidi,
              "Descriptor index 3 must be GenericMidi");
static_assert(kDeviceProfileDescriptors[4].id == MidiDeviceProfile::Reaper,
              "Descriptor index 4 must be Reaper");
static_assert(kDeviceProfileDescriptors[5].id == MidiDeviceProfile::Fm1,
              "Descriptor index 5 must be Fm1");
static_assert(kDeviceProfileDescriptors[6].id == MidiDeviceProfile::RolandS1,
              "Descriptor index 6 must be RolandS1");
static_assert(kDeviceProfileDescriptors[7].id == MidiDeviceProfile::RolandP6,
              "Descriptor index 7 must be RolandP6");
static_assert(kDeviceProfileDescriptors[8].id == MidiDeviceProfile::CircuitTracks,
              "Descriptor index 8 must be CircuitTracks");

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_MIDI_DEVICE_PROFILE_DESCRIPTOR_H
