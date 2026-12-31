#pragma once

#include "ui_core.h"
#include "../state/undo_owner.h"

namespace GroovePuterUndoUx {

inline bool isHistoryZ(const UIEvent& event) {
  const unsigned char key = static_cast<unsigned char>(event.key);
  return event.scancode == GROOVEPUTER_Z || event.key == 'z' || event.key == 'Z' ||
         key == 26;  // Ctrl+Z control character on terminals/Cardputer paths.
}

inline bool isUndoShortcut(const UIEvent& event) {
  if (event.event_type != GROOVEPUTER_KEY_DOWN || !event.ctrl ||
      event.alt || event.meta) {
    return false;
  }
  return isHistoryZ(event);
}

inline bool isRedoShortcut(const UIEvent& event) {
  if (event.event_type != GROOVEPUTER_KEY_DOWN || !event.ctrl ||
      event.alt) return false;
  // meta is Fn on Cardputer. Keep Fn+Ctrl+Y unbound.
  if (event.meta) return isHistoryZ(event);
  return event.scancode == GROOVEPUTER_Y || event.key == 'y' || event.key == 'Y' ||
         static_cast<unsigned char>(event.key) == 25;
}

inline bool promoteUndoShortcut(UIEvent& event) {
  if (!isUndoShortcut(event) && !isRedoShortcut(event)) return false;
  event.event_type = GROOVEPUTER_APPLICATION_EVENT;
  event.app_event_type = GROOVEPUTER_APP_EVENT_UNDO;
  return true;
}

inline bool isUndoEvent(const UIEvent& event) {
  return event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
         event.app_event_type == GROOVEPUTER_APP_EVENT_UNDO;
}

// Ctrl+Z never navigates. A receipt owned by another page/subpage stays intact;
// Esc remains the explicit back/return gesture. The toast describes the action
// pending on the selected receipt without consuming it.
inline const char* fallbackToast(bool hasRetainedReceipt) {
  if (!hasRetainedReceipt) return "UNDO: EMPTY";
  return GroovePuterUndo::undoOwner().nextIsRedo()
      ? "REDO: NOT HERE"
      : "UNDO: NOT HERE";
}

}  // namespace GroovePuterUndoUx