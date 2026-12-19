#include "../src/generation/rhythm_browser/rhythm_browser_selection.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace RhythmBrowser;
using Move = Selection::Move;

static int members(uint8_t group) {
  int n = 0;
  for (uint8_t i = 0; i < count(); ++i) {
    Descriptor d{};
    if (descriptorAt(i, d) && matchesGroup(d, static_cast<Group>(group))) ++n;
  }
  return n;
}

int main() {
  // Walking Down through every group visits exactly its members, in catalog
  // order, wraps, and resets the variant to 1 on every move.
  for (uint8_t g = 0; g < Selection::kGroupCount; ++g) {
    const int n = members(g);
    if (n == 0) continue;
    Selection sel{};
    sel.group = g;
    assert(sel.changeGroup(1) != Selection::Move::Empty);  // G enters the next group...
    sel.group = g;
    sel.index = 0;
    assert(sel.step(1, true) != Selection::Move::Empty);
    assert(sel.inGroup());
    const uint8_t start = sel.index;
    int visited = 0;
    do {
      sel.variant = 1;
      assert(sel.step(1) == Selection::Move::Moved || n == 1);
      assert(sel.inGroup());
      if (n > 1) assert(sel.variant == 0);
      ++visited;
    } while (sel.index != start && visited <= n);
    assert(visited == n);
    for (int i = 0; i < n; ++i) { assert(sel.step(-1) != Selection::Move::Empty); assert(sel.inGroup()); }
    assert(sel.index == start);
  }

  // Entering a group keeps the current rhythm (and its variant) when it fits.
  {
    Selection sel{};
    uint8_t house = 0;
    for (uint8_t i = 0; i < count(); ++i) {
      Descriptor d{};
      if (descriptorAt(i, d) && matchesGroup(d, Group::House)) { house = i; break; }
    }
    sel.index = house;
    sel.variant = 1;
    Descriptor d{};
    assert(descriptorAt(house, d));
    if (d.variantCount < 2) sel.variant = 0;
    const uint8_t variant = sel.variant;
    assert(sel.changeGroup(1) == Selection::Move::Kept);  // ALL -> HOUSE
    assert(sel.group == static_cast<uint8_t>(Group::House));
    assert(sel.index == house && sel.variant == variant);
    // Entering a group the rhythm is not in moves forward to its first member.
    Selection other{};
    other.group = static_cast<uint8_t>(Group::House);
    other.index = house;
    for (uint8_t g = 2; g < Selection::kGroupCount; ++g) {
      Selection probe = other;
      probe.group = static_cast<uint8_t>(g - 1);
      probe.variant = 0;
      const Move m = probe.changeGroup(1);
      assert(probe.group == g);
      if (members(g) == 0) assert(m == Move::Empty);
      else {
        assert(probe.inGroup());
        if (m == Move::Moved) assert(probe.variant == 0);
      }
    }
  }

  // Alt+G walks back and wraps below ALL.
  {
    Selection sel{};
    sel.changeGroup(-1);
    assert(sel.group == Selection::kGroupCount - 1);
    sel.changeGroup(1);
    assert(sel.group == 0);
  }

  // An empty group: no move, nothing changes, no variant, not in group.
  {
    Selection sel{};
    sel.group = Selection::kGroupCount;  // matches nothing
    sel.index = 5;
    sel.variant = 1;
    assert(!sel.inGroup());
    assert(sel.step(1) == Selection::Move::Empty);
    assert(sel.step(-1, true) == Selection::Move::Empty);
    assert(sel.index == 5 && sel.variant == 1);
    assert(!sel.cycleVariant(1) && sel.variant == 1);
    assert(sel.neighbor(1) == 5);
  }

  // Variants wrap both ways; a single-variant rhythm ignores Left/Right.
  {
    Selection sel{};
    bool sawMulti = false, sawSingle = false;
    for (uint8_t i = 0; i < count(); ++i) {
      Descriptor d{};
      assert(descriptorAt(i, d));
      sel.index = i;
      sel.variant = 0;
      if (d.variantCount > 1) {
        sawMulti = true;
        assert(sel.cycleVariant(-1) && sel.variant == d.variantCount - 1);
        assert(sel.cycleVariant(1) && sel.variant == 0);
        for (int k = 0; k < d.variantCount; ++k) assert(sel.cycleVariant(1));
        assert(sel.variant == 0);
      } else {
        sawSingle = true;
        assert(!sel.cycleVariant(1) && sel.variant == 0);
      }
    }
    assert(sawMulti);
    (void)sawSingle;
  }

  // A remembered position is kept unless the catalog no longer has it.
  {
    Selection sel{};
    sel.group = 3;
    sel.index = 4;
    sel.variant = 0;
    sel.normalize();
    assert(sel.group == 3 && sel.index == 4);
    sel.group = 200;
    sel.index = 250;
    sel.variant = 9;
    sel.normalize();
    assert(sel.group == 0 && sel.index == 0 && sel.variant == 0);
    Descriptor d{};
    assert(descriptorAt(0, d));
    sel.variant = d.variantCount;  // one past the last variant
    sel.normalize();
    assert(sel.variant == 0);
  }

  // Every selection yields the same candidate whoever asks and whatever the
  // context version: the local page and the SEQTRAK import both materialize
  // through here with the fixed hearing seed.
  {
    Workspace wa{}, wb{};
    Candidate ca{}, cb{};
    for (uint8_t i = 0; i < count(); ++i) {
      Descriptor d{};
      assert(descriptorAt(i, d));
      for (uint8_t v = 0; v < d.variantCount; ++v) {
        Selection sel{};
        sel.index = i;
        sel.variant = v;
        assert(sel.materialize(1u, wa, ca));
        assert(sel.materialize(987654u, wb, cb));
        assert(std::memcmp(ca.drums.voices, cb.drums.voices, sizeof(ca.drums.voices)) == 0);
        const Identity direct{d.source, d.stableId, v, kBrowserPreviewSeed, 1u};
        Candidate cc{};
        assert(RhythmBrowser::materialize(direct, wb, cc) == Status::Ok);
        assert(std::memcmp(ca.drums.voices, cc.drums.voices, sizeof(ca.drums.voices)) == 0);
        assert(ca.identity.previewSeed == kBrowserPreviewSeed);
      }
    }
  }
  std::puts("Rhythm Browser selection: PASS");
}
