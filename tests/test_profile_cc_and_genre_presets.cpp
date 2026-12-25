#include <cassert>
#include <cstdio>
#include <cstring>

#include "src/midi/cutoff_sweep.h"
#include "src/midi/genre_sound_preset.h"
#include "src/midi/midi_device_capabilities.h"
#include "src/ui/genre_sound_hint.h"
#include "src/ui/midi_device_profile_ui.h"

namespace {

using GroovePuterMidi::MidiDeviceCapabilities;
using GroovePuterMidi::MidiDeviceProfile;
using GroovePuterMidi::MidiDrumMappingKind;
using GroovePuterMidi::MidiPhysicalTopology;
using GroovePuterMidi::MidiReceiverModeControl;
using GroovePuterMidi::MidiRecommendedWire;
using GroovePuterMidi::controllerOfferedForProfile;
using GroovePuterMidi::deviceProfileDescriptor;
using GroovePuterMidi::kControllerCount;
using GroovePuterMidi::kControllers;
using GroovePuterMidi::midiDeviceCapabilitiesForProfile;

constexpr MidiDeviceProfile kAllProfiles[] = {
    MidiDeviceProfile::SeqtrakNative,
    MidiDeviceProfile::GeneralMidi,
    MidiDeviceProfile::Custom,
    MidiDeviceProfile::GenericMidi,
    MidiDeviceProfile::Reaper,
    MidiDeviceProfile::Fm1,
    MidiDeviceProfile::RolandS1,
    MidiDeviceProfile::RolandP6,
    MidiDeviceProfile::CircuitTracks,
};

// Compile-time verification that controllerOfferedForProfile and
// midiDeviceCapabilitiesForProfile remain pure constexpr in flash.
static_assert(controllerOfferedForProfile(0, MidiDeviceProfile::SeqtrakNative),
              "CUTOFF offered on SeqtrakNative");
static_assert(controllerOfferedForProfile(9, MidiDeviceProfile::SeqtrakNative),
              "EQ HI offered on SeqtrakNative");
static_assert(controllerOfferedForProfile(10, MidiDeviceProfile::SeqtrakNative),
              "EQ LO offered on SeqtrakNative");
static_assert(!controllerOfferedForProfile(9, MidiDeviceProfile::Reaper),
              "EQ HI gated off on Reaper");
static_assert(!controllerOfferedForProfile(10, MidiDeviceProfile::Fm1),
              "EQ LO gated off on Fm1");
static_assert(!controllerOfferedForProfile(-1, MidiDeviceProfile::SeqtrakNative),
              "Negative controller index rejected");
static_assert(!controllerOfferedForProfile(kControllerCount,
                                           MidiDeviceProfile::SeqtrakNative),
              "Out-of-bounds controller index rejected");
static_assert(midiDeviceCapabilitiesForProfile(MidiDeviceProfile::Reaper)
                  .supportsStandardSoundPresets,
              "Reaper supports standard sound presets");
static_assert(!midiDeviceCapabilitiesForProfile(MidiDeviceProfile::Reaper)
                   .hasDeepStudio,
              "Reaper has no deep studio");
static_assert(midiDeviceCapabilitiesForProfile(MidiDeviceProfile::SeqtrakNative)
                  .hasDeepStudio,
              "SeqtrakNative owns deep studio");

void testControllerOfferedForAllProfiles() {
    static_assert(kControllerCount == 11,
                  "Expected 9 standard controllers + 2 vendor EQ controllers");
    for (MidiDeviceProfile profile : kAllProfiles) {
        const bool expectVendor =
            profile == MidiDeviceProfile::SeqtrakNative;
        int offered = 0;
        for (int index = 0; index < kControllerCount; ++index) {
            const bool isOffered =
                controllerOfferedForProfile(index, profile);
            if (index < 9) {
                assert(!kControllers[index].vendor);
                assert(isOffered);
            } else {
                assert(kControllers[index].vendor);
                assert(kControllers[index].number == 20 ||
                       kControllers[index].number == 21);
                assert(isOffered == expectVendor);
            }
            if (isOffered) ++offered;
        }
        assert(offered == (expectVendor ? 11 : 9));
        assert(!controllerOfferedForProfile(-1, profile));
        assert(!controllerOfferedForProfile(kControllerCount, profile));
    }
}

void testProfileCapabilitiesAndDescriptors() {
    for (MidiDeviceProfile profile : kAllProfiles) {
        const MidiDeviceCapabilities caps =
            midiDeviceCapabilitiesForProfile(profile);
        const bool expectedStandardPresets =
            profile == MidiDeviceProfile::SeqtrakNative ||
            profile == MidiDeviceProfile::GeneralMidi ||
            profile == MidiDeviceProfile::Reaper ||
            profile == MidiDeviceProfile::Fm1 ||
            profile == MidiDeviceProfile::RolandS1;
        assert(caps.supportsStandardSoundPresets == expectedStandardPresets);
        assert(caps.hasDeepStudio ==
               (profile == MidiDeviceProfile::SeqtrakNative));
        assert(caps.vendorSpecificControls ==
               (profile == MidiDeviceProfile::SeqtrakNative));
        assert(caps.receiverModeControl ==
               (profile == MidiDeviceProfile::SeqtrakNative
                    ? MidiReceiverModeControl::SeqtrakCc26
                    : MidiReceiverModeControl::None));
    }

    const MidiDeviceCapabilities reaperCaps =
        midiDeviceCapabilitiesForProfile(MidiDeviceProfile::Reaper);
    assert(reaperCaps.drumMapping == MidiDrumMappingKind::GeneralMidiPercussion);
    assert(reaperCaps.topology == MidiPhysicalTopology::DirectUsb);
    assert(reaperCaps.recommendedWire == MidiRecommendedWire::Usb);
    assert(reaperCaps.transport.clockTx);
    assert(reaperCaps.transport.startTx);
    assert(reaperCaps.transport.stopTx);
    assert(reaperCaps.transport.continueTx);
    assert(reaperCaps.transport.songPositionTx);

    const auto& reaperDesc = deviceProfileDescriptor(MidiDeviceProfile::Reaper);
    assert(reaperDesc.synthAChannel == 1);  // CH2
    assert(reaperDesc.synthBChannel == 3);  // CH4
    assert(reaperDesc.dxChannel == 2);      // CH3
    constexpr uint8_t kExpectedGmNotes[GroovePuterMidi::kMidiDrumVoiceCount] = {
        36, 38, 42, 46, 43, 47, 37, 39,
    };
    for (std::size_t i = 0; i < GroovePuterMidi::kMidiDrumVoiceCount; ++i) {
        assert(reaperDesc.drumRoutes[i].enabled);
        assert(reaperDesc.drumRoutes[i].channel == 0);  // CH1
        assert(reaperDesc.drumRoutes[i].note == kExpectedGmNotes[i]);
    }

    const MidiDeviceCapabilities fm1Caps =
        midiDeviceCapabilitiesForProfile(MidiDeviceProfile::Fm1);
    assert(fm1Caps.drumMapping == MidiDrumMappingKind::None);
    assert(fm1Caps.topology == MidiPhysicalTopology::DinTrs);
    assert(fm1Caps.recommendedWire == MidiRecommendedWire::Din);
    assert(fm1Caps.transport.clockTx);
    assert(fm1Caps.transport.startTx);
    assert(fm1Caps.transport.stopTx);
    assert(!fm1Caps.transport.continueTx);
    assert(!fm1Caps.transport.songPositionTx);

    const auto& fm1Desc = deviceProfileDescriptor(MidiDeviceProfile::Fm1);
    assert(fm1Desc.synthAChannel == 0);  // CH1
    assert(fm1Desc.synthBChannel == 1);  // CH2
    assert(fm1Desc.dxChannel == 2);      // CH3
    for (const auto& drumRoute : fm1Desc.drumRoutes) {
        assert(!drumRoute.enabled);
    }
}

void testShortNamesAndGenrePresetCompatibility() {
    assert(std::strcmp(GroovePuterUi::MidiDeviceProfileUi::shortName(
                           MidiDeviceProfile::SeqtrakNative),
                       "SEQTRAK") == 0);
    assert(std::strcmp(GroovePuterUi::MidiDeviceProfileUi::shortName(
                           MidiDeviceProfile::GeneralMidi),
                       "GM") == 0);
    assert(std::strcmp(GroovePuterUi::MidiDeviceProfileUi::shortName(
                           MidiDeviceProfile::Custom),
                       "CUSTOM") == 0);
    assert(std::strcmp(GroovePuterUi::MidiDeviceProfileUi::shortName(
                           MidiDeviceProfile::GenericMidi),
                       "GENERIC") == 0);
    assert(std::strcmp(GroovePuterUi::MidiDeviceProfileUi::shortName(
                           MidiDeviceProfile::Reaper),
                       "REAPER") == 0);
    assert(std::strcmp(GroovePuterUi::MidiDeviceProfileUi::shortName(
                           MidiDeviceProfile::Fm1),
                       "FM-1") == 0);
    assert(std::strcmp(GroovePuterUi::MidiDeviceProfileUi::shortName(
                           MidiDeviceProfile::RolandS1),
                       "S-1") == 0);
    assert(std::strcmp(GroovePuterUi::MidiDeviceProfileUi::shortName(
                           MidiDeviceProfile::RolandP6),
                       "P-6") == 0);
    assert(std::strcmp(GroovePuterUi::MidiDeviceProfileUi::shortName(
                           MidiDeviceProfile::CircuitTracks),
                       "CIRCUIT") == 0);

    for (MidiDeviceProfile profile : kAllProfiles) {
        const bool supportsPresets =
            midiDeviceCapabilitiesForProfile(profile)
                .supportsStandardSoundPresets;
        const char* hint = GenreUi::applyEnterHint(supportsPresets);
        assert(GenreUi::fitsLine(hint));
        if (!supportsPresets) continue;

        for (const GenreSound::Preset& preset : GenreSound::kPresets) {
            GenreSound::Step steps[GenreSound::kStepsPerGenre]{};
            const std::size_t n = GenreSound::stepsFor(
                preset.mode, steps, GenreSound::kStepsPerGenre);
            assert(n == GenreSound::kStepsPerGenre);
            for (std::size_t i = 0; i < n; ++i) {
                assert(controllerOfferedForProfile(
                    steps[i].controller, profile));
            }
        }
    }
}

}  // namespace

int main() {
    testControllerOfferedForAllProfiles();
    testProfileCapabilitiesAndDescriptors();
    testShortNamesAndGenrePresetCompatibility();
    std::printf("profile CC and genre presets: PASS\n");
    return 0;
}
