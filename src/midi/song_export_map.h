#pragma once
#ifndef GROOVEPUTER_SONG_EXPORT_MAP_H
#define GROOVEPUTER_SONG_EXPORT_MAP_H

#include "midi_companion_settings.h"

namespace GroovePuterMidi {

// One project-wide SMF assignment for both songs. Channels are zero based.
// Only the channel and note of each drum belong to the project.
struct SongExportMap {
    bool assigned{false};
    uint8_t synthAChannel{0};
    uint8_t synthBChannel{1};
    uint8_t dxChannel{2};
    std::array<DrumMidiRoute, kMidiDrumVoiceCount> drums{};
};

inline bool validSongExportMap(const SongExportMap& map) {
    if (!map.assigned || map.synthAChannel > kMidiChannelMax ||
        map.synthBChannel > kMidiChannelMax || map.dxChannel > kMidiChannelMax) {
        return false;
    }
    for (const auto& drum : map.drums) {
        if (drum.channel > kMidiChannelMax || drum.note > kMidiNoteMax) return false;
    }
    return true;
}

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_SONG_EXPORT_MAP_H
