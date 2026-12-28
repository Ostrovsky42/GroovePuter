#pragma once
#include "../midi/pattern_route_view.h"
#ifndef ARDUINO
#include "../midi/midi_device_profile_runtime.h"
#include "../midi/midi_output_route_projection.h"
#endif

namespace GroovePuterUi {
inline GroovePuterMidi::PatternRouteView editorPatternRoutes() {
  GroovePuterMidi::PatternRouteView routes;
  const bool published = GroovePuterMidi::readPatternRouteView(routes);
#ifndef ARDUINO
  // Desktop has no hardware dispatch task. Simulate the profile's Pattern lanes.
  if (!published) {
    const auto p = GroovePuterMidi::projectMidiOutputRoutes(
        GroovePuterMidi::midiDeviceProfileRuntime().settings());
    if (p.patternSynthA.enabled) routes.channel[0] = p.patternSynthA.channel;
    if (p.patternSynthB.enabled) routes.channel[1] = p.patternSynthB.channel;
    if (p.patternDx.enabled) routes.dxChannel = p.patternDx.channel;
    for (unsigned i = 0; i < p.patternDrums.size(); ++i)
      if (p.patternDrums[i].enabled) routes.channel[2 + i] = p.patternDrums[i].channel;
  }
#else
  (void)published;
#endif
  return routes;
}
}  // namespace GroovePuterUi
