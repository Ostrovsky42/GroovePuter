#pragma once

#ifndef GROOVEPUTER_SRC_UI_UI_INPUT_H_
#define GROOVEPUTER_SRC_UI_UI_INPUT_H_

#include "ui_core.h"

// Unified input helpers for arrow-first navigation.
// Cardputer input can deliver arrows in scancode OR key, depending on firmware/driver path.
// This header normalizes navigation so pages behave consistently.

namespace UIInput {

static inline bool isArrowCode(int v) {
  return v == GROOVEPUTER_UP || v == GROOVEPUTER_DOWN ||
         v == GROOVEPUTER_LEFT || v == GROOVEPUTER_RIGHT;
}

// Normalize navigation: check scancode first, then key.
static inline int navCode(const UIEvent& e) {
  if (isArrowCode(e.scancode)) return e.scancode;
  if (isArrowCode(e.key)) return e.key;
  return 0;
}

inline bool seqtrakShortcut(const UIEvent& e) {
  return e.event_type == GROOVEPUTER_KEY_DOWN && e.alt && !e.ctrl && !e.meta && !e.shift &&
         (e.key == 't' || e.key == 'T' || e.scancode == GROOVEPUTER_T);
}

enum class MelodyNav { None, Previous, Next, ToggleView, NextChordNote };

inline MelodyNav melodyNav(const UIEvent& e, bool list) {
  if (e.event_type != GROOVEPUTER_KEY_DOWN || e.alt || e.meta || e.ctrl || e.shift)
    return MelodyNav::None;
  if (navCode(e) == (list ? GROOVEPUTER_UP : GROOVEPUTER_LEFT)) return MelodyNav::Previous;
  if (navCode(e) == (list ? GROOVEPUTER_DOWN : GROOVEPUTER_RIGHT)) return MelodyNav::Next;
  if (!e.repeat && (e.key == 'v' || e.key == 'V' || e.scancode == GROOVEPUTER_V))
    return MelodyNav::ToggleView;
  if (e.key == 'c' || e.key == 'C' || e.scancode == GROOVEPUTER_C)
    return MelodyNav::NextChordNote;
  return MelodyNav::None;
}

inline int melodyPitch(const UIEvent& e, bool list) {
  if (e.alt || e.meta || e.ctrl) return 0;
  const int nav = navCode(e);
  if (nav == (list ? GROOVEPUTER_RIGHT : GROOVEPUTER_UP)) return 1;
  if (nav == (list ? GROOVEPUTER_LEFT : GROOVEPUTER_DOWN)) return -1;
  if (e.key=='a' || e.key=='A' || e.scancode==GROOVEPUTER_A) return 1;
  if (e.key=='z' || e.key=='Z' || e.scancode==GROOVEPUTER_Z) return -1;
  if (e.key=='s' || e.key=='S' || e.scancode==GROOVEPUTER_S) return 12;
  if (e.key=='x' || e.key=='X' || e.scancode==GROOVEPUTER_X) return -12;
  return 0;
}

static inline bool isUp(const UIEvent& e)    { return navCode(e) == GROOVEPUTER_UP; }
static inline bool isDown(const UIEvent& e)  { return navCode(e) == GROOVEPUTER_DOWN; }
static inline bool isLeft(const UIEvent& e)  { return navCode(e) == GROOVEPUTER_LEFT; }
static inline bool isRight(const UIEvent& e) { return navCode(e) == GROOVEPUTER_RIGHT; }

static inline bool isConfirm(const UIEvent& e) {
  return e.key == '\n' || e.key == '\r';
}

static inline bool isBack(const UIEvent& e) {
  // The device sends Esc as '`' with its own scancode, never as 0x1B.
  return e.key == 0x1B || e.key == 0x08 || e.scancode == GROOVEPUTER_ESCAPE;
}

static inline bool isTab(const UIEvent& e) {
  return e.key == '\t' || e.scancode == GROOVEPUTER_TAB;
}

// Converts the existing 80 ms Cardputer arrow repeat stream into a bounded
// value-step multiplier. A tap remains exact; a continuous hold ramps gently
// through x1 -> x2 -> x3 -> x4. Direction changes and gaps between repeat
// events reset it. Explicit forced-fast callers retain the historical x5 step.
// Pages opt in only for continuous numeric ranges so menu/list navigation does
// not accelerate accidentally.
class HoldAccelerator {
 public:
  int multiplier(int direction, bool forcedFast = false) {
    return multiplierAt(direction, millis(), forcedFast);
  }

  int multiplierAt(int direction, uint32_t nowMs, bool forcedFast = false) {
    if (direction == 0) {
      reset();
      return 1;
    }

    if (direction == last_direction_ &&
        static_cast<uint32_t>(nowMs - last_event_ms_) <= 160u) {
      if (streak_ < 32) ++streak_;
    } else {
      streak_ = 0;
    }
    last_direction_ = direction;
    last_event_ms_ = nowMs;

    if (forcedFast) return 5;
    if (streak_ >= 24) return 4;
    if (streak_ >= 14) return 3;
    if (streak_ >= 6) return 2;
    return 1;
  }

  void reset() {
    last_direction_ = 0;
    last_event_ms_ = 0;
    streak_ = 0;
  }

 private:
  int last_direction_ = 0;
  uint32_t last_event_ms_ = 0;
  uint8_t streak_ = 0;
};

// Global navigation keys are reserved at the app level.
// Bracket paging remains global without modifiers.
// Only reserve a Ctrl/Fn letter that MiniAcidDisplay::handleEvent really
// handles (tests/test_global_nav_reserved_keys.cpp enforces this); any other
// Ctrl/Fn letter belongs to the page.
static inline bool isGlobalNav(const UIEvent& e) {
  // Page cycling is always global.
  if (e.key == '[' || e.key == ']') return true;

  // Help/backtick/ESC remain global-ish.
  // Backspace is intentionally NOT global here: pages should get first chance
  // to handle local clear actions (REST, clear step/selection/pattern).
  if (e.key == 'h' || e.key == '`' || e.key == 0x1B) {
    return true;
  }

  // Fn+M opens the workspace launcher in MiniAcidDisplay::handleEvent.
  if (e.meta && (e.key == 'm' || e.key == 'M')) return true;
  return false;
}

} // namespace UIInput

#endif  // GROOVEPUTER_SRC_UI_UI_INPUT_H_
