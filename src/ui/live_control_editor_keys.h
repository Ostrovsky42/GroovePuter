#pragma once

#include "ui_core.h"

namespace GroovePuterLiveControl {

// J/K are letter HID events on Cardputer (including Ctrl held). A plain J/K
// retains its existing page-local meaning. No dependence on Shift.
inline int rotateChord(const UIEvent& event) {
  if (event.event_type != GROOVEPUTER_KEY_DOWN ||
      !event.ctrl || event.alt || event.meta) return 0;
  if (event.key == 'j' || event.key == 'J' ||
      event.scancode == GROOVEPUTER_J) return -1;
  if (event.key == 'k' || event.key == 'K' ||
      event.scancode == GROOVEPUTER_K) return 1;
  return 0;
}

inline bool resetFocusedParameterChord(const UIEvent& event) {
  return event.event_type == GROOVEPUTER_KEY_DOWN &&
         event.ctrl && !event.alt && !event.meta &&
         (event.key == 'r' || event.key == 'R' ||
          event.scancode == GROOVEPUTER_R);
}

}  // namespace GroovePuterLiveControl
