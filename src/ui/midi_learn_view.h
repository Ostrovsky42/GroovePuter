#pragma once

// UI loop only. The input consumer and PERFORM page share the same modal state.
namespace GroovePuterUi {
inline bool learnVisible = false;
inline bool midiLearnOpen() { return learnVisible; }
}
