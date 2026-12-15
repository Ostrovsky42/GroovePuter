#include <cassert>
#include <cstdint>
#include <cstring>

#include "src/midi/midi_companion_settings.h"
#include "src/midi/midi_companion_settings_codec.h"
#include "src/midi/midi_device_capabilities.h"
#include "src/midi/midi_device_profile_descriptor.h"
#include "src/midi/midi_performance_route_projection.h"
#include "src/midi/midi_transport_capabilities.h"
#include "src/midi/transport_clock_source.h"

using namespace GroovePuterMidi;

namespace {

void testDescriptorRegistryAllSixProfiles() {
    static_assert(kMidiDeviceProfileCount == 9);
    static_assert(sizeof(kSelectableMidiDeviceProfiles) /
                      sizeof(kSelectableMidiDeviceProfiles[0]) ==
                  8);

    static_assert(isKnownMidiDeviceProfile(0));
    static_assert(isKnownMidiDeviceProfile(1));
    static_assert(isKnownMidiDeviceProfile(2));
    static_assert(isKnownMidiDeviceProfile(3));
    static_assert(isKnownMidiDeviceProfile(4));
    static_assert(isKnownMidiDeviceProfile(5));
    static_assert(isKnownMidiDeviceProfile(6));
    static_assert(isKnownMidiDeviceProfile(7));
    static_assert(isKnownMidiDeviceProfile(8));
    static_assert(!isKnownMidiDeviceProfile(9));
    static_assert(!isKnownMidiDeviceProfile(255));

    const auto& seq = deviceProfileDescriptor(MidiDeviceProfile::SeqtrakNative);
    assert(seq.id == MidiDeviceProfile::SeqtrakNative);
    assert(std::strcmp(seq.name, "SEQTRAK NATIVE") == 0);
    assert(std::strcmp(seq.shortName, "SEQTRAK") == 0);
    assert(std::strcmp(seq.externalClockLabel, "SEQ MASTER") == 0);
    assert(seq.selectable);
    assert(seq.topology == MidiPhysicalTopology::DirectUsb);
    assert(seq.recommendedWire == MidiRecommendedWire::Usb);
    assert(seq.synthAChannel == 7 && seq.synthBChannel == 8 && seq.dxChannel == 9);
    assert(seq.fixedSynthChannelDefaults);
    assert(seq.vendorSpecificControls);
    assert(seq.supportsStandardSoundPresets);
    assert(seq.hasDeepStudio);

    const auto& gm = deviceProfileDescriptor(MidiDeviceProfile::GeneralMidi);
    assert(gm.id == MidiDeviceProfile::GeneralMidi);
    assert(std::strcmp(gm.name, "GENERAL MIDI") == 0);
    assert(std::strcmp(gm.shortName, "GM") == 0);
    assert(std::strcmp(gm.externalClockLabel, "EXT MASTER") == 0);
    assert(gm.selectable);
    assert(gm.topology == MidiPhysicalTopology::BridgeRequired);
    assert(gm.recommendedWire == MidiRecommendedWire::UsbAndDin);
    assert(gm.synthAChannel == 0 && gm.synthBChannel == 1 && gm.dxChannel == 2);
    assert(gm.fixedSynthChannelDefaults);
    assert(!gm.vendorSpecificControls);
    assert(gm.supportsStandardSoundPresets);
    assert(!gm.hasDeepStudio);

    const auto& custom = deviceProfileDescriptor(MidiDeviceProfile::Custom);
    assert(custom.id == MidiDeviceProfile::Custom);
    assert(std::strcmp(custom.name, "CUSTOM") == 0);
    assert(std::strcmp(custom.shortName, "CUSTOM") == 0);
    assert(std::strcmp(custom.externalClockLabel, "EXT MASTER") == 0);
    assert(!custom.selectable);
    assert(custom.topology == MidiPhysicalTopology::BridgeRequired);
    assert(custom.recommendedWire == MidiRecommendedWire::UsbAndDin);
    assert(custom.synthAChannel == 7 && custom.synthBChannel == 8 && custom.dxChannel == 9);
    assert(!custom.fixedSynthChannelDefaults);
    assert(!custom.vendorSpecificControls);
    assert(!custom.supportsStandardSoundPresets);
    assert(!custom.hasDeepStudio);

    const auto& generic = deviceProfileDescriptor(MidiDeviceProfile::GenericMidi);
    assert(generic.id == MidiDeviceProfile::GenericMidi);
    assert(std::strcmp(generic.name, "GENERIC MIDI") == 0);
    assert(std::strcmp(generic.shortName, "GENERIC") == 0);
    assert(std::strcmp(generic.externalClockLabel, "EXT MASTER") == 0);
    assert(generic.selectable);
    assert(generic.topology == MidiPhysicalTopology::BridgeRequired);
    assert(generic.recommendedWire == MidiRecommendedWire::UsbAndDin);
    assert(generic.synthAChannel == 0 && generic.synthBChannel == 1 && generic.dxChannel == 2);
    assert(!generic.fixedSynthChannelDefaults);
    assert(!generic.vendorSpecificControls);
    assert(!generic.supportsStandardSoundPresets);
    assert(!generic.hasDeepStudio);

    const auto& reaper = deviceProfileDescriptor(MidiDeviceProfile::Reaper);
    assert(reaper.id == MidiDeviceProfile::Reaper);
    assert(std::strcmp(reaper.name, "REAPER DAW") == 0);
    assert(std::strcmp(reaper.shortName, "REAPER") == 0);
    assert(std::strcmp(reaper.externalClockLabel, "EXT MASTER") == 0);
    assert(reaper.selectable);
    assert(reaper.topology == MidiPhysicalTopology::DirectUsb);
    assert(reaper.recommendedWire == MidiRecommendedWire::Usb);
    assert(reaper.synthAChannel == 1 && reaper.synthBChannel == 3 && reaper.dxChannel == 2);
    assert(reaper.fixedSynthChannelDefaults);
    assert(!reaper.vendorSpecificControls);
    assert(reaper.supportsStandardSoundPresets);
    assert(!reaper.hasDeepStudio);

    const auto& fm1 = deviceProfileDescriptor(MidiDeviceProfile::Fm1);
    assert(fm1.id == MidiDeviceProfile::Fm1);
    assert(std::strcmp(fm1.name, "FM-1 DIN") == 0);
    assert(std::strcmp(fm1.shortName, "FM-1") == 0);
    assert(std::strcmp(fm1.externalClockLabel, "EXT MASTER") == 0);
    assert(fm1.selectable);
    assert(fm1.topology == MidiPhysicalTopology::DinTrs);
    assert(fm1.recommendedWire == MidiRecommendedWire::Din);
    assert(fm1.synthAChannel == 0 && fm1.synthBChannel == 1 && fm1.dxChannel == 2);
    assert(fm1.fixedSynthChannelDefaults);
    assert(!fm1.vendorSpecificControls);
    assert(fm1.supportsStandardSoundPresets);
    assert(!fm1.hasDeepStudio);

    const auto& s1 = deviceProfileDescriptor(MidiDeviceProfile::RolandS1);
    assert(s1.id == MidiDeviceProfile::RolandS1);
    assert(std::strcmp(s1.name, "ROLAND S-1") == 0);
    assert(std::strcmp(s1.shortName, "S-1") == 0);
    assert(s1.selectable);
    assert(s1.topology == MidiPhysicalTopology::DinTrs);
    assert(s1.recommendedWire == MidiRecommendedWire::Din);
    assert(s1.synthAChannel == 2 && s1.synthBChannel == 3 && s1.dxChannel == 2);
    assert(s1.fixedSynthChannelDefaults && s1.supportsStandardSoundPresets && !s1.hasDeepStudio);

    const auto& p6 = deviceProfileDescriptor(MidiDeviceProfile::RolandP6);
    assert(p6.id == MidiDeviceProfile::RolandP6);
    assert(std::strcmp(p6.name, "ROLAND P-6") == 0);
    assert(std::strcmp(p6.shortName, "P-6") == 0);
    assert(p6.selectable);
    assert(p6.topology == MidiPhysicalTopology::DinTrs);
    assert(p6.recommendedWire == MidiRecommendedWire::Din);
    assert(p6.synthAChannel == 3 && p6.synthBChannel == 2 && p6.dxChannel == 3);
    assert(p6.fixedSynthChannelDefaults && !p6.supportsStandardSoundPresets && !p6.hasDeepStudio);
    for (std::size_t i = 0; i < kMidiDrumVoiceCount; ++i) {
        assert(p6.drumRoutes[i].enabled && p6.drumRoutes[i].channel == 10);
        assert(p6.drumRoutes[i].note == 48u + i);
    }

    const auto& circuit = deviceProfileDescriptor(MidiDeviceProfile::CircuitTracks);
    assert(circuit.id == MidiDeviceProfile::CircuitTracks);
    assert(std::strcmp(circuit.name, "CIRCUIT TRACKS") == 0);
    assert(std::strcmp(circuit.shortName, "CIRCUIT") == 0);
    assert(circuit.selectable);
    assert(circuit.topology == MidiPhysicalTopology::DinTrs);
    assert(circuit.recommendedWire == MidiRecommendedWire::Din);
    assert(circuit.synthAChannel == 0 && circuit.synthBChannel == 1 && circuit.dxChannel == 2);
    assert(circuit.fixedSynthChannelDefaults && !circuit.supportsStandardSoundPresets && !circuit.hasDeepStudio);
    assert(circuit.drumRoutes[0].channel == 9 && circuit.drumRoutes[0].note == 60);
    assert(circuit.drumRoutes[1].channel == 9 && circuit.drumRoutes[1].note == 62);
    assert(circuit.drumRoutes[2].channel == 9 && circuit.drumRoutes[2].note == 64);
    assert(circuit.drumRoutes[3].channel == 9 && circuit.drumRoutes[3].note == 65);

    // Unknown profile falls back to Custom descriptor.
    const auto& unknown =
        deviceProfileDescriptor(static_cast<MidiDeviceProfile>(99));
    assert(unknown.id == MidiDeviceProfile::Custom);

    // Selectable list must exclude Custom.
    for (MidiDeviceProfile p : kSelectableMidiDeviceProfiles) {
        assert(p != MidiDeviceProfile::Custom);
        assert(deviceProfileDescriptor(p).selectable);
    }
}

void testSettingsAndCapabilitiesForReaperAndFm1() {
    assert(std::strcmp(midiDeviceProfileName(MidiDeviceProfile::Reaper),
                       "REAPER DAW") == 0);
    assert(std::strcmp(midiDeviceProfileName(MidiDeviceProfile::Fm1),
                       "FM-1 DIN") == 0);

    const MidiOutputSettings reaperSettings =
        makeDefaultMidiOutputSettings(MidiDeviceProfile::Reaper);
    assert(reaperSettings.profile == MidiDeviceProfile::Reaper);
    assert(reaperSettings.liveChannel == 1);
    assert(reaperSettings.synthAChannel == 1);
    assert(reaperSettings.synthBChannel == 3);
    assert(isValidMidiOutputSettings(reaperSettings));
    constexpr uint8_t kGmNotes[kMidiDrumVoiceCount] = {
        36, 38, 42, 46, 43, 47, 37, 39,
    };
    for (std::size_t i = 0; i < kMidiDrumVoiceCount; ++i) {
        assert(reaperSettings.drumRoutes[i].enabled);
        assert(reaperSettings.drumRoutes[i].channel == 0);
        assert(reaperSettings.drumRoutes[i].note == kGmNotes[i]);
    }

    const MidiOutputSettings fm1Settings =
        makeDefaultMidiOutputSettings(MidiDeviceProfile::Fm1);
    assert(fm1Settings.profile == MidiDeviceProfile::Fm1);
    assert(fm1Settings.liveChannel == 0);
    assert(fm1Settings.synthAChannel == 0);
    assert(fm1Settings.synthBChannel == 1);
    assert(isValidMidiOutputSettings(fm1Settings));
    for (const DrumMidiRoute& route : fm1Settings.drumRoutes) {
        assert(!route.enabled);
    }

    constexpr MidiDeviceCapabilities reaperCaps =
        midiDeviceCapabilitiesForProfile(MidiDeviceProfile::Reaper);
    static_assert(reaperCaps.drumMapping ==
                  MidiDrumMappingKind::GeneralMidiPercussion);
    static_assert(reaperCaps.fixedSynthChannelDefaults);
    static_assert(!reaperCaps.vendorSpecificControls);
    static_assert(reaperCaps.supportsStandardSoundPresets);
    static_assert(!reaperCaps.hasDeepStudio);
    static_assert(reaperCaps.topology == MidiPhysicalTopology::DirectUsb);
    static_assert(reaperCaps.recommendedWire == MidiRecommendedWire::Usb);
    static_assert(reaperCaps.transport.clockTx);
    static_assert(reaperCaps.transport.startTx);
    static_assert(reaperCaps.transport.stopTx);
    static_assert(reaperCaps.transport.continueTx);
    static_assert(reaperCaps.transport.songPositionTx);
    static_assert(reaperCaps.transport.continueBehavior ==
                  MidiContinueBehavior::ContinueFromPosition);

    constexpr MidiDeviceCapabilities fm1Caps =
        midiDeviceCapabilitiesForProfile(MidiDeviceProfile::Fm1);
    static_assert(fm1Caps.drumMapping == MidiDrumMappingKind::None);
    static_assert(fm1Caps.fixedSynthChannelDefaults);
    static_assert(!fm1Caps.vendorSpecificControls);
    static_assert(fm1Caps.supportsStandardSoundPresets);
    static_assert(!fm1Caps.hasDeepStudio);
    static_assert(fm1Caps.topology == MidiPhysicalTopology::DinTrs);
    static_assert(fm1Caps.recommendedWire == MidiRecommendedWire::Din);
    static_assert(fm1Caps.transport.clockTx);
    static_assert(fm1Caps.transport.startTx);
    static_assert(fm1Caps.transport.stopTx);
    static_assert(!fm1Caps.transport.continueTx);
    static_assert(!fm1Caps.transport.songPositionTx);
    static_assert(fm1Caps.transport.continueBehavior ==
                  MidiContinueBehavior::RestartFromBeginning);
}

void testTransportRuntimeRoundTrip() {
    MidiTransportCapabilityRuntime runtime;
    assert(runtime.deviceProfile() == MidiDeviceProfile::SeqtrakNative);

    runtime.setDeviceProfile(MidiDeviceProfile::Reaper);
    assert(runtime.deviceProfile() == MidiDeviceProfile::Reaper);
    assert(runtime.capabilities().continueTx);
    assert(runtime.capabilities().songPositionTx);
    assert(runtime.capabilities().continueBehavior ==
           MidiContinueBehavior::ContinueFromPosition);

    runtime.setDeviceProfile(MidiDeviceProfile::Fm1);
    assert(runtime.deviceProfile() == MidiDeviceProfile::Fm1);
    assert(runtime.capabilities().clockTx);
    assert(!runtime.capabilities().continueTx);
    assert(!runtime.capabilities().songPositionTx);
    assert(runtime.capabilities().continueBehavior ==
           MidiContinueBehavior::RestartFromBeginning);

    for (MidiDeviceProfile hardwareProfile : {MidiDeviceProfile::RolandS1,
                                              MidiDeviceProfile::RolandP6,
                                              MidiDeviceProfile::CircuitTracks}) {
        runtime.setDeviceProfile(hardwareProfile);
        assert(runtime.deviceProfile() == hardwareProfile);
        assert(runtime.capabilities().clockTx);
        assert(runtime.capabilities().startTx);
        assert(runtime.capabilities().stopTx);
        assert(!runtime.capabilities().continueTx);
        assert(!runtime.capabilities().songPositionTx);
    }

    runtime.setDeviceProfile(static_cast<MidiDeviceProfile>(99));
    assert(runtime.deviceProfile() == MidiDeviceProfile::SeqtrakNative);
}

void testNvsV2CodecRoundTripReaperAndFm1() {
    static_assert(MidiSettingsCodec::kSchemaVersion == 2);
    static_assert(MidiSettingsCodec::kPayloadSize == 34);
    static_assert(MidiSettingsCodec::kEncodedSize == 46);

    for (MidiDeviceProfile profile :
         {MidiDeviceProfile::Reaper, MidiDeviceProfile::Fm1,
          MidiDeviceProfile::RolandS1, MidiDeviceProfile::RolandP6,
          MidiDeviceProfile::CircuitTracks}) {
        MidiOutputSettings original = makeDefaultMidiOutputSettings(profile);
        original.transportClockSource = TransportClockSource::SeqtrakExternal;
        original.externalFollowEnabled = false;

        const MidiSettingsCodec::EncodedSettings encoded =
            MidiSettingsCodec::encode(original);
        assert(encoded.size() == 46);

        MidiOutputSettings decoded{};
        assert(MidiSettingsCodec::decode(encoded.data(), encoded.size(), decoded));
        assert(decoded == original);
        assert(decoded.profile == profile);
    }
}

void testPerformanceRouteProjection() {
    {
        const MidiOutputSettings reaper =
            makeDefaultMidiOutputSettings(MidiDeviceProfile::Reaper);
        const MidiPerformanceRouteProjection proj =
            projectMidiPerformanceRoutes(reaper);
        assert(proj.complete);
        assert(proj.enabled);
        assert(proj.synthA.enabled && proj.synthA.channel == 1);
        assert(proj.synthB.enabled && proj.synthB.channel == 3);
        assert(proj.dx.enabled && proj.dx.channel == 2);
        assert(!proj.vendorSpecificControls);
        assert(proj.receiverModeControl == MidiReceiverModeControl::None);
        constexpr uint8_t kExpectedNotes[kPerformanceDrumLaneCount] = {
            36, 38, 42, 46, 43, 47, 37,
        };
        for (std::size_t lane = 0; lane < kPerformanceDrumLaneCount; ++lane) {
            assert(proj.drums[lane].enabled);
            assert(proj.drums[lane].channel == 0);
            assert(proj.drums[lane].note == kExpectedNotes[lane]);
        }
    }

    {
        const MidiOutputSettings fm1 =
            makeDefaultMidiOutputSettings(MidiDeviceProfile::Fm1);
        const MidiPerformanceRouteProjection proj =
            projectMidiPerformanceRoutes(fm1);
        assert(proj.complete);
        assert(proj.enabled);
        assert(proj.synthA.enabled && proj.synthA.channel == 0);
        assert(proj.synthB.enabled && proj.synthB.channel == 1);
        assert(proj.dx.enabled && proj.dx.channel == 2);
        assert(!proj.vendorSpecificControls);
        assert(proj.receiverModeControl == MidiReceiverModeControl::None);
        for (const DrumMidiRoute& route : proj.drums) {
            assert(!route.enabled);
        }
    }

    {
        const MidiOutputSettings custom =
            makeDefaultMidiOutputSettings(MidiDeviceProfile::Custom);
        const MidiPerformanceRouteProjection proj =
            projectMidiPerformanceRoutes(custom);
        assert(!proj.complete);
    }

    {
        const MidiOutputSettings p6 =
            makeDefaultMidiOutputSettings(MidiDeviceProfile::RolandP6);
        const MidiPerformanceRouteProjection proj =
            projectMidiPerformanceRoutes(p6);
        assert(proj.complete);
        assert(proj.synthA.channel == 3 && proj.synthB.channel == 2 && proj.dx.channel == 3);
        for (std::size_t lane = 0; lane < kPerformanceDrumLaneCount; ++lane) {
            assert(proj.drums[lane].enabled);
            assert(proj.drums[lane].channel == 10);
            assert(proj.drums[lane].note == 48u + lane);
        }
    }

    {
        const MidiOutputSettings ct =
            makeDefaultMidiOutputSettings(MidiDeviceProfile::CircuitTracks);
        const MidiPerformanceRouteProjection proj =
            projectMidiPerformanceRoutes(ct);
        assert(proj.complete);
        assert(proj.synthA.channel == 0 && proj.synthB.channel == 1 && proj.dx.channel == 2);
        constexpr uint8_t kCircuitNotes[kPerformanceDrumLaneCount] = {
            60, 62, 64, 65, 64, 65, 62,
        };
        for (std::size_t lane = 0; lane < kPerformanceDrumLaneCount; ++lane) {
            assert(proj.drums[lane].enabled);
            assert(proj.drums[lane].channel == 9);
            assert(proj.drums[lane].note == kCircuitNotes[lane]);
        }
    }
}

void testTransportClockSourceLabels() {
    assert(std::strcmp(
               transportClockSourceName(TransportClockSource::GroovePuterInternal),
               "GP MASTER") == 0);
    assert(std::strcmp(
               transportClockSourceName(TransportClockSource::SeqtrakExternal),
               "SEQ MASTER") == 0);

    for (std::size_t i = 0; i < kMidiDeviceProfileCount; ++i) {
        const auto profile = static_cast<MidiDeviceProfile>(i);
        assert(std::strcmp(
                   transportClockSourceNameForProfile(
                       TransportClockSource::GroovePuterInternal, profile),
                   "GP MASTER") == 0);
    }

    assert(std::strcmp(
               transportClockSourceNameForProfile(
                   TransportClockSource::SeqtrakExternal,
                   MidiDeviceProfile::SeqtrakNative),
               "SEQ MASTER") == 0);
    for (MidiDeviceProfile profile : {MidiDeviceProfile::GeneralMidi,
                                      MidiDeviceProfile::Custom,
                                      MidiDeviceProfile::GenericMidi,
                                      MidiDeviceProfile::Reaper,
                                      MidiDeviceProfile::Fm1,
                                      MidiDeviceProfile::RolandS1,
                                      MidiDeviceProfile::RolandP6,
                                      MidiDeviceProfile::CircuitTracks}) {
        assert(std::strcmp(
                   transportClockSourceNameForProfile(
                       TransportClockSource::SeqtrakExternal, profile),
                   "EXT MASTER") == 0);
    }
}

}  // namespace

int main() {
    testDescriptorRegistryAllSixProfiles();
    testSettingsAndCapabilitiesForReaperAndFm1();
    testTransportRuntimeRoundTrip();
    testNvsV2CodecRoundTripReaperAndFm1();
    testPerformanceRouteProjection();
    testTransportClockSourceLabels();
    return 0;
}
