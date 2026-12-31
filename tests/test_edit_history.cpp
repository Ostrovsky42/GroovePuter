// The same four slots hold both directions. Saving changes the clean side
// without changing the cursor, and a failed command must never fork history.
#include <cassert>
#include <cstdio>
#include <type_traits>
#include "src/state/undo_owner.h"

using namespace GroovePuterUndo;
using namespace GroovePuterState;

struct Payload { int value; uint8_t padding[kUndoPayloadBytes - sizeof(int)]{}; };

int main() {
  static_assert(!std::is_copy_constructible<UndoOwner>::value);
  static_assert(!std::is_copy_assignable<UndoOwner>::value);
  static_assert(sizeof(Payload) == 1536);
  auto& owner = undoOwner();
  int live = 0;
  auto commit = [&](int next, UndoKind kind = UndoKind::Pattern) {
    assert(owner.commitPrepared(kind, Payload{live}, [&] { live = next; }));
  };
  auto exchange = [&](bool redo, int expected, UndoKind kind = UndoKind::Pattern) {
    assert(owner.selectHistory(redo));
    assert(owner.nextIsRedo() == redo);
    assert(owner.kind() == kind);
    auto swap = [&](Payload& payload) { exchangeFixedValue(live, payload.value); };
    auto valid = [](const Payload&) { return true; };
    const auto result = kind == UndoKind::RuntimePhrase
        ? owner.toggleRuntimePrepared<Payload>(kind, valid, swap)
        : owner.togglePrepared<Payload>(kind, valid, swap);
    assert(result == UndoResult::Restored);
    assert(live == expected);
    assert(owner.committedRevision() == sceneRevisionSnapshot().currentRevision);
  };

  // Roll over several times using the largest admitted payload.
  for (int i = 1; i <= 15; ++i) commit(i);
  assert(owner.undoDepth() == 4 && owner.redoDepth() == 0);
  markSceneSaveSucceeded();
  for (int i = 14; i >= 11; --i) {
    exchange(false, i);
    assert(sceneDirty() && sceneRevisionSnapshot().persistedRevision == 15);
  }
  assert(!owner.selectHistory(false));
  for (int i = 12; i <= 15; ++i) {
    exchange(true, i);
    assert(sceneDirty() == (i != 15));
  }
  assert(!owner.selectHistory(true));
  exchange(false, 14);
  exchange(false, 13);
  markSceneSaveSucceeded();
  exchange(true, 14);
  assert(sceneDirty());
  exchange(false, 13);
  assert(!sceneDirty());
  exchange(false, 12);
  assert(sceneDirty());
  exchange(true, 13);
  assert(!sceneDirty());

  // Rejected admission, wrong context and rejected amendments preserve both sides.
  uint8_t oversized[kUndoPayloadBytes + 1]{};
  assert(!owner.commitPrepared(UndoKind::Pattern, oversized, [] { assert(false); }));
  assert(owner.selectHistory(false));
  assert(owner.togglePrepared<Payload>(UndoKind::Pattern, [](const Payload&) { return false; },
      [](Payload&) { assert(false); }) == UndoResult::ContextUnavailable);
  assert(!owner.amendPrepared<Payload>(UndoKind::Pattern, [] { assert(false); }));
  assert(owner.undoDepth() == 2 && owner.redoDepth() == 2);
  exchange(true, 14);
  commit(50, UndoKind::Song);
  assert(!owner.selectHistory(true));
  exchange(false, 14, UndoKind::Song);
  exchange(false, 13);
  assert(!sceneDirty());

  // An untracked mutation expires both sides even if another edit is
  // committed first. History must never cross that mutation.
  markSceneMutated();
  commit(60);
  assert(owner.undoDepth() == 1 && owner.redoDepth() == 0);
  exchange(false, 13);
  markSceneLoadSucceeded();
  assert(owner.selectHistory(true));
  assert(owner.togglePrepared<Payload>(UndoKind::Pattern, [](const Payload&) { return true; },
      [](Payload&) { assert(false); }) == UndoResult::Expired);
  assert(!owner.hasUndo());

  // A runtime receipt can sit between persistent edits, including at revision zero.
  restoreSceneRevision({0, 0});
  auto working = [&](int next) {
    assert(owner.commitRuntimePrepared(UndoKind::RuntimePhrase, Payload{live}, [&] { live = next; }));
  };
  working(61);
  commit(62);
  working(63);
  commit(64, UndoKind::Generation);
  assert(owner.amendPrepared<Payload>(UndoKind::Generation, [&] { live = 65; }));
  assert(sceneRevisionSnapshot().currentRevision == 3);
  exchange(false, 63, UndoKind::Generation);
  assert(sceneRevisionSnapshot().currentRevision == 1);
  exchange(false, 62, UndoKind::RuntimePhrase);
  exchange(false, 61);
  assert(!sceneDirty());
  exchange(false, 13, UndoKind::RuntimePhrase);
  exchange(true, 61, UndoKind::RuntimePhrase);
  exchange(true, 62);
  exchange(true, 63, UndoKind::RuntimePhrase);
  exchange(true, 65, UndoKind::Generation);
  assert(sceneRevisionSnapshot().currentRevision == 3);
  std::printf("PASS four edits, owner %zu B, payload %zu B\n", sizeof(owner), sizeof(Payload));
}
