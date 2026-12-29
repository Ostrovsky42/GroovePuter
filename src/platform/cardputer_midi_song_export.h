#pragma once

#include "src/dsp/miniacid_engine.h"
#include "src/midi/midi_song_export_file.h"

// For a project without a saved map, preview the same fallback used by the
// non-interactive exporter. Only a successful file publish commits the choice.
GroovePuterMidi::SongExportMap currentSongExportMap(
    const Scene& scene, int8_t* displaced = nullptr);

bool exportCurrentSongAsMidi(
    MiniAcid& engine,
    GroovePuterMidi::MidiSongExportFileResult& result,
    const GroovePuterMidi::SongExportMap* selection = nullptr);
