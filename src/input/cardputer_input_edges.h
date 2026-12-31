#pragma once

#include <cstdint>

#include "../ui/ui_core.h"

namespace GroovePuterInput {

inline constexpr uint8_t kCardputerTabHid = 0x2B;
inline constexpr uint8_t kCardputerArrowUpHid = 0x33;
inline constexpr uint8_t kCardputerArrowLeftHid = 0x36;
inline constexpr uint8_t kCardputerArrowDownHid = 0x37;
inline constexpr uint8_t kCardputerArrowRightHid = 0x38;

template <typename KeysState>
inline bool sameModifiers(const KeysState& a, const KeysState& b) {
  return a.alt == b.alt &&
         a.ctrl == b.ctrl &&
         a.shift == b.shift &&
         a.fn == b.fn;
}

template <typename KeysState>
inline bool modifierActivated(const KeysState& current,
                              const KeysState& previous) {
  return (current.alt && !previous.alt) ||
         (current.ctrl && !previous.ctrl) ||
         (current.shift && !previous.shift) ||
         (current.fn && !previous.fn);
}

template <typename KeysState>
inline bool modifierReleased(const KeysState& current,
                             const KeysState& previous) {
  return (!current.alt && previous.alt) ||
         (!current.ctrl && previous.ctrl) ||
         (!current.shift && previous.shift) ||
         (!current.fn && previous.fn);
}

template <typename KeysState>
inline bool containsHid(const KeysState& state, uint8_t hid) {
  for (const auto value : state.hid_keys) {
    if (static_cast<uint8_t>(value) == hid) return true;
  }
  return false;
}

template <typename KeysState, typename WordChar>
inline bool containsWord(const KeysState& state, WordChar value) {
  for (const auto current : state.word) {
    if (current == value) return true;
  }
  return false;
}

// A keyboard snapshot is unordered. Do not let Enter beat a simultaneous
// Stop/Esc, or lose a fresh control edge when Alt was just released.
template <typename KeysState>
inline char answerExitEdge(const KeysState& now, const KeysState& before, bool hadBefore) {
  const auto space = [](const KeysState& s) {
    return s.space || containsHid(s, 0x2c) || containsWord(s, ' ');
  };
  const auto escape = [](const KeysState& s) {
    return containsHid(s, 0x29) || containsHid(s, 0x35) ||
           containsWord(s, '`') || containsWord(s, '~') || containsWord(s, 27);
  };
  if (space(now) && (!hadBefore || !space(before) || (now.alt && !before.alt))) return ' ';
  return escape(now) && (!hadBefore || !escape(before)) ? 27 : 0;
}

// Decide history direction once per Z press, even if Fn changes while it
// is held or the keyboard reports a different representation next scan.
template <typename KeysState>
inline bool heldHistoryZ(const KeysState& keys) {
  return keys.ctrl && (containsHid(keys, 0x1d) || containsWord(keys, 'z') ||
                       containsWord(keys, 'Z') || containsWord(keys, char(26)));
}

template <typename KeysState>
inline bool shouldDispatchHid(const KeysState& current,
                              const KeysState& previous,
                              bool hadPrevious,
                              uint8_t hid) {
  if (!hadPrevious) return true;
  if (hid == 0x1d && current.ctrl && heldHistoryZ(previous)) return false;
  if (!containsHid(previous, hid)) return true;
  return modifierActivated(current, previous);
}

// Some keyboard snapshots contain a printable T without a corresponding HID.
// When both arrive, the HID path owns the shortcut (including held keys).
template <typename KeysState>
inline bool altTWordOnly(const KeysState& keys, unsigned char word) {
  return keys.alt && !keys.ctrl && !keys.fn && (word == 't' || word == 'T') &&
         !containsHid(keys, 0x17);
}

template <typename KeysState, typename WordChar>
inline bool shouldDispatchWord(const KeysState& current,
                               const KeysState& previous,
                               bool hadPrevious,
                               WordChar& value) {
  const WordChar rawValue = value;

  // Cardputer ADV reserves these four physical punctuation positions as
  // navigation arrows. The same key may also appear in KeysState::word, with
  // either its plain or Shift glyph. HID is the canonical hardware event;
  // suppress every word shadow from that same physical key.
  uint8_t shadowArrowHid = 0;
  if (rawValue == static_cast<WordChar>(';') ||
      rawValue == static_cast<WordChar>(':')) {
    shadowArrowHid = kCardputerArrowUpHid;
  } else if (rawValue == static_cast<WordChar>(',') ||
             rawValue == static_cast<WordChar>('<')) {
    shadowArrowHid = kCardputerArrowLeftHid;
  } else if (rawValue == static_cast<WordChar>('.') ||
             rawValue == static_cast<WordChar>('>')) {
    shadowArrowHid = kCardputerArrowDownHid;
  } else if (rawValue == static_cast<WordChar>('/') ||
             rawValue == static_cast<WordChar>('?')) {
    shadowArrowHid = kCardputerArrowRightHid;
  }
  if (shadowArrowHid != 0 && containsHid(current, shadowArrowHid)) {
    return false;
  }

  // M5Cardputer library versions differ: dedicated Tab can appear only in
  // KeysState::word or in both word and HID 0x2B. Preserve a word-only Tab
  // through the control-character filter and suppress the duplicate word copy
  // when the canonical HID event is present.
  if (rawValue == static_cast<WordChar>('\t') &&
      containsHid(current, kCardputerTabHid)) {
    return false;
  }

  const bool dispatch =
      !hadPrevious || !containsWord(previous, rawValue);
  if (dispatch && rawValue == static_cast<WordChar>('\t')) {
    value = static_cast<WordChar>(GROOVEPUTER_WORD_TAB_SENTINEL);
  }
  return dispatch;
}

inline uint16_t digitDispatchMask(char value) {
  const unsigned char digit = static_cast<unsigned char>(value);
  if (digit < '0' || digit > '9') return 0;
  return static_cast<uint16_t>(1u << (digit - '0'));
}

template <typename WordChar>
inline bool wordDigitAlreadyDispatched(WordChar value,
                                       uint16_t dispatchedDigitMask) {
  const unsigned char digit = static_cast<unsigned char>(value);
  if (digit < '0' || digit > '9') return false;
  return (dispatchedDigitMask &
          static_cast<uint16_t>(1u << (digit - '0'))) != 0;
}

inline uint32_t letterDispatchMask(char value) {
  if (value >= 'A' && value <= 'Z') value = static_cast<char>(value + ('a' - 'A'));
  if (value < 'a' || value > 'z') return 0u;
  return uint32_t{1} << static_cast<uint32_t>(value - 'a');
}

template <typename WordChar>
inline bool wordLetterAlreadyDispatched(WordChar value, uint32_t mask) {
  return (mask & letterDispatchMask(static_cast<char>(value))) != 0u;
}

// Some keyboard snapshots have text only. Prefer HID when both are present.
template <typename KeysState>
inline bool claimHistoryZWord(const KeysState& keys, const KeysState& previous,
                              bool hadPrevious, unsigned char word, uint32_t& mask) {
  if (!keys.ctrl || keys.alt || (word != 'z' && word != 'Z' && word != 26) ||
      containsHid(keys, 0x1d) || (hadPrevious && heldHistoryZ(previous)) ||
      wordLetterAlreadyDispatched('z', mask)) return false;
  mask |= letterDispatchMask('z');
  return true;
}

// `altVertical`: the current page scrolls with Alt+Up/Down, so that one
// modified pair repeats too (MiniAcidDisplay::repeatsAltVertical).
inline bool mayRepeat(const UIEvent& event, bool altVertical = false) {
  if (altVertical && event.alt && !event.ctrl && !event.shift && !event.meta) {
    return event.scancode == GROOVEPUTER_UP || event.scancode == GROOVEPUTER_DOWN;
  }
  if (event.alt || event.ctrl || event.shift || event.meta) return false;
  return event.scancode == GROOVEPUTER_UP ||
         event.scancode == GROOVEPUTER_DOWN ||
         event.scancode == GROOVEPUTER_LEFT ||
         event.scancode == GROOVEPUTER_RIGHT;
}

inline bool isCardputerArrowHid(uint8_t hid) {
  return hid == kCardputerArrowUpHid ||
         hid == kCardputerArrowDownHid ||
         hid == kCardputerArrowLeftHid ||
         hid == kCardputerArrowRightHid;
}

template <typename KeysState>
inline bool mayArmRepeatForPhysicalKey(const KeysState& state,
                                       uint8_t hid,
                                       const UIEvent& event,
                                       bool altVertical = false) {
  if (!mayRepeat(event, altVertical) || state.hid_keys.size() != 1) return false;

  // Cardputer arrow legends occupy punctuation positions. Some M5Cardputer
  // versions report the physical arrow simultaneously through hid_keys and
  // word. The canonical HID arrow remains repeatable in that representation;
  // word.empty() is only required for other repeat candidates.
  return state.word.empty() || isCardputerArrowHid(hid);
}

template <typename KeysState>
inline bool repeatKeyStillHeld(const KeysState& state,
                               uint8_t hid,
                               const UIEvent& event) {
  if (state.hid_keys.size() != 1) return false;
  if (!containsHid(state, hid)) return false;
  return state.alt == event.alt &&
         state.ctrl == event.ctrl &&
         state.shift == event.shift &&
         state.fn == event.meta;
}

}  // namespace GroovePuterInput
