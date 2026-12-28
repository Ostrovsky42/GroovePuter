#pragma once

#include "midi_companion_settings.h"

namespace GroovePuterMidi {
// Zero-based wire channels. DX in PERFORM can use other profiles independently.
constexpr int8_t dxPatternChannel(MidiDeviceProfile profile) {
    return profile == MidiDeviceProfile::SeqtrakNative ? 9
         : profile == MidiDeviceProfile::Reaper ? 2 : -1;
}
}  // namespace GroovePuterMidi
