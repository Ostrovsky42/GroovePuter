#include <cassert>
#include <cstdint>
#include <vector>

#include "src/input/cardputer_input_edges.h"
#include "src/ui/undo_ux.h"
#include "src/input/cardputer_diagnostic_shortcut.h"

namespace {
struct FakeKeysState {
  bool alt = false;
  bool ctrl = false;
  bool shift = false;
  bool fn = false;
  std::vector<uint8_t> hid_keys;
  std::vector<char> word;
};
}

int main() {
  using namespace GroovePuterInput;

  FakeKeysState empty{};
  // ADV Fn maps to meta. Ctrl+Y remains an alternative to Fn+Ctrl+Z.
  UIEvent history{};
  history.event_type = GROOVEPUTER_KEY_DOWN;
  history.ctrl = true;
  for (char key : {'z', 'Z', char(26), char(0)}) {
    history.key = key;
    history.scancode = key ? GROOVEPUTER_NO_SCANCODE : GROOVEPUTER_Z;
    history.meta = false;
    assert(GroovePuterUndoUx::isUndoShortcut(history));
    assert(!GroovePuterUndoUx::isRedoShortcut(history));
    history.meta = true;
    assert(!GroovePuterUndoUx::isUndoShortcut(history));
    assert(GroovePuterUndoUx::isRedoShortcut(history));
    assert(!mayRepeat(history));
    auto promoted = history;
    assert(GroovePuterUndoUx::promoteUndoShortcut(promoted));
    assert(GroovePuterUndoUx::isUndoEvent(promoted));
  }
  history.alt = true;
  assert(!GroovePuterUndoUx::promoteUndoShortcut(history));
  history.alt = false;
  history.ctrl = false;
  assert(!GroovePuterUndoUx::promoteUndoShortcut(history));
  history.ctrl = true;
  history.event_type = GROOVEPUTER_KEY_UP;
  assert(!GroovePuterUndoUx::promoteUndoShortcut(history));
  history.event_type = GROOVEPUTER_KEY_DOWN;
  history.scancode = GROOVEPUTER_Y;
  assert(!GroovePuterUndoUx::promoteUndoShortcut(history));
  history.meta = false;
  assert(GroovePuterUndoUx::isRedoShortcut(history));

  FakeKeysState undoZ{};
  undoZ.ctrl = true;
  undoZ.hid_keys = {0x1d};
  FakeKeysState redoZ = undoZ;
  redoZ.fn = true;
  assert(shouldDispatchHid(redoZ, empty, true, 0x1d));
  assert(!shouldDispatchHid(redoZ, undoZ, true, 0x1d));
  assert(!shouldDispatchHid(undoZ, redoZ, true, 0x1d));
  assert(!shouldDispatchHid(redoZ, redoZ, true, 0x1d));

  uint32_t mask = 0;
  assert(!claimHistoryZWord(redoZ, empty, true, 'z', mask));  // HID owns Z
  redoZ.hid_keys.clear();
  redoZ.word = {char(26)};
  assert(!claimHistoryZWord(redoZ, undoZ, true, 26, mask));  // held across Fn
  assert(claimHistoryZWord(redoZ, empty, true, 26, mask));
  assert(!claimHistoryZWord(redoZ, empty, true, 'z', mask));  // one event
  assert(!shouldDispatchHid(undoZ, redoZ, true, 0x1d));
  mask = 0;
  assert(!claimHistoryZWord(redoZ, empty, true, 'x', mask));
  redoZ.alt = true;
  assert(!claimHistoryZWord(redoZ, empty, true, 'Z', mask));
  redoZ.alt = false;
  assert(claimHistoryZWord(redoZ, empty, true, 'Z', mask));

  FakeKeysState altT{};
  altT.alt=true;
  altT.word={'t'};
  assert(altTWordOnly(altT,'t') && altTWordOnly(altT,'T'));
  assert(!altTWordOnly(altT,'r'));
  altT.hid_keys={0x17};
  assert(shouldDispatchHid(altT,empty,true,0x17) && !altTWordOnly(altT,'t'));
  assert(!shouldDispatchHid(altT,altT,true,0x17));
  altT.ctrl=true;
  altT.hid_keys.clear();
  assert(!altTWordOnly(altT,'T'));
  FakeKeysState fnD{};
  fnD.fn = true;
  fnD.hid_keys = {0x07};
  fnD.word = {'d'};
  char diagnosticKey = 0;
  uint32_t diagnosticMask = 0;
  unsigned diagnosticDispatches = 0;
  if (shouldDispatchHid(fnD, empty, true, 0x07) &&
      claimDiagnosticFnD(fnD, 0x07, diagnosticKey, diagnosticMask))
    ++diagnosticDispatches;
  char diagnosticWord = 'd';
  if (shouldDispatchWord(fnD, empty, true, diagnosticWord) &&
      !wordLetterAlreadyDispatched(diagnosticWord, diagnosticMask))
    ++diagnosticDispatches;
  assert(diagnosticDispatches == 1 && diagnosticKey == 'd');
  assert(!shouldDispatchHid(fnD, fnD, true, 0x07));
  FakeKeysState releasedFn = fnD;
  releasedFn.fn = false;
  assert(!shouldDispatchHid(releasedFn, fnD, true, 0x07));
  assert(!claimDiagnosticFnD(releasedFn, 0x07, diagnosticKey, diagnosticMask));
  FakeKeysState tab{};
  tab.hid_keys = {kCardputerTabHid};
  assert(shouldDispatchHid(tab, empty, true, kCardputerTabHid));
  assert(!shouldDispatchHid(tab, tab, true, kCardputerTabHid));

  FakeKeysState fnTab = tab;
  fnTab.fn = true;
  assert(shouldDispatchHid(fnTab, tab, true, kCardputerTabHid));
  assert(!shouldDispatchHid(tab, fnTab, true, kCardputerTabHid));
  assert(modifierReleased(tab, fnTab));

  FakeKeysState fnRight{};
  fnRight.fn = true;
  fnRight.hid_keys = {0x30};
  assert(shouldDispatchHid(fnRight, fnTab, true, 0x30));

  FakeKeysState wordA{};
  wordA.hid_keys = {0x04};
  wordA.word = {'a'};
  char wordAValue = wordA.word.front();
  assert(shouldDispatchWord(wordA, empty, true, wordAValue));
  assert(wordAValue == 'a');
  wordAValue = wordA.word.front();
  assert(!shouldDispatchWord(wordA, wordA, true, wordAValue));

  FakeKeysState wordOnlyTab{};
  wordOnlyTab.word = {'\t'};
  char wordOnlyTabValue = wordOnlyTab.word.front();
  assert(shouldDispatchWord(wordOnlyTab, empty, true, wordOnlyTabValue));
  assert(wordOnlyTabValue == GROOVEPUTER_WORD_TAB_SENTINEL);
  assert(normalizeKeyChar(wordOnlyTabValue) == '\t');

  FakeKeysState duplicateTab{};
  duplicateTab.hid_keys = {kCardputerTabHid};
  duplicateTab.word = {'\t'};
  char duplicateTabValue = duplicateTab.word.front();
  assert(!shouldDispatchWord(duplicateTab, empty, true, duplicateTabValue));
  assert(duplicateTabValue == '\t');

  struct ArrowShadowCase {
    uint8_t hid;
    char plain;
    char shifted;
  };
  const ArrowShadowCase arrowShadows[] = {
      {kCardputerArrowUpHid, ';', ':'},
      {kCardputerArrowLeftHid, ',', '<'},
      {kCardputerArrowDownHid, '.', '>'},
      {kCardputerArrowRightHid, '/', '?'},
  };
  for (const auto& shadow : arrowShadows) {
    for (const char wordValue : {shadow.plain, shadow.shifted}) {
      FakeKeysState physicalArrow{};
      physicalArrow.hid_keys = {shadow.hid};
      physicalArrow.word = {wordValue};
      char dispatchedWord = physicalArrow.word.front();
      assert(!shouldDispatchWord(
          physicalArrow, empty, true, dispatchedWord));
      assert(dispatchedWord == wordValue);
    }
  }

  char heldWordTabValue = wordOnlyTab.word.front();
  assert(!shouldDispatchWord(wordOnlyTab, wordOnlyTab, true, heldWordTabValue));
  assert(heldWordTabValue == '\t');

  const uint16_t digitThreeMask = digitDispatchMask('3');
  assert(digitThreeMask != 0);
  assert(wordDigitAlreadyDispatched('3', digitThreeMask));
  assert(!wordDigitAlreadyDispatched('4', digitThreeMask));
  assert(digitDispatchMask('x') == 0);

  UIEvent arrow{};
  arrow.scancode = GROOVEPUTER_RIGHT;
  assert(mayRepeat(arrow));
  UIEvent fnEvent{};
  fnEvent.scancode = GROOVEPUTER_RIGHT;
  fnEvent.meta = true;
  assert(!mayRepeat(fnEvent));

  arrow.meta = true;
  assert(!mayRepeat(arrow));
  arrow.meta = false;
  arrow.key = '\t';
  arrow.scancode = GROOVEPUTER_TAB;
  assert(!mayRepeat(arrow));

  UIEvent enter{};
  enter.key = '\n';
  assert(!mayRepeat(enter));

  UIEvent bracket{};
  bracket.key = ']';
  assert(!mayRepeat(bracket));

  // Alt+Up/Down repeats only where the page asks (Melody roll scrolling);
  // Alt+Left/Right and other modifiers never do.
  UIEvent altUp{};
  altUp.scancode = GROOVEPUTER_UP;
  altUp.alt = true;
  assert(!mayRepeat(altUp));
  assert(mayRepeat(altUp, true));
  altUp.scancode = GROOVEPUTER_DOWN;
  assert(mayRepeat(altUp, true));
  altUp.scancode = GROOVEPUTER_RIGHT;
  assert(!mayRepeat(altUp, true));
  altUp.scancode = GROOVEPUTER_UP;
  altUp.ctrl = true;
  assert(!mayRepeat(altUp, true));
  UIEvent altEnter{};
  altEnter.key = '\n';
  altEnter.alt = true;
  assert(!mayRepeat(altEnter, true));

  FakeKeysState rightOnly{};
  rightOnly.hid_keys = {0x38};
  UIEvent rightEvent{};
  rightEvent.scancode = GROOVEPUTER_RIGHT;
  assert(repeatKeyStillHeld(rightOnly, 0x38, rightEvent));
  rightOnly.fn = true;
  assert(!repeatKeyStillHeld(rightOnly, 0x38, rightEvent));
  return 0;
}
