#include <cassert>
#include <cstdint>
#include <cstring>

#include "src/midi/midi_companion_settings.h"
#include "src/midi/midi_companion_settings_codec.h"
#include "src/midi/midi_device_capabilities.h"
#include "src/midi/midi_transport_capabilities.h"

using namespace GroovePuterMidi;

namespace {

void testProfileIdentityExtensionIsAdditive() {
    static_assert(static_cast<uint8_t>(MidiDeviceProfile::SeqtrakNative) == 0);
    static_assert(static_cast<uint8_t>(MidiDeviceProfile::GeneralMidi) == 1);
    static_assert(static_cast<uint8_t>(MidiDeviceProfile::Custom) == 2);
    static_assert(static_cast<uint8_t>(MidiDeviceProfile::GenericMidi) == 3);
    static_assert(static_cast<uint8_t>(MidiDeviceProfile::Reaper) == 4);
    static_assert(static_cast<uint8_t>(MidiDeviceProfile::Fm1) == 5);
    static_assert(static_cast<uint8_t>(MidiDeviceProfile::RolandS1) == 6);
    static_assert(static_cast<uint8_t>(MidiDeviceProfile::RolandP6) == 7);
    static_assert(static_cast<uint8_t>(MidiDeviceProfile::CircuitTracks) == 8);

    // R2 extends the existing one-byte profile identity but deliberately does
    // not change the persisted record shape. Runtime selection/persistence
    // policy remains a later 0.9.7 integration step.
    static_assert(MidiSettingsCodec::kSchemaVersion == 2);
    static_assert(MidiSettingsCodec::kPayloadSize == 34);
    static_assert(MidiSettingsCodec::kEncodedSize == 46);

    assert(std::strcmp(midiDeviceProfileName(MidiDeviceProfile::GeneralMidi),
                       "GENERAL MIDI") == 0);
    assert(std::strcmp(midiDeviceProfileName(MidiDeviceProfile::GenericMidi),
                       "GENERIC MIDI") == 0);
    assert(std::strcmp(midiDeviceProfileName(MidiDeviceProfile::Reaper),
                       "REAPER DAW") == 0);
    assert(std::strcmp(midiDeviceProfileName(MidiDeviceProfile::Fm1),
                       "FM-1 DIN") == 0);
    assert(std::strcmp(midiDeviceProfileName(MidiDeviceProfile::RolandS1),
                       "ROLAND S-1") == 0);
    assert(std::strcmp(midiDeviceProfileName(MidiDeviceProfile::RolandP6),
                       "ROLAND P-6") == 0);
    assert(std::strcmp(midiDeviceProfileName(MidiDeviceProfile::CircuitTracks),
                       "CIRCUIT TRACKS") == 0);
}

void testGenericDefaultsDoNotClaimGeneralMidiDrums() {
    const MidiOutputSettings settings =
        makeDefaultMidiOutputSettings(MidiDeviceProfile::GenericMidi);

    assert(settings.profile == MidiDeviceProfile::GenericMidi);
    assert(settings.liveChannel == 0);
    assert(settings.synthAChannel == 0);
    assert(settings.synthBChannel == 1);
    for (const DrumMidiRoute& route : settings.drumRoutes) {
        assert(!route.enabled);
    }
    assert(isValidMidiOutputSettings(settings));
}

void testGeneralMidiLegacyDefaultsRemainUnchanged() {
    const MidiOutputSettings settings =
        makeDefaultMidiOutputSettings(MidiDeviceProfile::GeneralMidi);

    assert(settings.profile == MidiDeviceProfile::GeneralMidi);
    for (const DrumMidiRoute& route : settings.drumRoutes) {
        assert(route.enabled);
        assert(route.channel == 9);
    }
    assert(settings.drumRoutes[drumVoiceIndex(MidiDrumVoice::Kick)].note == 36);
    assert(settings.drumRoutes[drumVoiceIndex(MidiDrumVoice::Snare)].note == 38);
    assert(settings.drumRoutes[drumVoiceIndex(MidiDrumVoice::ClosedHat)].note == 42);
    assert(settings.drumRoutes[drumVoiceIndex(MidiDrumVoice::OpenHat)].note == 46);
}

void testCapabilityModelSeparatesProfiles() {
    constexpr MidiDeviceCapabilities seqtrak =
        midiDeviceCapabilitiesForProfile(MidiDeviceProfile::SeqtrakNative);
    static_assert(seqtrak.drumMapping == MidiDrumMappingKind::SeqtrakNative);
    static_assert(seqtrak.fixedSynthChannelDefaults);
    static_assert(seqtrak.vendorSpecificControls);
    static_assert(seqtrak.hasDeepStudio);
    static_assert(seqtrak.transport.clockTx);
    static_assert(seqtrak.transport.clockRx);
    static_assert(seqtrak.transport.continueRx);
    static_assert(!seqtrak.transport.continueTx);
    static_assert(!seqtrak.transport.songPositionTx);

    constexpr MidiDeviceCapabilities gm =
        midiDeviceCapabilitiesForProfile(MidiDeviceProfile::GeneralMidi);
    static_assert(gm.drumMapping == MidiDrumMappingKind::GeneralMidiPercussion);
    static_assert(gm.fixedSynthChannelDefaults);
    static_assert(!gm.vendorSpecificControls);
    static_assert(!gm.hasDeepStudio);
    // R2 preserves the historical GeneralMidi transport surface. Tightening it
    // is a migration decision, not part of the semantic split itself.
    static_assert(gm.transport.continueTx);
    static_assert(gm.transport.songPositionTx);

    constexpr MidiDeviceCapabilities generic =
        midiDeviceCapabilitiesForProfile(MidiDeviceProfile::GenericMidi);
    static_assert(generic.drumMapping == MidiDrumMappingKind::None);
    static_assert(!generic.fixedSynthChannelDefaults);
    static_assert(!generic.vendorSpecificControls);
    static_assert(!generic.hasDeepStudio);
    static_assert(generic.transport.clockTx);
    static_assert(generic.transport.startTx);
    static_assert(generic.transport.stopTx);
    static_assert(!generic.transport.clockRx);
    static_assert(!generic.transport.continueTx);
    static_assert(!generic.transport.continueRx);
    static_assert(!generic.transport.songPositionTx);
    static_assert(!generic.transport.songPositionRx);

    constexpr MidiDeviceCapabilities custom =
        midiDeviceCapabilitiesForProfile(MidiDeviceProfile::Custom);
    static_assert(custom.drumMapping == MidiDrumMappingKind::UserDefined);
    static_assert(!custom.fixedSynthChannelDefaults);
    static_assert(!custom.vendorSpecificControls);
    static_assert(!custom.hasDeepStudio);

    constexpr MidiDeviceCapabilities reaper =
        midiDeviceCapabilitiesForProfile(MidiDeviceProfile::Reaper);
    static_assert(reaper.drumMapping == MidiDrumMappingKind::GeneralMidiPercussion);
    static_assert(reaper.fixedSynthChannelDefaults);
    static_assert(!reaper.vendorSpecificControls);
    static_assert(reaper.supportsStandardSoundPresets);
    static_assert(!reaper.hasDeepStudio);
    static_assert(reaper.topology == MidiPhysicalTopology::DirectUsb);
    static_assert(reaper.recommendedWire == MidiRecommendedWire::Usb);
    static_assert(reaper.transport.clockTx);
    static_assert(reaper.transport.startTx);
    static_assert(reaper.transport.stopTx);
    static_assert(reaper.transport.continueTx);
    static_assert(reaper.transport.songPositionTx);

    constexpr MidiDeviceCapabilities fm1 =
        midiDeviceCapabilitiesForProfile(MidiDeviceProfile::Fm1);
    static_assert(fm1.drumMapping == MidiDrumMappingKind::None);
    static_assert(fm1.fixedSynthChannelDefaults);
    static_assert(!fm1.vendorSpecificControls);
    static_assert(fm1.supportsStandardSoundPresets);
    static_assert(!fm1.hasDeepStudio);
    static_assert(fm1.topology == MidiPhysicalTopology::DinTrs);
    static_assert(fm1.recommendedWire == MidiRecommendedWire::Din);
    static_assert(fm1.transport.clockTx);
    static_assert(fm1.transport.startTx);
    static_assert(fm1.transport.stopTx);
    static_assert(!fm1.transport.continueTx);
    static_assert(!fm1.transport.songPositionTx);

    constexpr MidiDeviceCapabilities s1 =
        midiDeviceCapabilitiesForProfile(MidiDeviceProfile::RolandS1);
    static_assert(s1.drumMapping == MidiDrumMappingKind::None);
    static_assert(s1.fixedSynthChannelDefaults);
    static_assert(!s1.vendorSpecificControls);
    static_assert(s1.supportsStandardSoundPresets);
    static_assert(!s1.hasDeepStudio);
    static_assert(s1.topology == MidiPhysicalTopology::DinTrs);
    static_assert(s1.recommendedWire == MidiRecommendedWire::Din);
    static_assert(s1.transport.clockTx && s1.transport.startTx && s1.transport.stopTx);
    static_assert(!s1.transport.continueTx && !s1.transport.songPositionTx);

    constexpr MidiDeviceCapabilities p6 =
        midiDeviceCapabilitiesForProfile(MidiDeviceProfile::RolandP6);
    static_assert(p6.drumMapping == MidiDrumMappingKind::DeviceSpecific);
    static_assert(p6.fixedSynthChannelDefaults);
    static_assert(!p6.vendorSpecificControls);
    static_assert(!p6.supportsStandardSoundPresets);
    static_assert(!p6.hasDeepStudio);
    static_assert(p6.topology == MidiPhysicalTopology::DinTrs);
    static_assert(p6.recommendedWire == MidiRecommendedWire::Din);
    static_assert(p6.transport.clockTx && p6.transport.startTx && p6.transport.stopTx);
    static_assert(!p6.transport.continueTx && !p6.transport.songPositionTx);

    constexpr MidiDeviceCapabilities circuit =
        midiDeviceCapabilitiesForProfile(MidiDeviceProfile::CircuitTracks);
    static_assert(circuit.drumMapping == MidiDrumMappingKind::DeviceSpecific);
    static_assert(circuit.fixedSynthChannelDefaults);
    static_assert(!circuit.vendorSpecificControls);
    static_assert(!circuit.supportsStandardSoundPresets);
    static_assert(!circuit.hasDeepStudio);
    static_assert(circuit.topology == MidiPhysicalTopology::DinTrs);
    static_assert(circuit.recommendedWire == MidiRecommendedWire::Din);
    static_assert(circuit.transport.clockTx && circuit.transport.startTx && circuit.transport.stopTx);
    static_assert(!circuit.transport.continueTx && !circuit.transport.songPositionTx);
}

void testApplyingGenericPreservesUserOwnedIntent() {
    MidiOutputSettings settings =
        makeDefaultMidiOutputSettings(MidiDeviceProfile::SeqtrakNative);
    settings.enabled = false;
    settings.liveEnabled = false;
    settings.patternSynthAEnabled = false;
    settings.patternSynthBEnabled = true;
    settings.drumsEnabled = false;
    settings.liveTarget = MidiLiveTarget::Drums;
    settings.transportClockSource = TransportClockSource::SeqtrakExternal;
    settings.externalFollowEnabled = false;

    applyMidiDeviceProfile(MidiDeviceProfile::GenericMidi, settings);

    assert(settings.profile == MidiDeviceProfile::GenericMidi);
    assert(!settings.enabled);
    assert(!settings.liveEnabled);
    assert(!settings.patternSynthAEnabled);
    assert(settings.patternSynthBEnabled);
    assert(!settings.drumsEnabled);
    assert(settings.liveTarget == MidiLiveTarget::Drums);
    assert(settings.transportClockSource == TransportClockSource::SeqtrakExternal);
    assert(!settings.externalFollowEnabled);

    for (const DrumMidiRoute& route : settings.drumRoutes) {
        assert(!route.enabled);
    }
}

void testTransportRuntimeCanRepresentGenericWithoutChangingDefault() {
    MidiTransportCapabilityRuntime runtime;
    assert(runtime.deviceProfile() == MidiDeviceProfile::SeqtrakNative);

    runtime.setDeviceProfile(MidiDeviceProfile::GenericMidi);
    assert(runtime.deviceProfile() == MidiDeviceProfile::GenericMidi);
    const MidiTransportCapabilities generic = runtime.capabilities();
    assert(generic.clockTx);
    assert(!generic.continueTx);
    assert(!generic.songPositionTx);
}

}  // namespace

int main() {
    testProfileIdentityExtensionIsAdditive();
    testGenericDefaultsDoNotClaimGeneralMidiDrums();
    testGeneralMidiLegacyDefaultsRemainUnchanged();
    testCapabilityModelSeparatesProfiles();
    testApplyingGenericPreservesUserOwnedIntent();
    testTransportRuntimeCanRepresentGenericWithoutChangingDefault();
    return 0;
}
