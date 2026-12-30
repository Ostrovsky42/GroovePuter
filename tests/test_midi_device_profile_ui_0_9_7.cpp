#include <cassert>
#include <cstdint>
#include <cstring>

#include "src/ui/midi_device_profile_ui.h"

using GroovePuterMidi::MidiDeviceProfile;
namespace ProfileUi = GroovePuterUi::MidiDeviceProfileUi;

int main() {
    assert(ProfileUi::isKnownProfile(MidiDeviceProfile::SeqtrakNative));
    assert(ProfileUi::isKnownProfile(MidiDeviceProfile::GeneralMidi));
    assert(ProfileUi::isKnownProfile(MidiDeviceProfile::GenericMidi));
    assert(ProfileUi::isKnownProfile(MidiDeviceProfile::Custom));
    assert(ProfileUi::isKnownProfile(MidiDeviceProfile::Reaper));
    assert(ProfileUi::isKnownProfile(MidiDeviceProfile::Fm1));
    assert(ProfileUi::isKnownProfile(MidiDeviceProfile::RolandS1));
    assert(ProfileUi::isKnownProfile(MidiDeviceProfile::RolandP6));
    assert(ProfileUi::isKnownProfile(MidiDeviceProfile::CircuitTracks));
    assert(!ProfileUi::isKnownProfile(static_cast<MidiDeviceProfile>(99)));

    assert(std::strcmp(ProfileUi::shortName(MidiDeviceProfile::SeqtrakNative),
                       "SEQTRAK") == 0);
    assert(std::strcmp(ProfileUi::shortName(MidiDeviceProfile::GeneralMidi),
                       "GM") == 0);
    assert(std::strcmp(ProfileUi::shortName(MidiDeviceProfile::GenericMidi),
                       "GENERIC") == 0);
    assert(std::strcmp(ProfileUi::shortName(MidiDeviceProfile::Custom),
                       "CUSTOM") == 0);
    assert(std::strcmp(ProfileUi::shortName(MidiDeviceProfile::Reaper),
                       "REAPER") == 0);
    assert(std::strcmp(ProfileUi::shortName(MidiDeviceProfile::Fm1),
                       "FM-1") == 0);
    assert(std::strcmp(ProfileUi::shortName(MidiDeviceProfile::RolandS1),
                       "S-1") == 0);
    assert(std::strcmp(ProfileUi::shortName(MidiDeviceProfile::RolandP6),
                       "P-6") == 0);
    assert(std::strcmp(ProfileUi::shortName(MidiDeviceProfile::CircuitTracks),
                       "CIRCUIT") == 0);
    assert(std::strcmp(
               ProfileUi::shortName(static_cast<MidiDeviceProfile>(99)),
               "SEQTRAK") == 0);

    // 8-preset forward cycle: SEQTRAK -> GM -> GENERIC -> REAPER -> FM-1 -> S-1 -> P-6 -> CIRCUIT -> SEQTRAK
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::SeqtrakNative, 1) ==
           MidiDeviceProfile::GeneralMidi);
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::GeneralMidi, 1) ==
           MidiDeviceProfile::GenericMidi);
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::GenericMidi, 1) ==
           MidiDeviceProfile::Reaper);
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::Reaper, 1) ==
           MidiDeviceProfile::Fm1);
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::Fm1, 1) ==
           MidiDeviceProfile::RolandS1);
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::RolandS1, 1) ==
           MidiDeviceProfile::RolandP6);
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::RolandP6, 1) ==
           MidiDeviceProfile::CircuitTracks);
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::CircuitTracks, 1) ==
           MidiDeviceProfile::SeqtrakNative);

    // 8-preset backward cycle
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::SeqtrakNative, -1) ==
           MidiDeviceProfile::CircuitTracks);
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::CircuitTracks, -1) ==
           MidiDeviceProfile::RolandP6);
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::RolandP6, -1) ==
           MidiDeviceProfile::RolandS1);
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::RolandS1, -1) ==
           MidiDeviceProfile::Fm1);
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::Fm1, -1) ==
           MidiDeviceProfile::Reaper);
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::Reaper, -1) ==
           MidiDeviceProfile::GenericMidi);
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::GenericMidi, -1) ==
           MidiDeviceProfile::GeneralMidi);
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::GeneralMidi, -1) ==
           MidiDeviceProfile::SeqtrakNative);

    // CUSTOM is visible when loaded from persisted state but is not part of
    // the preset cycle until a custom route editor exists.
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::Custom, 1) ==
           MidiDeviceProfile::SeqtrakNative);
    assert(ProfileUi::stepSelectableProfile(
               MidiDeviceProfile::Custom, -1) ==
           MidiDeviceProfile::CircuitTracks);

    const uint8_t encoded =
        ProfileUi::encodePreview(MidiDeviceProfile::GeneralMidi);
    assert(ProfileUi::profileFromPreview(
               encoded, MidiDeviceProfile::SeqtrakNative) ==
           MidiDeviceProfile::GeneralMidi);
    assert(ProfileUi::profileFromPreview(
               ProfileUi::encodePreview(MidiDeviceProfile::Reaper),
               MidiDeviceProfile::SeqtrakNative) ==
           MidiDeviceProfile::Reaper);
    assert(ProfileUi::profileFromPreview(
               ProfileUi::encodePreview(MidiDeviceProfile::Fm1),
               MidiDeviceProfile::SeqtrakNative) ==
           MidiDeviceProfile::Fm1);
    assert(ProfileUi::profileFromPreview(
               ProfileUi::encodePreview(MidiDeviceProfile::RolandS1),
               MidiDeviceProfile::SeqtrakNative) ==
           MidiDeviceProfile::RolandS1);
    assert(ProfileUi::profileFromPreview(
               ProfileUi::encodePreview(MidiDeviceProfile::RolandP6),
               MidiDeviceProfile::SeqtrakNative) ==
           MidiDeviceProfile::RolandP6);
    assert(ProfileUi::profileFromPreview(
               ProfileUi::encodePreview(MidiDeviceProfile::CircuitTracks),
               MidiDeviceProfile::SeqtrakNative) ==
           MidiDeviceProfile::CircuitTracks);
    assert(ProfileUi::profileFromPreview(
               ProfileUi::kUnsetPreview,
               MidiDeviceProfile::GenericMidi) ==
           MidiDeviceProfile::GenericMidi);

    return 0;
}
