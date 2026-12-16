#ifndef GROOVEPUTER_UI_SEQTRAK_DRUM_IMPORT_H
#define GROOVEPUTER_UI_SEQTRAK_DRUM_IMPORT_H

#include "src/midi/seqtrak/config.h"
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
#include "screen_geometry.h"
#include "src/generation/rhythm_browser/rhythm_browser_catalog.h"
#include "src/midi/seqtrak/reader.h"
#include "ui_common.h"
#include "ui_input.h"
#include "ui_widgets.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>

namespace seqtrak {

enum class DrumRowState : uint8_t { Pending, Ready, Unsupported, Failed };

struct DrumGridRow {
  std::array<uint8_t, 16> hits{};
  std::array<uint8_t, 16> custom{};
  uint16_t steps{};
  uint8_t slot{};
  DrumRowState state{DrumRowState::Pending};
  bool dirty{false};
  bool hasValid{false};
  SessionState lastError{SessionState::Idle};
  Address lastErrorAddr{};

  bool hit(int step) const {
    return step >= 0 && step < int(steps) && step < 128 &&
           (hits[step / 8] & (1u << (step % 8))) != 0;
  }
  bool isCustom(int step) const {
    return step >= 0 && step < int(steps) && step < 128 &&
           (custom[step / 8] & (1u << (step % 8))) != 0;
  }
  void setHit(int step, bool on) {
    if (step < 0 || step >= 128) return;
    const uint8_t bit = static_cast<uint8_t>(1u << (step % 8));
    if (on) hits[step / 8] |= bit;
    else hits[step / 8] &= static_cast<uint8_t>(~bit);
  }
  void setCustom(int step, bool on) {
    if (step < 0 || step >= 128) return;
    const uint8_t bit = static_cast<uint8_t>(1u << (step % 8));
    if (on) custom[step / 8] |= bit;
    else custom[step / 8] &= static_cast<uint8_t>(~bit);
  }
};

// Heap-allocated only while Alt+R Rhythm Import is open.
// Reuses the local RhythmBrowser catalog & materializer to prepare an 8->7
// mapping preview without ever mutating local Scene, UndoOwner or SD storage.
class DrumRhythmImport {
 public:
  // Local 8 voices: Kick(0), Snare(1), CHat(2), OHat(3), MidTom(4), HighTom(5), Rim(6), Clap(7)
  // SEQTRAK 7 lanes: KICK(0), SNARE(1), CLAP(2), HAT1(3), HAT2(4), PERC1(5), PERC2(6)
  static constexpr uint8_t kLocalToSeqtrak[8] = {0, 1, 3, 4, 5, 6, 5, 2};


  enum class Phase : uint8_t { Browse = 0, Preview = 1, Applying = 2, Summary = 3 };

  struct PlannedOp {
    uint8_t lane{};
    uint8_t step{};
    uint8_t op{};  // 1 = Add, 2 = Delete
    uint8_t slot{};
    uint16_t steps{};
  };

  explicit DrumRhythmImport(int bar = 0, uint8_t project = 0, uint32_t generation = 0)
      : firstBar_(std::clamp(bar, 0, 7)), lastBar_(firstBar_),
        project_(project), generation_(generation) {
    ensureValidSelection();
    refreshCandidate();
  }

  Phase phase() const { return phase_; }
  bool applying() const { return phase_ == Phase::Applying; }
  bool closed() const { return done_; }

  bool handle(const UIEvent& e,
              const std::array<DrumGridRow, kDrumLanes>& rows,
              bool playing,
              Reader& reader) {
    if (e.event_type != GROOVEPUTER_KEY_DOWN || e.repeat) return true;
    const bool esc = e.key == 27 || e.key == 96 || e.scancode == GROOVEPUTER_ESCAPE;
    const bool enter = e.key == '\n' || e.key == '\r';

    if (phase_ == Phase::Applying) {
      if (esc || UIInput::seqtrakShortcut(e)) {
        requestStop("CANCELLED", reader);
      }
      return true;
    }

    if (phase_ == Phase::Summary) {
      if (esc || enter || e.key == 8 || e.key == 127) {
        done_ = true;
      }
      return true;
    }

    if (esc) {
      if (phase_ == Phase::Preview) {
        phase_ = Phase::Browse;
      } else {
        done_ = true;
      }
      return true;
    }

    if (phase_ == Phase::Preview) {
      if (enter) {
        if (playing) {
          UI::showToast("STOP FIRST", 900);
          return true;
        }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        if (reader.editUnknown()) {
          UI::showToast("CHECK DEVICE FIRST", 1100);
          return true;
        }
        if (opTotal_ == 0) {
          okCount_ = 0;
          unkCount_ = 0;
          probeLockedSkipped_ = 0;
          faultReason_ = nullptr;
          phase_ = Phase::Summary;
          return true;
        }
        phase_ = Phase::Applying;
        opCursor_ = 0;
        okCount_ = 0;
        unkCount_ = 0;
        probeLockedSkipped_ = 0;
        waitVerify_ = false;
        stopRequested_ = false;
        faultReason_ = nullptr;
#else
        (void)reader;
        UI::showToast("READ ONLY", 900);
#endif
      }
      return true;
    }

    // Repeat only by explicit choice. The cursor anchors the first bar.
    if (!e.ctrl && !e.alt && !e.meta && (e.key == '-' || e.key == '=' || e.key == '+')) {
      lastBar_ = std::clamp(lastBar_ + (e.key == '-' ? -1 : 1), firstBar_, 7);
      return true;
    }
    // Phase::Browse
    const bool altGroupBack =
        e.alt && !e.ctrl && !e.meta &&
        (e.key == 'g' || e.key == 'G' || e.scancode == GROOVEPUTER_G);
    if (altGroupBack) {
      const uint8_t cnt = static_cast<uint8_t>(RhythmBrowser::Group::Count);
      group_ = static_cast<uint8_t>((group_ + cnt - 1) % cnt);
      stepSelection(1, true);
      return true;
    }
    if (e.alt || e.ctrl || e.meta) return true;

    const int nav = UIInput::navCode(e);
    if (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN) {
      stepSelection(nav == GROOVEPUTER_UP ? -1 : 1, false);
      return true;
    }
    if (e.key == 'g' || e.key == 'G') {
      const uint8_t cnt = static_cast<uint8_t>(RhythmBrowser::Group::Count);
      group_ = static_cast<uint8_t>((group_ + 1) % cnt);
      stepSelection(1, true);
      return true;
    }
    if (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT) {
      RhythmBrowser::Descriptor d{};
      if (selectionInGroup() && RhythmBrowser::descriptorAt(index_, d) &&
          d.variantCount > 1) {
        const int delta = (nav == GROOVEPUTER_LEFT) ? -1 : 1;
        variant_ = static_cast<uint8_t>(
            (int(variant_) + int(d.variantCount) + delta) % d.variantCount);
      }
      return true;
    }
    if (enter) {
      if (!selectionInGroup()) {
        UI::showToast("EMPTY GROUP", 900);
        return true;
      }
      if (preparePreview(rows)) {
        phase_ = Phase::Preview;
      } else {
        UI::showToast("UNAVAILABLE", 900);
      }
      return true;
    }
    return true;
  }

  void tick(bool playing,
            uint8_t project,
            uint32_t generation,
            std::array<DrumGridRow, kDrumLanes>& rows,
            Reader& reader) {
    (void)project;
    (void)generation;
    (void)rows;
    (void)reader;
    if (phase_ == Phase::Browse) {
      refreshCandidate();
      refreshMiniature(rows);
    }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (phase_ != Phase::Applying) return;
    if (playing && !stopRequested_) requestStop("STOP FIRST", reader);
    if (phase_ != Phase::Applying) return;
    if (waitVerify_) {
      if (!reader.editFinished()) return;
      waitVerify_ = false;
      const auto& op = pending_;
      const uint8_t code = reader.editOutcomeCode();
      if (code == 1) {
        rows[op.lane].setHit(op.step, op.op == 1);
        if (op.op == 2) rows[op.lane].setCustom(op.step, false);
        ++okCount_;
        ++opCursor_;
        if (stopRequested_) {
          phase_ = Phase::Summary;
          return;
        }
      } else if (code == 4) {
        // Preflight discovered an unseen param/cond/custom lock (0 writes sent).
        // Cache the lock on the grid row and safely skip to remaining steps.
        rows[op.lane].setCustom(op.step, true);
        ++probeLockedSkipped_;
        ++opCursor_;
        if (stopRequested_) {
          phase_ = Phase::Summary;
          return;
        }
      } else {
        if (code == 3) {
          ++unkCount_;
          faultReason_ = "CHECK DEVICE";
        } else if (reader.drumLockReadFailed()) {
          // Nothing was sent and the lane is unchanged: no dirty mark.
          if (!stopRequested_) faultReason_ = "LOCK READ FAILED";
        } else if (!stopRequested_) {
          rows[op.lane].dirty = true;
          faultReason_ = "LANE CHANGED";
        }
        phase_ = Phase::Summary;
        return;
      }
    }
    if (opCursor_ >= opTotal_) {
      faultReason_ = nullptr;
      phase_ = Phase::Summary;
      return;
    }
    if (generation != generation_ || project != project_ || !reader.usbConnected() ||
        reader.usbGeneration() != generation_ || !nextOperation()) {
      faultReason_ = "CONTEXT CHANGED";
      phase_ = Phase::Summary;
      return;
    }
    const auto& next = pending_;
    const auto& row = rows[next.lane];
    if (row.state != DrumRowState::Ready || row.dirty || row.slot != next.slot ||
        row.steps != next.steps || row.isCustom(next.step) || row.hit(next.step) == (next.op == 1) ||
        reader.editUnknown() || reader.wireLocked()) {
      faultReason_ = reader.wireLocked() ? "USB LOCKED: REPLUG"
          : reader.editUnknown() ? "CHECK DEVICE" : "LANE CHANGED";
      phase_ = Phase::Summary;
      return;
    }
    const DrumEditOp dop = (next.op == 1) ? DrumEditOp::Add : DrumEditOp::Delete;
    if (!reader.applyDrumEdit({generation, project, next.lane, next.slot,
                               next.steps, next.step, dop, 60, 100, 120,
                               false})) {
      faultReason_ = "BUSY/REFUSED";
      phase_ = Phase::Summary;
      return;
    }
    waitVerify_ = true;
#else
    (void)playing;
#endif
  }

  void draw(IGfx& gfx) const {
    static constexpr const char* kGroups[] = {
        "ALL", "HOUSE", "TECHNO", "UKG", "BREAKS", "HIP-HOP", "ACID", "DUB", "ELECTRO", "LO-FI"};
    static_assert(sizeof(kGroups) / sizeof(kGroups[0]) ==
                      static_cast<size_t>(RhythmBrowser::Group::Count),
                  "SEQTRAK import group labels must match RhythmBrowser::Group");
    const auto& b = Layout::CONTENT;
    const IGfxColor orange(0xFF8A3D);
    UI::publishShellFeelOverlay(false);
    gfx.fillRect(b.x, b.y, b.w, b.h, IGfxColor::Black());

    char line[48]{};
    char range[16];
    if (firstBar_ == lastBar_) std::snprintf(range, sizeof(range), "BAR %c", '1' + firstBar_);
    else std::snprintf(range, sizeof(range), "BARS %c-%c", '1' + firstBar_, '1' + lastBar_);
    gfx.setTextColor(orange);
    if (phase_ == Phase::Browse) {
      std::snprintf(line, sizeof(line), "SEQTRAK IMPORT [%s]", kGroups[group_]);
      gfx.drawText(4, b.y, line);
      const bool valid = selectionInGroup();
      if (!valid) {
        gfx.setTextColor(COLOR_WHITE);
        gfx.drawText(8, b.y + 20, "EMPTY GROUP");
      } else {
        const auto neighbor = [&](int dir) {
          const int cnt = RhythmBrowser::count();
          int idx = index_;
          for (int n = 0; n < cnt; ++n) {
            idx = (idx + cnt + dir) % cnt;
            RhythmBrowser::Descriptor d{};
            if (RhythmBrowser::descriptorAt(uint8_t(idx), d) &&
                RhythmBrowser::matchesGroup(d, RhythmBrowser::Group(group_))) {
              return idx;
            }
          }
          return int(index_);
        };
        RhythmBrowser::Descriptor d{};
        gfx.setTextColor(IGfxColor(0x909090));
        if (RhythmBrowser::descriptorAt(uint8_t(neighbor(-1)), d)) {
          std::snprintf(line, sizeof(line), "%.27s", d.name);
          gfx.drawText(12, b.y + 14, line);
        }
        gfx.setTextColor(orange);
        if (RhythmBrowser::descriptorAt(index_, d)) {
          gfx.drawText(4, b.y + 26, ">");
          std::snprintf(line, sizeof(line), "%.27s", d.name);
          gfx.drawText(12, b.y + 26, line);
          std::snprintf(line, sizeof(line), "VAR %u/%u",
                        unsigned(variant_) + 1, unsigned(d.variantCount));
          gfx.setTextColor(COLOR_WHITE);
          gfx.drawText(12, b.y + 52, line);
        }
        gfx.setTextColor(IGfxColor(0x909090));
        if (RhythmBrowser::descriptorAt(uint8_t(neighbor(1)), d)) {
          std::snprintf(line, sizeof(line), "%.27s", d.name);
          gfx.drawText(12, b.y + 38, line);
        }
      }
      if (valid && candidateValid_ && candidateIndex_ == index_ &&
          candidateVariant_ == variant_) {
        const int mx = b.x + 186, my = b.y + 14;
        for (int step = 4; step < 16; step += 4)
          gfx.drawLine(mx + step * 3 - 1, my, mx + step * 3 - 1,
                       my + 6 * 6 + 4, COLOR_LIGHT_GRAY);
        for (int lane = 0; lane < kDrumLanes; ++lane)
          for (int step = 0; step < 16; ++step)
            if (miniature_[lane] & (1u << step))
              gfx.fillRect(mx + step * 3, my + lane * 6, 2, 4,
                           miniatureSkipped_[lane] ? IGfxColor(0x909090) : COLOR_WHITE);
      }
      gfx.setTextColor(COLOR_WHITE);
      std::snprintf(line, sizeof(line), "%s  -/= REPEAT  MINI:B%d", range, firstBar_ + 1);
      gfx.drawText(12, b.y + 68, line);
      gfx.drawText(12, b.y + 79, "ENTER PREVIEW   ESC CANCEL");
      UI::publishShellInfo("U/D RHYTHM  G GROUP", "L/R VAR  ENT PREVIEW");
      UI::drawStandardFooter(gfx, "U/D RHYTHM  G GROUP", "L/R VAR  ENT NEXT");
      return;
    }

    if (phase_ == Phase::Preview) {
      RhythmBrowser::Descriptor d{};
      RhythmBrowser::descriptorAt(index_, d);
      std::snprintf(line, sizeof(line), "MAP 8->7: %s", d.name ? d.name : "RHYTHM");
      gfx.drawText(4, b.y, line);
      gfx.setTextColor(COLOR_WHITE);
      std::snprintf(line, sizeof(line), "OPS +%u -%u (%s)",
                    unsigned(addCount_), unsigned(delCount_), range);
      gfx.drawText(4, b.y + 14, line);
      std::snprintf(line, sizeof(line), "MRG(PERC1):%u SKIP:%u KNOWN LCK:%u",
                    unsigned(mergeConflicts_), unsigned(skippedLanes_),
                    unsigned(knownLockedSkipped_));
      gfx.drawText(4, b.y + 27, line);
      std::snprintf(line, sizeof(line), "LEN!=16:%u  OMIT:TIM/FX/PRB/VEL",
                    unsigned(lengthMismatches_));
      gfx.drawText(4, b.y + 40, line);
      gfx.drawText(4, b.y + 52, "UNSEEN P/C LOCKS SKIPPED ON TX");
      gfx.drawText(4, b.y + 62, "LOCAL SCENE UNTOUCHED");
      gfx.setTextColor(orange);
      gfx.drawText(4, b.y + 74, "ENTER WRITE VERIFIED   ESC BACK");
      UI::publishShellInfo("ENT WRITE  ESC BACK", "READS & VERIFIES EACH OP");
      UI::drawStandardFooter(gfx, "ENT WRITE  ESC BACK", "LOCAL UNTOUCHED");
      return;
    }

    if (phase_ == Phase::Applying) {
      gfx.drawText(4, b.y, stopRequested_ ? "STOPPING / CHECKING..." : "SEQTRAK IMPORTING...");
      gfx.setTextColor(COLOR_WHITE);
      std::snprintf(line, sizeof(line), "OP %u/%u  OK:%u LCK:%u",
                    unsigned(opCursor_) + (opCursor_ < opTotal_ ? 1u : 0u),
                    unsigned(opTotal_), unsigned(okCount_),
                    unsigned(probeLockedSkipped_));
      gfx.drawText(4, b.y + 24, line);
      gfx.drawText(4, b.y + 44, "DO NOT DISCONNECT USB");
      UI::publishShellInfo("WRITING & VERIFYING", "ESC STOP");
      UI::drawStandardFooter(gfx, "WRITING & VERIFYING", "ESC STOP");
      return;
    }

    // Phase::Summary
    const uint16_t left = leftCount();
    const uint16_t totalLocked = lockedSkipped();
    // Every planned op was skipped by a probe lock: nothing reached the device.
    const bool nothingWritten = !faultReason_ && opTotal_ > 0 && okCount_ == 0 &&
                                probeLockedSkipped_ == opTotal_;
    const char* title = faultReason_ ? "IMPORT STOPPED"
        : nothingWritten ? "NOTHING WRITTEN" : "IMPORT COMPLETE";
    gfx.drawText(4, b.y, title);
    gfx.setTextColor(COLOR_WHITE);
    std::snprintf(line, sizeof(line), "OK:%u LCK:%u UNK:%u LEFT:%u",
                  unsigned(okCount_), unsigned(totalLocked),
                  unsigned(unkCount_), unsigned(left));
    gfx.drawText(4, b.y + 18, line);
    if (faultReason_) {
      gfx.drawText(4, b.y + 32, faultReason_);
    } else if (skippedLanes_ || totalLocked) {
      std::snprintf(line, sizeof(line), "SKIP:%u LCK:%u (PROBE:%u) KEPT",
                    unsigned(skippedLanes_), unsigned(totalLocked),
                    unsigned(probeLockedSkipped_));
      gfx.drawText(4, b.y + 32, line);
    }
    gfx.drawText(4, b.y + 68, "ESC / ENTER BACK TO DRUMS");
    UI::publishShellInfo(faultReason_ ? "CHECK DRUM GRID" : title, "ESC BACK");
    UI::drawStandardFooter(gfx, "ENT/ESC BACK", "SEQTRAK DRUMS");
  }

  uint16_t plannedTotal() const { return opTotal_; }
  uint16_t addCount() const { return addCount_; }
  uint16_t delCount() const { return delCount_; }
  uint16_t mergeConflicts() const { return mergeConflicts_; }
  uint16_t skippedLanes() const { return skippedLanes_; }
  uint16_t lengthMismatches() const { return lengthMismatches_; }
  uint16_t knownLockedSkipped() const { return knownLockedSkipped_; }
  uint16_t probeLockedSkipped() const { return probeLockedSkipped_; }
  uint16_t lockedSkipped() const {
    return static_cast<uint16_t>(knownLockedSkipped_ + probeLockedSkipped_);
  }
  uint16_t okCount() const { return okCount_; }
  uint16_t unkCount() const { return unkCount_; }
  uint16_t leftCount() const {
    const uint16_t accounted = uint16_t(opCursor_ + unkCount_);
    return opTotal_ > accounted ? uint16_t(opTotal_ - accounted) : 0u;
  }

 private:
  void requestStop(const char* reason, Reader& reader) {
    if (stopRequested_) return;
    stopRequested_ = true;
    faultReason_ = reason;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (waitVerify_) {
      if (!reader.editFinished()) reader.cancelEdit();
      return;
    }
#else
    (void)reader;
#endif
    phase_ = Phase::Summary;
  }

  bool selectionInGroup() const {
    RhythmBrowser::Descriptor d{};
    return RhythmBrowser::descriptorAt(index_, d) &&
           RhythmBrowser::matchesGroup(d, RhythmBrowser::Group(group_));
  }

  void ensureValidSelection() {
    if (!selectionInGroup()) stepSelection(1, true);
  }

  void stepSelection(int dir, bool fromStart) {
    const int cnt = RhythmBrowser::count();
    if (cnt <= 0) return;
    int idx = fromStart ? (dir > 0 ? cnt - 1 : 0) : int(index_);
    for (int n = 0; n < cnt; ++n) {
      idx = (idx + cnt + dir) % cnt;
      RhythmBrowser::Descriptor d{};
      if (RhythmBrowser::descriptorAt(uint8_t(idx), d) &&
          RhythmBrowser::matchesGroup(d, RhythmBrowser::Group(group_))) {
        index_ = uint8_t(idx);
        if (variant_ >= d.variantCount) variant_ = 0;
        return;
      }
    }
  }

  void refreshCandidate() {
    if (candidateCached_ && candidateIndex_ == index_ && candidateVariant_ == variant_) return;
    candidateCached_ = true;
    candidateIndex_ = index_;
    candidateVariant_ = variant_;
    RhythmBrowser::Descriptor d{};
    candidateValid_ = RhythmBrowser::descriptorAt(index_, d) &&
        RhythmBrowser::materialize({d.source, d.stableId, variant_, RhythmBrowser::kBrowserPreviewSeed, 1u},
                                   workspace_, candidate_) == RhythmBrowser::Status::Ok;
  }

  int mappedVoices(int lane, int step) const {
    int count = 0;
    for (int lv = 0; lv < 8; ++lv)
      if (kLocalToSeqtrak[lv] == lane && candidate_.drums.voices[lv].steps[step].hit != 0)
        ++count;
    return count;
  }

  // Predict the first selected bar after the plan, preserving unavailable and locked steps.
  void refreshMiniature(const std::array<DrumGridRow, kDrumLanes>& rows) {
    for (int lane = 0; lane < kDrumLanes; ++lane) {
      const auto& row = rows[lane];
      const bool skipped = row.state != DrumRowState::Ready || row.dirty || row.steps <= firstBar_ * 16;
      miniatureSkipped_[lane] = skipped;
      miniature_[lane] = 0;
      for (int step = 0; step < 16; ++step) {
        const int absolute = firstBar_ * 16 + step;
        const bool current = row.hit(absolute);
        const bool writable = candidateValid_ && !skipped && absolute < row.steps && !row.isCustom(absolute);
        const bool result = writable ? mappedVoices(lane, step) != 0 : current;
        if (result) miniature_[lane] |= uint16_t(1u << step);
      }
    }
  }

  bool preparePreview(const std::array<DrumGridRow, kDrumLanes>& rows) {
    refreshCandidate();
    if (!candidateValid_) return false;

    opTotal_ = 0;
    addCount_ = 0;
    delCount_ = 0;
    mergeConflicts_ = 0;
    skippedLanes_ = 0;
    lengthMismatches_ = 0;
    knownLockedSkipped_ = 0;
    probeLockedSkipped_ = 0;

    changes_ = {};
    scan_ = firstBar_ * kDrumLanes * 16;
    for (uint8_t lane = 0; lane < kDrumLanes; ++lane) {
      const auto& row = rows[lane];
      if (row.state != DrumRowState::Ready || row.dirty || row.steps <= firstBar_ * 16) {
        ++skippedLanes_;
        continue;
      }
      slots_[lane] = row.slot;
      lengths_[lane] = row.steps;
      if (row.steps != 16) ++lengthMismatches_;
      const int end = std::min<int>(row.steps, (lastBar_ + 1) * 16);
      for (int step = firstBar_ * 16; step < end; ++step) {
        const int voices = mappedVoices(lane, step % 16);
        if (voices > 1) ++mergeConflicts_;
        const bool want = voices != 0;
        if (row.hit(step) == want) continue;
        if (row.isCustom(step)) { ++knownLockedSkipped_; continue; }
        changes_[step / 16][lane] |= uint16_t(1u << (step % 16));
        ++opTotal_;
        if (want) ++addCount_;
        else ++delCount_;
      }
    }
    return true;
  }

  // Frozen plan, one bit per cell. Stream in bar/lane/step order.
  bool nextOperation() {
    while (scan_ < (lastBar_ + 1) * int(kDrumLanes) * 16) {
      const int pos = scan_++;
      const int bar = pos / (16 * kDrumLanes);
      const uint8_t lane = (pos / 16) % kDrumLanes;
      const int s = pos % 16;
      if (!(changes_[bar][lane] & (1u << s))) continue;
      pending_ = {lane, uint8_t(bar * 16 + s), uint8_t(mappedVoices(lane, s) ? 1 : 2),
                  slots_[lane], lengths_[lane]};
      return true;
    }
    return false;
  }

  int firstBar_, lastBar_;
  uint8_t project_;
  uint32_t generation_;
  int scan_{};
  PlannedOp pending_{};
  std::array<std::array<uint16_t, kDrumLanes>, 8> changes_{};
  std::array<uint8_t, kDrumLanes> slots_{};
  std::array<uint16_t, kDrumLanes> lengths_{};
  Phase phase_{Phase::Browse};
  uint8_t group_{0}, index_{0}, variant_{0};
  RhythmBrowser::Workspace workspace_{};
  RhythmBrowser::Candidate candidate_{};
  uint8_t candidateIndex_{0}, candidateVariant_{0};
  bool candidateCached_{false}, candidateValid_{false};
  std::array<uint16_t, kDrumLanes> miniature_{};
  std::array<bool, kDrumLanes> miniatureSkipped_{};
  uint16_t opTotal_{0}, opCursor_{0};
  uint16_t addCount_{0}, delCount_{0}, mergeConflicts_{0}, skippedLanes_{0},
      lengthMismatches_{0}, knownLockedSkipped_{0}, probeLockedSkipped_{0};
  uint16_t okCount_{0}, unkCount_{0};
  bool waitVerify_{false}, done_{false}, stopRequested_{false};
  const char* faultReason_{nullptr};
};

}  // namespace seqtrak
#endif

#endif  // GROOVEPUTER_UI_SEQTRAK_DRUM_IMPORT_H
