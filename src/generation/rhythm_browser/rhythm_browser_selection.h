#ifndef GROOVEPUTER_GENERATION_RHYTHM_BROWSER_SELECTION_H
#define GROOVEPUTER_GENERATION_RHYTHM_BROWSER_SELECTION_H

#include <cstddef>
#include <cstdint>

#include "rhythm_browser_catalog.h"

namespace RhythmBrowser {

// Which rhythm, variant and group a browser shows. No UI and no engine: the
// local DRUMS browser and the SEQTRAK import browser both hold one of these,
// so the rules for moving, entering a group and wrapping a variant exist once.
// Three bytes; the owner keeps one between openings to remember the position.
struct Selection {
  uint8_t group = 0;
  uint8_t index = 0;
  uint8_t variant = 0;

  enum class Move : uint8_t {
    Moved,  // landed on another rhythm of the group; variant reset to 1
    Kept,   // keepCurrent and the current rhythm already belongs to the group
    Empty   // the group has no rhythm; the selection did not change
  };

  static constexpr uint8_t kGroupCount = static_cast<uint8_t>(Group::Count);

  static const char* groupLabel(uint8_t g) {
    static constexpr const char* kLabels[kGroupCount] = {
        "ALL", "HOUSE", "TECHNO", "UKG", "BREAKS", "HIP-HOP", "ACID", "DUB", "ELECTRO", "LO-FI"};
    return kLabels[g < kGroupCount ? g : 0];
  }

  Group groupId() const { return static_cast<Group>(group); }

  bool descriptor(Descriptor& out) const {
    return descriptorAt(index, out);
  }

  // True when the selected rhythm belongs to the selected group. False means
  // the group is empty: nothing may be heard or applied.
  bool inGroup() const {
    Descriptor d{};
    return descriptorAt(index, d) && matchesGroup(d, groupId());
  }

  // Index of the nearest rhythm of the group in `direction`, or the current
  // index when there is none. Used by the list drawing.
  uint8_t neighbor(int direction, uint8_t from) const {
    const int cnt = count();
    int idx = from;
    for (int n = 0; n < cnt; ++n) {
      idx = (idx + cnt + direction) % cnt;
      Descriptor d{};
      if (descriptorAt(static_cast<uint8_t>(idx), d) && matchesGroup(d, groupId()))
        return static_cast<uint8_t>(idx);
    }
    return from;
  }
  uint8_t neighbor(int direction) const { return neighbor(direction, index); }

  // Up/Down (and G with keepCurrent). Moving always resets the variant to 1.
  // keepCurrent (entering a group): stay on the current rhythm, with its
  // variant, when it already belongs to the group.
  Move step(int direction, bool keepCurrent = false) {
    if (keepCurrent && inGroup()) return Move::Kept;
    const int cnt = count();
    for (int n = 0; n < cnt; ++n) {
      index = static_cast<uint8_t>((index + cnt + direction) % cnt);
      Descriptor d{};
      if (descriptorAt(index, d) && matchesGroup(d, groupId())) {
        variant = 0;
        return Move::Moved;
      }
    }
    return Move::Empty;
  }

  // G (+1) and Alt+G (-1): the next or previous group, wrapping, then enter it.
  Move changeGroup(int delta) {
    group = static_cast<uint8_t>((group + kGroupCount + (delta < 0 ? -1 : 1)) % kGroupCount);
    return step(1, true);
  }

  // Left/Right. Does nothing (false) outside the group or with a single variant.
  bool cycleVariant(int delta) {
    Descriptor d{};
    if (!inGroup() || !descriptorAt(index, d) || d.variantCount <= 1) return false;
    variant = static_cast<uint8_t>((variant + d.variantCount + delta) % d.variantCount);
    return true;
  }

  // A remembered position survives between openings; only an out-of-range
  // value (the catalog changed) falls back to the start.
  void normalize() {
    if (group >= kGroupCount) group = 0;
    Descriptor d{};
    if (index >= count() || !descriptorAt(index, d)) {
      index = variant = 0;
    } else if (variant >= d.variantCount) {
      variant = 0;
    }
  }

  // The fixed-seed identity that hearing, the miniature and APPLY all use.
  bool identity(uint32_t contextVersion, Identity& out) const {
    Descriptor d{};
    if (!descriptorAt(index, d)) return false;
    out = Identity{d.source, d.stableId, variant, kBrowserPreviewSeed, contextVersion};
    return true;
  }

  bool materialize(uint32_t contextVersion, Workspace& scratch, Candidate& out) const {
    Identity id{};
    return identity(contextVersion, id) &&
           RhythmBrowser::materialize(id, scratch, out) == Status::Ok;
  }
};

static_assert(sizeof(Selection) == 3, "Selection is remembered by value in static owners");

}  // namespace RhythmBrowser

#endif  // GROOVEPUTER_GENERATION_RHYTHM_BROWSER_SELECTION_H
