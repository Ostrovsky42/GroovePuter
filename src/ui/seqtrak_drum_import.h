#ifndef GROOVEPUTER_UI_SEQTRAK_DRUM_IMPORT_H
#define GROOVEPUTER_UI_SEQTRAK_DRUM_IMPORT_H

#include "src/midi/seqtrak/config.h"
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
#include "screen_geometry.h"
#include "arrangement_style.h"
#include "src/midi/midi_device_profile_descriptor.h"
#include "components/rhythm_browser_view.h"
#include "rhythm_audition_session.h"
#include "src/generation/rhythm_browser/rhythm_browser_catalog.h"
#include "src/generation/rhythm_browser/rhythm_browser_selection.h"
#include "src/midi/seqtrak/reader.h"
#include "src/ui/seqtrak_drum_paste.h"
#include "ui_common.h"
#include "ui_theme.h"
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
  // The stale read happened while the SEQTRAK was playing (STOP SEQTRAK, not STALE).
  bool stalePlaying{false};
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

// What the import needs from its caller to hear a rhythm: the engine and its
// audio guard, and whether the drum grid is still settling (a scan under way).
// Without a host (tests of the plan alone) hearing is simply unavailable.
struct AuditionHost {
  MiniAcid* engine{nullptr};
  AudioGuard guard{};
  bool gridBusy{false};
};

// Heap-allocated only while Alt+R Rhythm Import (or Ctrl+V Bar Paste) is open.
// Reuses the local RhythmBrowser catalog & materializer to prepare an 8->7
// mapping preview without ever mutating local Scene, UndoOwner or SD storage.
class DrumRhythmImport {
 public:
  // Local 8 voices: Kick(0), Snare(1), CHat(2), OHat(3), MidTom(4), HighTom(5), Rim(6), Clap(7)
  // SEQTRAK 7 lanes: KICK(0), SNARE(1), CLAP(2), HAT1(3), HAT2(4), PERC1(5), PERC2(6)
  // Import uses the factory instrument map even if performance routes were edited.
  static constexpr auto kLocalToSeqtrak = [] {
    constexpr auto& routes = GroovePuterMidi::deviceProfileDescriptor(
        GroovePuterMidi::MidiDeviceProfile::SeqtrakNative).drumRoutes;
    std::array<uint8_t, 8> channels{};
    for (unsigned i = 0; i < channels.size(); ++i) channels[i] = routes[i].channel;
    return channels;
  }();
  static_assert(kLocalToSeqtrak[4] == 5 && kLocalToSeqtrak[6] == 5, "MidTom and Rim share PERC1");


  enum class Phase : uint8_t { Browse = 0, Preview = 1, Applying = 2, Summary = 3 };

  struct PlannedOp {
    uint8_t lane{};
    uint8_t step{};
    uint8_t op{};  // 1 = Add, 2 = Delete
    uint8_t slot{};
    uint16_t steps{};
  };

  // host (optional) hears each verified write, so the grid's packed cells follow the
  // browser. Without one (tests of the browse and plan) nothing else changes.
  explicit DrumRhythmImport(int bar = 0, uint8_t project = 0, uint32_t generation = 0,
                            RhythmBrowser::Selection remembered = {},
                            SeqtrakDrumPaste::DrumBarHost* host = nullptr)
      : firstBar_(std::clamp(bar, 0, 7)), lastBar_(firstBar_),
        project_(project), generation_(generation), sel_(remembered) {
    host_ = host;
    sel_.normalize();
    if (!sel_.inGroup()) sel_.step(1, true);
    refreshCandidate();
  }
  DrumRhythmImport(const DrumRhythmImport&) = delete;
  DrumRhythmImport& operator=(const DrumRhythmImport&) = delete;

  Phase phase() const { return phase_; }
  // The position to remember for the next opening (group, rhythm, variant).
  RhythmBrowser::Selection selection() const { return sel_; }
  bool auditioning() const { return audition_.active(); }
  // Space belongs to the browser only while it is browsing.
  bool browsing() const { return phase_ == Phase::Browse; }
  void endAudition() { audition_.stop(); }
  // Fn+1..0 from anywhere in the Studio: the same audition mute, with a toast.
  int toggleAuditionMute(char key) { return audition_.toggleMute(key, true); }
  bool applying() const { return phase_ == Phase::Applying; }
  bool closed() const { return done_; }

  bool handle(const UIEvent& e,
              const std::array<DrumGridRow, kDrumLanes>& rows,
              bool playing,
              Reader& reader,
              const AuditionHost* host = nullptr) {
    // Aa and Opt close the browser, like Esc. Preview, Applying and Summary
    // ignore them: a write in flight is stopped only by Esc.
    if (e.event_type == GROOVEPUTER_APPLICATION_EVENT) {
      if ((e.app_event_type == GROOVEPUTER_APP_EVENT_TOGGLE_SOURCE ||
           e.app_event_type == GROOVEPUTER_APP_EVENT_CYCLE_GRID) &&
          phase_ == Phase::Browse) {
        closeBrowse();
      }
      return true;
    }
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
        closeBrowse();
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
        if (host && host->gridBusy) {
          UI::showToast("WAIT FOR SYNC", 900);
          return true;
        }
        // A scan can finish while previewing. Equal counts can hide a different
        // destination or different cells. Confirm only the plan shown to the user.
        const auto slots = slots_;
        const auto lengths = lengths_;
        const auto changes = changes_;
        const auto locks = knownLockedSkipped_;
        if (!preparePreview(rows)) {
          phase_ = Phase::Browse;
          UI::showToast("UNAVAILABLE", 900);
          return true;
        }
        if (slots != slots_ || lengths != lengths_ || changes != changes_ ||
            locks != knownLockedSkipped_) {
          UI::showToast("PLAN UPDATED", 900);
          return true;
        }
        if (reader.editUnknown()) {
          UI::showToast("CHECK DEVICE FIRST", 1100);
          return true;
        }
        if (previewOnly(delCount_)) {
          UI::showToast("PROTECTED / USE EMPTY BAR", 1200);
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
      follow(sel_.changeGroup(-1));
      return true;
    }
    if (e.alt || e.ctrl || e.meta) return true;

    const int nav = UIInput::navCode(e);
    if (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN) {
      follow(sel_.step(nav == GROOVEPUTER_UP ? -1 : 1));
      return true;
    }
    if (e.key == 'g' || e.key == 'G') {
      follow(sel_.changeGroup(1));
      return true;
    }
    if (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT) {
      if (sel_.cycleVariant(nav == GROOVEPUTER_LEFT ? -1 : 1) && audition_.active()) restage();
      return true;
    }
    if (UIInput::isTab(e) || e.key == ' ') {
      if (audition_.active()) audition_.stop();
      else startAudition(host, reader);
      return true;
    }
    if ((e.key == 'm' || e.key == 'M') && audition_.active()) {
      audition_.setSolo(!audition_.soloRequested());
      return true;
    }
    if (RhythmAuditionSession::isMuteKey(e.key)) {
      if (audition_.active()) audition_.toggleMute(e.key, true);
      else UI::showToast("TAB HEAR, THEN 1-0 MUTE", 1000);
      return true;
    }
    if (enter) {
      if (!sel_.inGroup()) {
        UI::showToast("EMPTY GROUP", 900);
        return true;
      }
      // Enter ends hearing first; the write waits for the transport to stop.
      audition_.stop();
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
    (void)playing;
    if (phase_ == Phase::Browse) {
      refreshCandidate();
      refreshMiniature(rows);
    }
    if (audition_.active()) {
      // Hearing ends with the browser phase, the USB link or its context, or
      // when the engine drops the session (transport stopped elsewhere,
      // external clock). The session also clears its MIDI holds when it ends.
      if (phase_ != Phase::Browse || !reader.usbConnected() ||
          project != project_ || generation != generation_) {
        audition_.stop();
      } else if (audition_.tick(candidateValid_ ? &candidate_.drums : nullptr)) {
        UI::showToast("RHYTHM STOPPED", 900);
      }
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
        if (host_) host_->stepWritten(op.lane, op.step, op.op == 1, SeqtrakDrumPaste::Cell{});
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
        if (host_) host_->stepLocked(op.lane, op.step);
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
#endif
  }

  void draw(IGfx& gfx) const {
    const auto& b = Layout::CONTENT;
    const auto palette = UI::arrangementStyle();
    UI::publishShellFeelOverlay(false);
    gfx.fillRect(b.x, b.y, b.w, b.h, palette.background);

    char line[48]{};
    char range[16];
    if (firstBar_ == lastBar_) std::snprintf(range, sizeof(range), "BAR %c", '1' + firstBar_);
    else std::snprintf(range, sizeof(range), "BARS %c-%c", '1' + firstBar_, '1' + lastBar_);
    if (phase_ == Phase::Browse) {
      RhythmBrowserView::Miniature mini;
      mini.y = 14;
      if (sel_.inGroup() && candidateValid_ && candidateIndex_ == sel_.index &&
          candidateVariant_ == sel_.variant) {
        mini.rows = kDrumLanes;
        mini.hit = miniature_.data();
        for (int lane = 0; lane < kDrumLanes; ++lane)
          if (miniatureSkipped_[lane]) mini.skippedRows |= uint16_t(1u << lane);
      }
      RhythmBrowserView::Options options;
      options.highlightSelection = true;
      options.title = "SEQTRAK IMPORT";
      options.infoX = 150;
      options.state = audition_.stateLine();
      std::snprintf(line, sizeof(line), "SQ %s  -/= REPEAT  MINI:B%c", range, '1' + firstBar_);
      options.destination = line;
      options.action = "ENTER PREVIEW SQ";
      RhythmBrowserView::draw(gfx, Rect{b.x, b.y, b.w, b.h}, sel_,
                              {palette.background, palette.text, palette.text, palette.secondary,
                               palette.rule, palette.rule, palette.cursor, palette.drums, palette.divider},
                              options, mini);
      const char* left = audition_.active() ? "TAB STOP" : "TAB HEAR";
      const char* right = audition_.active() ? "1-0 MUTE  M SOLO" : "ESC BACK";
      UI::publishShellInfo(left, right);
      UI::drawStandardFooter(gfx, left, right);
      return;
    }

    const auto label = [&](int x, int y, const char* text, IGfxColor color) {
      gfx.setTextColor(color);
      gfx.drawText(b.x + x, b.y + y, text);
    };
    const auto header = [&](const char* title, const char* detail) {
      label(4, 1, title, palette.cursor);
      label(b.w - 4 - gfx.textWidth(detail), 1, detail, palette.secondary);
      gfx.fillRect(b.x + 4, b.y + 11, b.w - 8, 1, palette.rule);
    };
    static constexpr const char* tracks[] = {"KICK", "SNARE", "CLAP", "HAT1", "HAT2", "PERC1", "PERC2"};
    if (phase_ == Phase::Preview) {
      RhythmBrowser::Descriptor d{};
      sel_.descriptor(d);
      std::snprintf(line, sizeof line, "SQ %u  %s", unsigned(project_) + 1, range);
      header("PREVIEW", line);
      std::snprintf(line, sizeof line, "%.26s", d.name ? d.name : "RHYTHM");
      label(4, 15, line, palette.text);
      label(b.w - 52, 15, "MAP 8->7", palette.secondary);
      std::snprintf(line, sizeof line, "ADD %u   REMOVE %u   LOCKED %u",
                    unsigned(addCount_), unsigned(delCount_), unsigned(knownLockedSkipped_));
      label(4, 26, line, palette.ink);
      for (unsigned lane = 0; lane < kDrumLanes; ++lane) {
        unsigned count = 0;
        for (int bar = firstBar_; bar <= lastBar_; ++bar)
          count += __builtin_popcount(changes_[bar][lane]);
        const int x = 4 + lane * 33;
        label(x, 37, tracks[lane], count ? palette.text : palette.secondary);
        if (!lengths_[lane]) {
          label(x, 46, "SKIP", palette.secondary);
          continue;
        }
        std::snprintf(line, sizeof line, "P%u", unsigned(slots_[lane]) + 1);
        label(x, 46, line, palette.secondary);
        std::snprintf(line, sizeof line, "%u", count);
        label(x, 55, line, count ? palette.cursor : palette.rule);
      }
      std::snprintf(line, sizeof line, "PERC1 MERGE %u  SKIP %u  NON-16 %u",
                    unsigned(mergeConflicts_), unsigned(skippedLanes_), unsigned(lengthMismatches_));
      if (mergeConflicts_ || skippedLanes_ || lengthMismatches_)
        label(4, 65, line, palette.secondary);
      label(4, 74, "OMIT:TIM/FX/PRB/VEL   SKIP NEW LOCKS", palette.secondary);
      label(4, 83, "LOCAL SCENE UNTOUCHED", palette.secondary);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      const char* action = previewOnly(delCount_) ? "READ ONLY" : opTotal_ ? "ENT WRITE" : "ENT SUMMARY";
#else
      const char* action = "READ ONLY";
#endif
      UI::publishShellInfo(action, "ESC BACK");
      UI::drawStandardFooter(gfx, action, "ESC BACK");
      return;
    }

    if (phase_ == Phase::Applying) {
      header(stopRequested_ ? "STOPPING / CHECKING" : "WRITE + VERIFY", range);
      if (waitVerify_) {
        std::snprintf(line, sizeof line, "%s  %s  STEP %u", pending_.op == 1 ? "ADD" : "REMOVE",
                      tracks[pending_.lane], unsigned(pending_.step) + 1);
        label(4, 20, line, palette.text);
      } else {
        label(4, 20, "PREPARING", palette.secondary);
      }
      std::snprintf(line, sizeof line, "%u/%u", unsigned(opCursor_), unsigned(opTotal_));
      label(b.w - 4 - gfx.textWidth(line), 20, line, palette.ink);
      // A queued write is still unconfirmed. Advance only on a verified edit or lock.
      const int width = b.w - 8;
      gfx.fillRect(b.x + 4, b.y + 34, width, 2, palette.rule);
      const int done = opTotal_ ? width * opCursor_ / opTotal_ : 0;
      if (done) gfx.fillRect(b.x + 4, b.y + 34, done, 2, palette.cursor);
      std::snprintf(line, sizeof line, "WRITTEN %u    LOCKED %u", unsigned(okCount_), unsigned(lockedSkipped()));
      label(4, 46, line, palette.text);
      label(4, 75, "DO NOT DISCONNECT USB", palette.warning);
      const char* action = stopRequested_ ? "WAIT" : "ESC STOP";
      UI::publishShellInfo("SEQTRAK", action);
      UI::drawStandardFooter(gfx, "SEQTRAK", action);
      return;
    }

    const bool nothingWritten = !faultReason_ && opTotal_ > 0 && okCount_ == 0 &&
                                probeLockedSkipped_ == opTotal_;
    header(faultReason_ ? "IMPORT STOPPED" : nothingWritten ? "NOTHING WRITTEN" :
           "IMPORT COMPLETE", range);
    if (!faultReason_ && !lockedSkipped() && !skippedLanes_ && !unkCount_ && !leftCount()) {
      RhythmBrowser::Descriptor d{};
      sel_.descriptor(d);
      std::snprintf(line, sizeof line, "%.36s", d.name ? d.name : "RHYTHM");
      label(4, 20, line, palette.text);
      std::snprintf(line, sizeof line, "SQ %u   WRITTEN %u", unsigned(project_) + 1, unsigned(okCount_));
      label(4, 36, line, palette.ink);
      if (okCount_) {
        std::snprintf(line, sizeof line, "ADDED %u   REMOVED %u", unsigned(addCount_), unsigned(delCount_));
        label(4, 49, line, palette.secondary);
      }
    } else {
      std::snprintf(line, sizeof line, "WRITTEN %u    LOCKED %u", unsigned(okCount_), unsigned(lockedSkipped()));
      label(4, 20, line, palette.ink);
      std::snprintf(line, sizeof line, "UNVERIFIED %u  LEFT %u", unsigned(unkCount_), unsigned(leftCount()));
      label(4, 34, line, unkCount_ ? palette.warning : palette.text);
      std::snprintf(line, sizeof line, "NEW LOCKS %u   SKIPPED TRACKS %u",
                    unsigned(probeLockedSkipped_), unsigned(skippedLanes_));
      label(4, 48, line, palette.secondary);
    }
    gfx.fillRect(b.x + 4, b.y + 63, b.w - 8, 1, palette.rule);
    const char* reason = faultReason_ ? faultReason_ : !opTotal_ ? "NO CHANGES TO WRITE" :
                         nothingWritten ? "ALL CHANGES LOCKED" : "WRITE VERIFIED";
    label(4, 73, reason, faultReason_ ? palette.warning : palette.text);
    UI::publishShellInfo("ENT / ESC", "BACK TO DRUMS");
    UI::drawStandardFooter(gfx, "ENT / ESC", "BACK TO DRUMS");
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

  // The selection moved: heard rhythm follows it; an empty group stops hearing.
  void follow(RhythmBrowser::Selection::Move move) {
    if (!audition_.active()) return;
    if (move == RhythmBrowser::Selection::Move::Empty) audition_.stop();
    else restage();
  }

  void restage() {
    refreshCandidate();
    if (!candidateValid_) {
      UI::showToast("RHYTHM UNAVAILABLE", 1000);
      audition_.stop();
      return;
    }
    (void)audition_.stage(candidate_.drums);
  }

  // Hear the selected rhythm on the device's drum tracks, solo, and never the
  // pattern stored in it: no SysEx, and no Start/Stop/Clock leave GroovePuter.
  void startAudition(const AuditionHost* host, Reader& reader) {
    if (!host || !host->engine) return;
    if (!sel_.inGroup()) {
      UI::showToast("EMPTY GROUP", 900);
      return;
    }
    if (!reader.usbConnected()) {
      UI::showToast("NO USB", 900);
      return;
    }
    refreshCandidate();
    if (!candidateValid_) {
      UI::showToast("RHYTHM UNAVAILABLE", 1000);
      return;
    }
    switch (audition_.begin(*host->engine, host->guard, true, &candidate_.drums, true)) {
      case RhythmAuditionSession::Begin::Started:
        break;
      case RhythmAuditionSession::Begin::ExternalClock:
        UI::showToast("START EXTERNAL CLOCK", 1000);
        break;
      case RhythmAuditionSession::Begin::Playing:
        UI::showToast("STOP FIRST", 900);
        break;
      case RhythmAuditionSession::Begin::NoMidiOut:
        UI::showToast("DRUMS OUT: MIDI OFF", 1100);
        break;
      default:
        UI::showToast("RHYTHM BUSY", 1000);
        break;
    }
  }

  void closeBrowse() {
    audition_.stop();
    done_ = true;
  }

  // The same candidate the local browser hears and applies (fixed seed).
  void refreshCandidate() {
    if (candidateCached_ && candidateIndex_ == sel_.index && candidateVariant_ == sel_.variant) return;
    candidateCached_ = true;
    candidateIndex_ = sel_.index;
    candidateVariant_ = sel_.variant;
    candidateValid_ = sel_.materialize(1u, workspace_, candidate_);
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
    slots_ = {};
    lengths_ = {};
    scan_ = firstBar_ * kDrumLanes * 16;
    for (uint8_t lane = 0; lane < kDrumLanes; ++lane) {
      const auto& row = rows[lane];
      if (row.state != DrumRowState::Ready || row.dirty ||
          row.steps <= firstBar_ * 16) {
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
  RhythmBrowser::Selection sel_;
  RhythmAuditionSession audition_;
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
  SeqtrakDrumPaste::DrumBarHost* host_{nullptr};
  const char* faultReason_{nullptr};
};

}  // namespace seqtrak
#endif

#endif  // GROOVEPUTER_UI_SEQTRAK_DRUM_IMPORT_H
