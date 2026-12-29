#pragma once

namespace GroovePuterUi {

// UI order only. Mixer bits, pattern slots and MIDI targets keep their IDs.
constexpr char kProjectMuteKeys[] = "1234567890-";
constexpr int kProjectMuteCount = sizeof(kProjectMuteKeys) - 1;
constexpr int kDxMuteTrack = 10;

constexpr bool isProjectMuteKey(char key) {
    return (key >= '0' && key <= '9') || key == '-';
}

constexpr char projectMuteKey(int track, bool sp12 = false) {
    if (track < 0 || track >= kProjectMuteCount) return 0;
    if (track == kDxMuteTrack) return '3';
    if (sp12 && track == 8) return '-';  // Rim
    if (sp12 && track == 9) return '0';  // Clap
    return kProjectMuteKeys[track < 2 ? track : track + 1];
}

constexpr int projectMuteTrack(char key, bool sp12 = false) {
    if (!isProjectMuteKey(key)) return -1;
    for (int track = 0; track < kProjectMuteCount; ++track)
        if (projectMuteKey(track, sp12) == key) return track;
    return -1;
}

}  // namespace GroovePuterUi
