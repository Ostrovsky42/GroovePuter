#pragma once
#ifndef GROOVEPUTER_SONG_EXPORT_MAP_POLICY_H
#define GROOVEPUTER_SONG_EXPORT_MAP_POLICY_H

#include "dx_route.h"
#include "midi_device_profile_descriptor.h"
#include "song_export_map.h"

namespace GroovePuterMidi {

// Reserve the entire melodic channel for DX, even if the current SONG is
// sparse. A single map must work for both SONG slots and future edits.
inline bool dxChannelConflict(const SongExportMap& map) {
  if (map.dxChannel == map.synthAChannel || map.dxChannel == map.synthBChannel)
    return true;
  for (const auto& drum : map.drums)
    if (map.dxChannel == drum.channel) return true;
  return false;
}

// Legacy scenes have no file map. Only seed the proposal from applied settings.
// Live gates, channel muting and the number of physical ports never enter SMF.
inline SongExportMap proposeSongExportMap(const MidiOutputSettings& settings,
                                         int8_t* displaced = nullptr) {
  SongExportMap map{};
  map.assigned = true;
  map.synthAChannel = settings.synthAChannel;
  map.synthBChannel = settings.synthBChannel;
  map.drums = settings.drumRoutes;
  bool placeholder = true;
  for (auto& drum : map.drums) {
    placeholder &= !drum.enabled && drum.channel == 0 && drum.note == 60;
    drum.enabled = true;
  }
  // Profiles without a drum map have eight identical disabled placeholders.
  // Offer an editable GM file map instead of collapsing all hits to one key.
  if (placeholder)
    map.drums = deviceProfileDescriptor(MidiDeviceProfile::GeneralMidi).drumRoutes;

  const int8_t preferred = dxPatternChannel(settings.profile);
  map.dxChannel = preferred >= 0 ? static_cast<uint8_t>(preferred) : 2;
  if (displaced) *displaced = dxChannelConflict(map) ? int8_t(map.dxChannel) : -1;
  // At most 10 channels are reserved (A, B and eight drum voices).
  while (dxChannelConflict(map))
    map.dxChannel = static_cast<uint8_t>((map.dxChannel + 1) & 15);
  return map;
}

inline bool sameSongExportMap(const SongExportMap& a, const SongExportMap& b) {
  if (a.assigned != b.assigned || a.synthAChannel != b.synthAChannel ||
      a.synthBChannel != b.synthBChannel || a.dxChannel != b.dxChannel)
    return false;
  for (std::size_t i = 0; i < a.drums.size(); ++i)
    if (a.drums[i].note != b.drums[i].note || a.drums[i].channel != b.drums[i].channel)
      return false;
  return true;
}

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_SONG_EXPORT_MAP_POLICY_H
