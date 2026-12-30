#pragma once
#ifndef GROOVEPUTER_MIDI_DEVICE_PROFILE_UI_H
#define GROOVEPUTER_MIDI_DEVICE_PROFILE_UI_H

#include <cstdint>

#include "src/midi/midi_companion_settings.h"
#include "src/midi/midi_device_profile_descriptor.h"

namespace GroovePuterUi {
namespace MidiDeviceProfileUi {

using GroovePuterMidi::MidiDeviceProfile;

constexpr uint8_t kUnsetPreview = 0xFF;

static_assert(GroovePuterMidi::deviceProfileDescriptor(
                  MidiDeviceProfile::SeqtrakNative)
                  .selectable,
              "SEQTRAK must be selectable");
static_assert(GroovePuterMidi::deviceProfileDescriptor(
                  MidiDeviceProfile::GeneralMidi)
                  .selectable,
              "GM must be selectable");
static_assert(GroovePuterMidi::deviceProfileDescriptor(
                  MidiDeviceProfile::GenericMidi)
                  .selectable,
              "GENERIC must be selectable");
static_assert(!GroovePuterMidi::deviceProfileDescriptor(
                   MidiDeviceProfile::Custom)
                   .selectable,
              "CUSTOM must remain display-only");
static_assert(GroovePuterMidi::deviceProfileDescriptor(
                  MidiDeviceProfile::Reaper)
                  .selectable,
              "REAPER must be selectable");
static_assert(GroovePuterMidi::deviceProfileDescriptor(
                  MidiDeviceProfile::Fm1)
                  .selectable,
              "FM-1 must be selectable");
static_assert(GroovePuterMidi::deviceProfileDescriptor(
                  MidiDeviceProfile::RolandS1)
                  .selectable,
              "Roland S-1 must be selectable");
static_assert(GroovePuterMidi::deviceProfileDescriptor(
                  MidiDeviceProfile::RolandP6)
                  .selectable,
              "Roland P-6 must be selectable");
static_assert(GroovePuterMidi::deviceProfileDescriptor(
                  MidiDeviceProfile::CircuitTracks)
                  .selectable,
              "Circuit Tracks must be selectable");

inline bool isKnownProfile(MidiDeviceProfile profile) {
    return GroovePuterMidi::isKnownMidiDeviceProfile(
        static_cast<uint8_t>(profile));
}

inline const char* shortName(MidiDeviceProfile profile) {
    if (!isKnownProfile(profile)) {
        return GroovePuterMidi::deviceProfileDescriptor(
                   MidiDeviceProfile::SeqtrakNative)
            .shortName;
    }
    return GroovePuterMidi::deviceProfileDescriptor(profile).shortName;
}

inline uint8_t encodePreview(MidiDeviceProfile profile) {
    return static_cast<uint8_t>(profile);
}

inline MidiDeviceProfile profileFromPreview(
        uint8_t raw,
        MidiDeviceProfile fallback) {
    const auto profile = static_cast<MidiDeviceProfile>(raw);
    return isKnownProfile(profile) ? profile : fallback;
}

inline MidiDeviceProfile stepSelectableProfile(
        MidiDeviceProfile current,
        int delta) {
    using GroovePuterMidi::kSelectableMidiDeviceProfiles;
    constexpr int kCount = static_cast<int>(
        sizeof(kSelectableMidiDeviceProfiles) /
        sizeof(kSelectableMidiDeviceProfiles[0]));

    int index = -1;
    for (int i = 0; i < kCount; ++i) {
        if (kSelectableMidiDeviceProfiles[i] == current) {
            index = i;
            break;
        }
    }

    // CUSTOM is display-only until a dedicated custom route editor exists.
    // Leaving it with an arrow moves into the supported preset cycle without
    // ever advertising CUSTOM as a selectable preset.
    if (index < 0) {
        return delta < 0 ? kSelectableMidiDeviceProfiles[kCount - 1]
                         : kSelectableMidiDeviceProfiles[0];
    }

    const int direction = delta < 0 ? -1 : 1;
    index = (index + direction + kCount) % kCount;
    return kSelectableMidiDeviceProfiles[index];
}

}  // namespace MidiDeviceProfileUi
}  // namespace GroovePuterUi

#endif  // GROOVEPUTER_MIDI_DEVICE_PROFILE_UI_H
