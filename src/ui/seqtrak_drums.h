#pragma once
#include "src/platform/gp_breadcrumb.h"
#include "src/midi/seqtrak/config.h"

#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
#include "arrangement_style.h"
#include "components/drum_grid_view.h"
#include "components/editor_header.h"
#include "editor_pattern_routes.h"
#include "components/timing_window.h"
#include "screen_geometry.h"
#include "seqtrak_drum_import.h"
#include "src/ui/seqtrak_drum_paste.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/midi/seqtrak/quick_midi.h"
#include "src/midi/seqtrak/reader.h"
#include "ui_common.h"
#include "ui_input.h"
#include "ui_widgets.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

namespace seqtrak {

// Seven-lane SEQTRAK drum grid backed by verified USB SysEx reads & writes.
// Cached per-lane state is allocated lazily so closed UI costs zero extra BSS.
class DrumPatterns : public SeqtrakDrumPaste::DrumBarHost {
 public:
  bool open() const { return open_ && grid_ != nullptr; }

  // ---- SeqtrakDrumPaste::DrumBarHost: the paste and the browser write through these,
  // so the packed cells and the row bits move together.
  void fill(std::array<SeqtrakDrumPaste::LaneView, kDrumLanes>& views,
            SeqtrakDrumPaste::Context& ctx) override {
    ctx = SeqtrakDrumPaste::Context{};
    for (uint8_t lane = 0; lane < kDrumLanes; ++lane) views[lane] = SeqtrakDrumPaste::LaneView{};
    if (!grid_) return;
    ctx.generation = generation_;
    ctx.project = project_;
    for (uint8_t lane = 0; lane < kDrumLanes; ++lane) {
      const DrumGridRow& row = grid_->rows[lane];
      SeqtrakDrumPaste::LaneView& v = views[lane];
      v.cells = grid_->cells[lane].get();
      v.steps = row.steps;
      v.usable = row.state == DrumRowState::Ready && !row.dirty && v.cells != nullptr &&
                 row.steps > 0;
      const bool inClip = (grid_->barClip.laneMask & (1u << lane)) != 0;
      v.clip = inClip ? grid_->barClip.lane(lane) : nullptr;
      v.clipSteps = inClip ? grid_->barClip.steps[lane] : uint8_t{0};
      ctx.slot[lane] = row.slot;
      ctx.steps[lane] = row.steps;
      ctx.usable[lane] = v.usable;
    }
  }
  void stepWritten(uint8_t lane, uint8_t step, bool hit,
                   const SeqtrakDrumPaste::Cell& cell) override {
    if (!grid_ || lane >= kDrumLanes) return;
    DrumGridRow& row = grid_->rows[lane];
    if (SeqtrakDrumPaste::Cell* cells = grid_->cells[lane].get(); cells && step < row.steps) {
      SeqtrakDrumPaste::Cell c = cell;
      c.flags = hit ? static_cast<uint8_t>(SeqtrakDrumPaste::kFlagHit |
                                           (cell.flags & SeqtrakDrumPaste::kFlagUnrepresentable))
                    : uint8_t{0};
      cells[step] = c;
    }
    row.setHit(step, hit);
    row.setCustom(step, hit && (!SeqtrakDrumPaste::representable(cell) ||
                                !SeqtrakDrumPaste::isDefaultCell(cell)));
  }
  void stepLocked(uint8_t lane, uint8_t step) override {
    if (!grid_ || lane >= kDrumLanes) return;
    DrumGridRow& row = grid_->rows[lane];
    if (SeqtrakDrumPaste::Cell* cells = grid_->cells[lane].get(); cells && step < row.steps) {
      cells[step].flags |= SeqtrakDrumPaste::kFlagUnrepresentable;
    }
    row.setCustom(step, true);
  }
  void laneDirty(uint8_t lane) override {
    if (!grid_ || lane >= kDrumLanes) return;
    grid_->rows[lane].dirty = true;
    grid_->pendingDirtyMask |= static_cast<uint8_t>(1u << lane);
    grid_->dirtySinceMs = nowMs_;
    grid_->changed = true;
  }
  bool canSwitchView() const {
    return !editing_ && !confirmLocked_ && !paste_ &&
           !(grid_ && (grid_->checkingBar || grid_->showBarResult)) &&
           (!import_ || import_->browsing()) && !timingOpen_;
  }
  static bool offered() {
    return GroovePuterMidi::midiDeviceProfileRuntime().profile() ==
           GroovePuterMidi::MidiDeviceProfile::SeqtrakNative;
  }

  void enter(bool playing) {
    if (!offered()) {
      UI::showToast("SELECT SEQTRAK PROFILE", 1300);
      return;
    }
    if (playing) {
      UI::showToast("STOP FIRST", 900);
      return;
    }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (deviceReader().editUnknown()) {
      if (!deviceReader().unknownIsDrum()) {
        UI::showToast("CHECK SEQTRAK MELODY", 1400);
        return;
      }
      UI::showToast("CHECK SEQTRAK DRUMS", 1400);
    }
#endif
    if (!grid_) {
      GP_MARK(SeqtrakAlloc, 7);
      grid_.reset(new (std::nothrow) GridState{});
      if (!grid_) {
        UI::showToast("DRUMS: NO MEMORY", 1200);
        return;
      }
    }
    open_ = true;
    playing_ = false;
    editing_ = false;
    confirmLocked_ = false;
    closeImport();
    lane_ = 0;
    grid_->pendingStep = -1;
    grid_->sharedMask = 0;
    {
      const auto routes = GroovePuterUi::editorPatternRoutes();
      uint8_t seen = 0;
      for (int track = 2; track < 10; ++track) {
        const int ch = routes.channel[track];
        if (ch < 0 || ch >= int(kDrumLanes)) continue;
        const uint8_t bit = static_cast<uint8_t>(1u << ch);
        grid_->sharedMask |= seen & bit;
        seen |= bit;
      }
    }
    grid_->wasPlaying = false;
    grid_->sawConnected = deviceReader().usbConnected();
    grid_->lastUsbGen = deviceReader().usbGeneration();
    grid_->disconnected = false;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (deviceReader().wireLocked()) {
      UI::showToast("USB LOCKED: REPLUG", 1400);
      step_ = 0;
      return;
    }
    if (interrupted_) return;  // R starts a new comparison, never a blind retry.
    if (deviceReader().editUnknown() && deviceReader().unknownIsDrum()) {
      lane_ = deviceReader().unknownPart() < kDrumLanes ? deviceReader().unknownPart() : 0;
      step_ = 0;
      beginSingleLaneScan(lane_);
      tick(false, millis());
      return;
    }
#endif
    step_ = 0;
    beginScan();
    tick(false, millis());
  }

  void selectLane(uint8_t lane) {
    if (lane >= kDrumLanes || !grid_) return;
    grid_->pendingStep = -1;
    if (lane != lane_) {
      grid_->positions[lane_] = static_cast<uint8_t>(step_);
      grid_->positionMask |= static_cast<uint8_t>(1u << lane_);
      lane_ = lane;
      if (grid_->positionMask & (1u << lane_)) step_ = grid_->positions[lane_];
    }
    confirmLocked_ = false;
    if (grid_->rows[lane_].steps) {
      step_ = std::min<int>(step_, grid_->rows[lane_].steps - 1);
    }
  }

  void enterLane(bool playing, uint8_t lane, int step = -1) {
    enter(playing);
    if (!open() || playing || lane >= kDrumLanes) return;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (deviceReader().editUnknown() || deviceReader().wireLocked()) return;
#endif
    selectLane(lane);
    grid_->pendingStep = step;
  }

  // The rhythm browser is showing its choices: Space and Tab are its keys.
  bool browsing() const { return open() && import_ && import_->browsing(); }
  bool auditioning() const { return open() && import_ && import_->auditioning(); }
  // Fn+1..0: the audition mute while hearing, -1 when nothing is heard.
  int toggleAuditionMute(char key) {
    return open() && import_ ? import_->toggleAuditionMute(key) : -1;
  }
  // Stop hearing a rhythm (view change). The transport it started stops with it.
  void endAudition() {
    if (import_) import_->endAudition();
  }

  void close() {
    if (pasteBusy() && offered()) return;  // a profile switch must still release the reader
    closePaste();
    timingOpen_ = false;
    if (!open_ && !grid_ && !import_) return;
    open_ = false;
    playing_ = false;
    scanning_ = false;
    editing_ = false;
    confirmLocked_ = false;
    closeImport();
    grid_.reset();
    quickMidi().cancelPending();
    deviceReader().setStatusWatch(false);
    (void)deviceReader().takeDeviceStopped();
    deviceReader().close();
  }

  // Pause lane reads during SEQTRAK playback. Poll the status until the queued
  // lanes can be read again. Writes, pastes, windows and local playback never poll.
  void serviceDeviceStop(bool playing) {
    if (!grid_) return;
    auto& reader = deviceReader();
    const bool busy = playing || editing_ || (scanning_ && !grid_->scanPausedForPlay) ||
                      paste_ != nullptr || timingOpen_ ||
                      import_ != nullptr || confirmLocked_;
    reader.setStatusWatch(!busy && reader.status() == SessionState::Stale && reader.devicePlaying());
    if (!busy && !reader.editUnknown() && !reader.wireLocked() && reader.takeDeviceStopped()) {
      if (grid_->scanPausedForPlay) grid_->scanPausedForPlay = false;
      else beginSingleLaneScan(lane_);
    }
  }

  void tick(bool playing, uint32_t now, uint32_t playElapsedTicks = 0) {
    if (!open()) return;
    if (!offered()) {
      close();
      return;
    }
    serviceDeviceStop(playing);
    grid_->playElapsedTicks = playing ? playElapsedTicks : 0u;
    auto& reader = deviceReader();
    const bool usbUp = reader.usbConnected();
    const uint32_t usbGen = reader.usbGeneration();
    const bool reconnect = (grid_->disconnected && usbUp) ||
        (usbGen != 0 && grid_->lastUsbGen != 0 && usbGen != grid_->lastUsbGen);
    if (usbUp) {
      grid_->sawConnected = true;
      grid_->disconnected = false;
    } else if (grid_->sawConnected) {
      grid_->disconnected = true;
    }
    if (reconnect || grid_->disconnected) grid_->pendingStep = -1;
    if (usbGen != 0) grid_->lastUsbGen = usbGen;

    // Playback the browser started to hear a rhythm touches nothing on the
    // device: the grid stays valid and is not scanned again when it stops.
    const bool gridPlaying = playing && !(import_ && import_->auditioning());
    const bool stoppedNow = grid_->wasPlaying && !gridPlaying;
    grid_->wasPlaying = gridPlaying;
    playing_ = playing;

    const uint8_t dirty = reader.takeDrumDirtyMask();
    if (grid_->showBarResult && (dirty || reconnect || !usbUp || playing)) {
      grid_->showBarResult = false;  // the old count no longer describes this device
    }
    if (grid_->checkingBar && (reconnect || !usbUp || playing)) {
      grid_->checkingBar = false;
      abortRemainingScan(SessionState::TransportError);
      reader.close();
    }
    if (dirty & (1u << lane_)) grid_->pendingStep = -1;
    if (dirty != 0) {
      grid_->changed = true;
      for (unsigned i = 0; i < kDrumLanes; ++i) {
        if (dirty & (1u << i)) {
          grid_->rows[i].dirty = true;
          grid_->pendingDirtyMask |= static_cast<uint8_t>(1u << i);
          grid_->laneRetries[i] = 0;
        }
      }
      grid_->dirtySinceMs = now;
    }
    nowMs_ = now;
    dropDirtyCells();
    const bool refresh = reader.status() == SessionState::Ready && reader.takeRefresh();
    if (refresh) {
      grid_->changed = true;
      grid_->showBarResult = false;
    }

#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (editing_) {
      if (reader.editFinished()) {
        editing_ = false;
        const uint8_t code = reader.editOutcomeCode();
        DrumGridRow& targetRow = grid_->rows[editLane_];
        if (editOp_ == 3) {
          finishTiming(code, reader);
        } else if (code == 1) {
          stepWritten(editLane_, editStep_, editOp_ == 1, SeqtrakDrumPaste::Cell{});
          UI::showToast(editOp_ == 1 ? "ADDED" : "DELETED", 600);
        } else if (code == 4) {
          stepLocked(editLane_, editStep_);
          lane_ = editLane_;
          step_ = editStep_;
          if (editOp_ == 2) {
            grid_->lockedHit = reader.drumEditReadback();
            confirmLocked_ = true;
            UI::showToast("CUSTOM/LOCKED: ENT DEL", 1200);
          } else {
            confirmLocked_ = false;
            UI::showToast("STEP LOCKED", 1200);
          }
        } else if (code == 3) {
          confirmLocked_ = false;
          UI::showToast("CHECK DEVICE / R", 1200);
        } else if (reader.drumLockReadFailed() && !reader.wireLocked()) {
          // Nothing was sent and the device state is unchanged: keep the row clean.
          confirmLocked_ = false;
          UI::showToast("LOCK READ FAILED", 1200);
        } else {
          targetRow.dirty = true;
          grid_->pendingDirtyMask |= static_cast<uint8_t>(1u << editLane_);
          grid_->dirtySinceMs = now;
          grid_->changed = true;
          UI::showToast(reader.wireLocked() ? "USB LOCKED: REPLUG" : "REFRESH LANE", 900);
        }
      }
    }
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    // Enter may override a lock only for the hit that produced the prompt.
    // Check after consuming an edit result, even if the link changed this tick.
    if (confirmLocked_ && (playing || !usbUp || reconnect || grid_->rows[lane_].dirty ||
                           reader.wireLocked() || reader.editUnknown())) {
      confirmLocked_ = false;
    }
    if (paste_ && paste_->busy()) {
      if (playing) paste_->requestStop();  // STOP FIRST: stop after the current verified step
      paste_->tick(reader, *this);
    }
#endif
    // Not inside DEVICE_EDIT: browsing and hearing need it in every build.
    if (import_) {
      import_->tick(playing_, project_, generation_, grid_->rows, reader);
    }

    if (playing) {
      if (scanning_ || grid_->awaiting) {
        scanning_ = false;
        grid_->awaiting = false;
        grid_->retryWait = false;
        grid_->scanPausedForPlay = false;
        grid_->scanMask = 0;
        reader.close();
      }
      return;
    }

    if (editing_ || (import_ && import_->applying()) || pasteBusy()) return;
    if (interrupted_ && !grid_->checkingBar) return;
    if (reconnect && !reader.editUnknown() && !reader.wireLocked()) {
      beginScan();
    } else if (stoppedNow && !reader.editUnknown() && !reader.wireLocked()) {
      for (unsigned i = 0; i < kDrumLanes; ++i) {
        grid_->laneRetries[i] = 0;
      }
      grid_->pendingDirtyMask |= 0x7fu;
      grid_->dirtySinceMs = now;
    }

    if (grid_->sawConnected && !usbUp && (scanning_ || grid_->awaiting)) {
      if (grid_->awaiting && grid_->currentScanLane < kDrumLanes) {
        grid_->scanMask |= static_cast<uint8_t>(1u << grid_->currentScanLane);
        grid_->rows[grid_->currentScanLane].lastErrorAddr = reader.lastRequest();
      }
      abortRemainingScan(SessionState::TransportError);
      reader.close();
      return;
    }
    if (grid_->scanPausedForPlay) return;

    const auto state = reader.status();
    if (!scanning_) {
      if (grid_->pendingDirtyMask != 0 &&
          static_cast<uint32_t>(now - grid_->dirtySinceMs) >= kDirtyCoalesceMs &&
          !reader.editUnknown() && !reader.wireLocked() &&
          (!grid_->sawConnected || usbUp)) {
        grid_->scanMask |= grid_->pendingDirtyMask;
        grid_->pendingDirtyMask = 0;
        grid_->currentScanLane = kDrumLanes;
        grid_->awaiting = false;
        grid_->retryWait = false;
        scanning_ = true;
      } else {
        if (state != SessionState::Ready && state != SessionState::Idle &&
            !reader.editUnknown()) {
          grid_->changed = true;
        }
        return;
      }
    } else if (grid_->pendingDirtyMask != 0 &&
               static_cast<uint32_t>(now - grid_->dirtySinceMs) >= kDirtyCoalesceMs &&
               !reader.editUnknown() && !reader.wireLocked()) {
      grid_->scanMask |= grid_->pendingDirtyMask;
      grid_->pendingDirtyMask = 0;
    }

    if (grid_->awaiting) {
      const uint8_t scanLane = grid_->currentScanLane;
      const Snapshot* snapshot = reader.drumView();
      if (scanLane < kDrumLanes && snapshot && snapshot->revision != previousRevision_ &&
          snapshot->globalPart == scanLane) {
        if (grid_->contextKnown && (snapshot->project != project_ ||
                                    snapshot->usbGeneration != generation_)) {
          grid_->pendingStep = -1;
          beginScan();
          grid_->changed = true;
          return;
        }
        grid_->contextKnown = true;
        project_ = snapshot->project;
        generation_ = snapshot->usbGeneration;
        if (generation_ != 0) grid_->lastUsbGen = generation_;
        DrumGridRow& row = grid_->rows[scanLane];
        row.hits = {};
        row.custom = {};
        row.steps = snapshot->steps;
        row.slot = snapshot->slot;
        // A hit notification can arrive after this snapshot was published
        // but before the grid consumes it. That lane still needs a new read.
        row.dirty = grid_->checkingBar && (refresh || (grid_->pendingDirtyMask & (1u << scanLane)));
        row.lastErrorAddr = {};
        row.lastError = SessionState::Idle;
        row.stalePlaying = false;
        row.state = DrumRowState::Ready;
        row.hasValid = true;
        if (scanLane == lane_) confirmLocked_ = false;
        if (scanLane == lane_ && row.steps) {
          if (grid_->pendingStep >= 0) {
            step_ = grid_->pendingStep;
            grid_->pendingStep = -1;
            if (step_ >= row.steps) UI::showToast("END OF PART", 1200);
          }
          step_ = std::min<int>(step_, row.steps - 1);
        }
        // Packed cells: one block per lane, sized to the lane (a rescan replaces it).
        // A failed allocation leaves the lane without cells: copy and paste say NO MEMORY.
        grid_->cells[scanLane].reset(
            row.steps ? new (std::nothrow) SeqtrakDrumPaste::Cell[row.steps] : nullptr);
        for (unsigned step = 0; step < snapshot->steps && step < 128; ++step) {
          const bool hit = snapshot->hit(step);
          if (SeqtrakDrumPaste::Cell* cells = grid_->cells[scanLane].get(); cells) {
            cells[step] = SeqtrakDrumPaste::cellFromScan(snapshot->raw[step], hit);
          }
          if (hit) {
            row.setHit(int(step), true);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
            if (!DrumStepEdit::isDefaultStandardHit(snapshot->raw[step])) {
              row.setCustom(int(step), true);
            }
#endif
          }
        }
        grid_->scanMask &= static_cast<uint8_t>(~(1u << scanLane));
        if (grid_->checkingBar && snapshot->usbGeneration == usbGen &&
            grid_->cells[scanLane] && !row.dirty) {
          grid_->freshBarLanes |= static_cast<uint8_t>(1u << scanLane);
        }
        grid_->laneRetries[scanLane] = 0;
        grid_->awaiting = false;
        recomputeChanged();
      } else if (state == SessionState::Reading) {
        return;
      } else {
        grid_->awaiting = false;
        if (scanLane < kDrumLanes) {
          DrumGridRow& row = grid_->rows[scanLane];
          const SessionState err = (state == SessionState::Idle)
              ? SessionState::Stale : state;
          // A new slot or project can complete a retry successfully. Do not
          // carry the previous slot's requested position into that snapshot.
          if (err == SessionState::Stale) grid_->pendingStep = -1;
          // An unresolved write permits only its own lane. Never let a
          // different project or pattern contribute to the rest of the bar.
          if (grid_->checkingBar && reader.editUnknown()) {
            abortRemainingScan(err);
            return;
          }
          row.lastError = err;
          row.stalePlaying = err == SessionState::Stale && reader.devicePlaying();
          row.lastErrorAddr = reader.lastRequest();
          if (row.stalePlaying && !reader.editUnknown() && !reader.wireLocked()) {
            // PLAY describes the whole device. Keep the scan mask and wait for
            // the status probe instead of spending every lane's retry budget.
            row.state = DrumRowState::Failed;
            row.dirty = true;
            grid_->changed = true;
            grid_->scanPausedForPlay = true;
            return;
          }
          const bool transient = err == SessionState::Timeout ||
              err == SessionState::Stale || err == SessionState::TransportError;
          if (transient && !reader.editUnknown() && !reader.wireLocked() &&
              (!grid_->sawConnected || usbUp) &&
              grid_->laneRetries[scanLane] < kMaxReadRetries) {
            ++grid_->laneRetries[scanLane];
            grid_->retryWait = true;
            grid_->nextScanAttemptMs = now + kReadRetryBackoffMs;
            row.dirty = true;
            grid_->changed = true;
          } else {
            grid_->scanMask &= static_cast<uint8_t>(~(1u << scanLane));
            row.state = (err == SessionState::Unsupported)
                ? DrumRowState::Unsupported
                : DrumRowState::Failed;
            row.dirty = true;
            grid_->changed = true;
            if (reader.wireLocked() || (grid_->sawConnected && !usbUp)) {
              abortRemainingScan(err);
            }
          }
        }
      }
    }

    if (grid_->scanMask == 0) {
      scanning_ = false;
      if (grid_->checkingBar) {
        grid_->checkingBar = false;
        grid_->barResult = interrupted_->readback(*this, grid_->freshBarLanes, usbGen);
        grid_->showBarResult = true;
      }
      recomputeChanged();
      return;
    }
    if (grid_->retryWait) {
      if (static_cast<int32_t>(now - grid_->nextScanAttemptMs) < 0) return;
      grid_->retryWait = false;
    }
    if (state == SessionState::Reading) return;
    const int nextLane = nextScanLaneFromMask();
    if (nextLane < 0) {
      scanning_ = false;
      return;
    }
    if (reader.wireLocked() || (grid_->sawConnected && !usbUp)) {
      abortRemainingScan(SessionState::TransportError);
      return;
    }
    const Snapshot* previous = reader.drumView();
    previousRevision_ = previous ? previous->revision : 0;
    if (reader.requestDrum(uint8_t(nextLane))) {
      grid_->currentScanLane = uint8_t(nextLane);
      grid_->awaiting = true;
    } else if (reader.editUnknown() || reader.wireLocked()) {
      DrumGridRow& row = grid_->rows[nextLane];
      row.state = DrumRowState::Failed;
      row.lastError = reader.wireLocked() ? SessionState::TransportError : SessionState::Stale;
      row.stalePlaying = row.lastError == SessionState::Stale && reader.devicePlaying();
      row.dirty = true;
      grid_->scanMask &= static_cast<uint8_t>(~(1u << nextLane));
      grid_->changed = true;
      if (grid_->scanMask == 0) scanning_ = false;
    }
  }

  bool handle(const UIEvent& e, const AuditionHost* host = nullptr) {
    if (!open()) return true;
    // Aa and Opt open and close the rhythm browser like Alt+R.
    const bool toggle = e.event_type == GROOVEPUTER_APPLICATION_EVENT &&
        (e.app_event_type == GROOVEPUTER_APP_EVENT_TOGGLE_SOURCE ||
         e.app_event_type == GROOVEPUTER_APP_EVENT_CYCLE_GRID);
    if (e.event_type != GROOVEPUTER_KEY_DOWN && !toggle) return true;
    auto& reader = deviceReader();

    if (interrupted_ && handleBarCheck(e, reader, toggle)) return true;
    if (paste_) {
      handlePaste(e);
      return true;
    }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (timingOpen_) {
      handleTiming(e);
      return true;
    }
#endif
    if (import_) {
      AuditionHost busy{};
      if (host) {
        busy = *host;
        busy.gridBusy = scanning_ || editing_ || grid_->awaiting || grid_->retryWait ||
                        grid_->pendingDirtyMask != 0 || grid_->scanMask != 0;
      }
      import_->handle(e, grid_->rows, playing_, reader, host ? &busy : nullptr);
      if (import_->closed()) closeImport();
      return true;
    }
    if (toggle) {
      openImport(reader);
      return true;
    }

    const bool esc = e.key == 27 || e.key == 96 || e.scancode == GROOVEPUTER_ESCAPE ||
                     UIInput::seqtrakShortcut(e);
#ifndef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (esc || e.key == 8 || e.key == 127) {
      close();
      return true;
    }
#else
    if (esc) {
      if (confirmLocked_) {
        confirmLocked_ = false;
        return true;
      }
      close();
      return true;
    }
#endif

#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (e.alt && !e.ctrl && !e.meta &&
        (e.key == 'e' || e.key == 'E' || e.scancode == GROOVEPUTER_E)) {
      if (!e.repeat) openTiming();
      return true;
    }
#endif
    if (e.alt && !e.ctrl && !e.meta &&
        (e.key == 'r' || e.key == 'R' || e.scancode == GROOVEPUTER_R)) {
      if (e.repeat) return true;
      openImport(reader);
      return true;
    }
    if (e.meta || e.alt) return true;

    const int nav = UIInput::navCode(e);
    if (nav || (e.key >= '1' && e.key <= '7') || e.key == 'r' || e.key == 'R')
      grid_->pendingStep = -1;
    const bool enter = e.key == '\n' || e.key == '\r';
    const bool backspace = e.key == 8 || e.key == 127;
    const bool copyBar = e.ctrl && !e.alt && !e.meta &&
        (e.key == 'c' || e.key == 'C' || e.key == 0x03 || e.scancode == GROOVEPUTER_C);
    const bool pasteBar = e.ctrl && !e.alt && !e.meta &&
        (e.key == 'v' || e.key == 'V' || e.key == 0x16 || e.scancode == GROOVEPUTER_V);
    if (copyBar || pasteBar) {
      if (e.repeat) return true;
      confirmLocked_ = false;
      if (editing_ || scanning_) {
        UI::showToast("WAIT FOR SYNC", 900);
        return true;
      }
      if (reader.wireLocked()) {
        UI::showToast("USB LOCKED: REPLUG", 1200);
        return true;
      }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      if (reader.editUnknown()) {
        UI::showToast("CHECK DEVICE / R", 1200);
        return true;
      }
#endif
      const int bar = std::clamp(step_ / 16, 0, 7);
      if (copyBar) {
        // The copy reads the packed cells: velocity, gate and timing come with the hit.
        SeqtrakDrumPaste::BarClip clip{};
        clip.cells.reset(new (std::nothrow) SeqtrakDrumPaste::Cell[kDrumLanes * 16]);
        if (!clip.cells) {
          UI::showToast("NO MEMORY", 1200);
          return true;
        }
        clip.sourceBar = static_cast<uint8_t>(bar);
        for (uint8_t lane = 0; lane < kDrumLanes; ++lane) {
          const auto& row = grid_->rows[lane];
          if (row.state != DrumRowState::Ready || row.dirty ||
              int(row.steps) <= bar * 16) {
            continue;
          }
          const SeqtrakDrumPaste::Cell* cells = grid_->cells[lane].get();
          if (!cells) {
            UI::showToast("NO MEMORY", 1200);
            return true;
          }
          const uint8_t valid = static_cast<uint8_t>(std::min<int>(16, int(row.steps) - bar * 16));
          clip.laneMask |= static_cast<uint8_t>(1u << lane);
          clip.steps[lane] = valid;
          for (uint8_t s = 0; s < valid; ++s) clip.cells[lane * 16 + s] = cells[bar * 16 + s];
        }
        if (clip.laneMask == 0) {
          UI::showToast("BAR NOT READY", 900);
          return true;
        }
        grid_->barClip = std::move(clip);
        char msg[24];
        std::snprintf(msg, sizeof(msg), "COPIED BAR %d", bar + 1);
        UI::showToast(msg, 800);
        return true;
      }
      // pasteBar
      if (grid_->barClip.laneMask == 0) {
        UI::showToast("NO COPIED BAR", 900);
        return true;
      }
      if (playing_) {
        UI::showToast("STOP FIRST", 900);
        return true;
      }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      for (uint8_t lane = 0; lane < kDrumLanes; ++lane) {
        if ((grid_->barClip.laneMask & (1u << lane)) &&
            grid_->rows[lane].state == DrumRowState::Ready && !grid_->rows[lane].dirty &&
            !grid_->cells[lane]) {
          UI::showToast("NO MEMORY", 1200);
          return true;
        }
      }
      paste_.reset(new (std::nothrow) SeqtrakDrumPaste::DrumBarPaste{});
      if (!paste_) {
        UI::showToast("NO MEMORY", 1200);
        return true;
      }
      pasteBar_ = static_cast<uint8_t>(bar);
      paste_->prepare(*this, static_cast<uint16_t>(bar * 16), pasteTiming_);
#else
      UI::showToast("PASTE NEEDS DEVICE EDIT", 1200);
#endif
      return true;
    }

    const bool ctrlArrowJump = !(e.key == 0x03 && e.scancode == GROOVEPUTER_NO_SCANCODE);
    if ((nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT) &&
        (!e.ctrl || ctrlArrowJump)) {
      confirmLocked_ = false;
      const int maxStep = grid_->rows[lane_].steps ? grid_->rows[lane_].steps - 1 : 127;
      step_ = std::clamp(step_ + (nav == GROOVEPUTER_LEFT ? -1 : 1) * (e.ctrl ? 16 : 1),
                         0, maxStep);
      return true;
    }
    if (e.ctrl && (e.key == 'r' || e.key == 'R' || e.key == 18 ||
                   e.scancode == GROOVEPUTER_R)) {
      confirmLocked_ = false;
      if (playing_) {
        UI::showToast("STOP FIRST", 900);
        return true;
      }
      if (reader.wireLocked()) {
        UI::showToast("USB LOCKED: REPLUG", 1200);
        return true;
      }
      if (grid_->sawConnected && !reader.usbConnected()) {
        grid_->rows[lane_].state = DrumRowState::Failed;
        grid_->rows[lane_].lastError = SessionState::TransportError;
        grid_->rows[lane_].dirty = true;
        grid_->changed = true;
        UI::showToast("USB OFFLINE", 900);
        return true;
      }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      if (reader.editUnknown()) {
        if (!reader.unknownIsDrum()) {
          UI::showToast("CHECK MELODY", 1200);
          return true;
        }
        if (lane_ != reader.unknownPart()) {
          UI::showToast("SELECT AFFECTED LANE", 1200);
          return true;
        }
      }
#endif
      if (!editing_) beginSingleLaneScan(lane_);
      return true;
    }
    if (!e.ctrl) {
      if (e.key >= '1' && e.key <= '7') {
        selectLane(uint8_t(e.key - '1'));
        return true;
      }
      if (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN) {
        selectLane(static_cast<uint8_t>(
            (lane_ + (nav == GROOVEPUTER_UP ? 6 : 1)) % kDrumLanes));
        return true;
      }
      if (e.key == 'r' || e.key == 'R') {
        confirmLocked_ = false;
        if (playing_) {
          UI::showToast("STOP FIRST", 900);
          return true;
        }
        if (reader.wireLocked()) {
          UI::showToast("USB LOCKED: REPLUG", 1200);
          return true;
        }
        if (grid_->sawConnected && !reader.usbConnected()) {
          grid_->rows[lane_].state = DrumRowState::Failed;
          grid_->rows[lane_].lastError = SessionState::TransportError;
          grid_->rows[lane_].dirty = true;
          grid_->changed = true;
          UI::showToast("USB OFFLINE", 900);
          return true;
        }
        if (!editing_) {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
          if (reader.editUnknown()) {
            if (!reader.unknownIsDrum()) {
              UI::showToast("CHECK MELODY", 1200);
              return true;
            }
            lane_ = reader.unknownPart() < kDrumLanes ? reader.unknownPart() : 0;
            beginSingleLaneScan(lane_);
          } else
#endif
          beginScan();
        }
        return true;
      }
      if (enter || backspace) {
        if (e.repeat || editing_ || scanning_) return true;
        if (playing_) {
          UI::showToast("STOP FIRST", 900);
          return true;
        }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        if (reader.editUnknown()) {
          UI::showToast("CHECK DEVICE / R", 1200);
          return true;
        }
        const DrumGridRow& row = grid_->rows[lane_];
        if (row.state != DrumRowState::Ready || row.dirty) {
          UI::showToast("REFRESH LANE", 900);
          return true;
        }
        if (row.steps == 0 || step_ >= int(row.steps)) {
          UI::showToast("OUT OF LENGTH", 900);
          return true;
        }
        if (confirmLocked_) {
          confirmLocked_ = false;
          if (enter) startStepEdit(DrumEditOp::Delete, true);
          return true;
        }
        if (row.hit(step_)) {
          startStepEdit(DrumEditOp::Delete, false);
        } else if (enter) {
          startStepEdit(DrumEditOp::Add, false);
        }
#else
        if (enter && !scanning_) beginSingleLaneScan(lane_);
#endif
        return true;
      }
    }
    return true;
  }

  void draw(IGfx& gfx) const {
    if (!open()) return;
    if (grid_->showBarResult) {
      drawBarResult(gfx);
      return;
    }
    if (paste_) {
      drawPaste(gfx);
      return;
    }
    // HIT TIMING is a window over the grid: the page is drawn first (the edited hit
    // already at its draft value), then the window on top.
    drawPage(gfx);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (timingOpen_) drawTiming(gfx);
#endif
  }
  void drawPage(IGfx& gfx) const {
    if (import_) {
      import_->draw(gfx);
      return;
    }
    static constexpr const char* kNames[] = {
        "KICK", "SNARE", "CLAP", "HAT1", "HAT2", "PERC1", "PERC2"};
    const auto& b = Layout::CONTENT;
    char line[48];
    UI::publishShellFeelOverlay(false);
    const auto palette = UI::arrangementStyle();
    gfx.fillRect(b.x, b.y, b.w, b.h, palette.background);

    const DrumGridRow& sel = grid_->rows[lane_];
    const bool scanPaused = grid_->scanPausedForPlay;
    const bool reading = scanning_ && !scanPaused;
    const bool stopNotice = deviceReader().devicePlaying() && !deviceReader().probeLost();
    const int totalPlaySteps = playing_ ? int(grid_->playElapsedTicks / 24u) : 0;
    const int selSteps = (sel.hasValid && sel.steps > 0) ? int(sel.steps) : 16;
    const int playStep = playing_ ? (totalPlaySteps % selSteps) : 0;
    const int first = pageFirstStep();

    char address[20];
    if (sel.hasValid && sel.steps) {
      std::snprintf(address, sizeof address, "SQ DR P%u", unsigned(sel.slot) + 1);
      std::snprintf(line, sizeof line, "BAR %d/%u%s",
                    first / 16 + 1, (unsigned(sel.steps) + 15) / 16,
                    (grid_->sharedMask & (1u << lane_)) ? " SHARED" : "");
    } else {
      std::snprintf(address, sizeof address, "SQ DR P?");
      std::snprintf(line, sizeof line, "BAR -/-");
    }

    const char* badge = "READ ONLY";
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (deviceReader().wireLocked()) badge = "USB LOCK";
    else if (deviceReader().editUnknown()) badge = "CHECK DEV";
    else if (confirmLocked_) badge = "CONFIRM?";
    else if (playing_) badge = "READ ONLY";
    else if (editing_) badge = "VERIFY";
    else if (reading) badge = "SCANNING";
    else if (grid_->sawConnected && !deviceReader().usbConnected()) badge = "OFFLINE";
    else if (scanPaused && stopNotice) badge = "READ ONLY";
    else if (scanPaused) badge = "R REFRESH";
    else if (interrupted_) badge = "R CHECK";
    else if (sel.state != DrumRowState::Ready || sel.dirty) badge = "R REFRESH";
    else badge = timingOpen_ ? "ALT+E TIME" : "ENT EDIT";
#endif
    EditorHeader::draw(gfx, {b.x, b.y, b.w, 8}, address, badge, UI::themePalette(), line);

    if (interrupted_) {
      const char* hint = reading ? "READING BAR" : "R CHECK BAR";
      UI::publishShellInfo(hint, "ESC BACK");
      UI::drawStandardFooter(gfx, hint, "ESC BACK");
    } else {
      UI::publishShellInfo(grid_->changed ? "CHANGED  R REFRESH" : "1-7 TRACK  ALT+R IMP",
                           "ESC BACK");
      UI::drawStandardFooter(gfx, "L/R STEP C+L/R BAR",
                             badge[0] == 'E' ? "ENT EDIT ALT+R IMP" : "R ALL CTRL+R ROW");
    }

    const char* labels[kDrumLanes]{};
    for (unsigned lane = 0; lane < kDrumLanes; ++lane) {
      const DrumGridRow& row = grid_->rows[lane];
      labels[lane] = row.state == DrumRowState::Unsupported ? "N/A" :
                     row.hasValid ? kNames[lane] :
                     row.state == DrumRowState::Failed ? "ERR" : "...";
    }

    DrumGridView::ViewConfig cfg{};
    cfg.style = DrumGridView::styleFromUi();
    cfg.boundsX = b.x + 2;
    cfg.boundsY = b.y + 10;
    cfg.boundsW = b.w - 4;
    cfg.boundsH = 72;
    cfg.labelWidth = 34;
    cfg.rowCount = int(kDrumLanes);
    cfg.firstStepNumber = first + 1;
    cfg.cursorCol = step_ % 16;
    cfg.cursorRow = int(lane_);
    cfg.gridFocused = !playing_;
    cfg.playheadCol = (playing_ && playStep >= first && playStep < first + 16)
        ? (playStep - first) : -1;
    cfg.labels = labels;
    cfg.keyedLabels = false;

    DrumGridView::LayoutMetrics metrics{};
    if (DrumGridView::computeMetrics(cfg.boundsX, cfg.boundsY, cfg.boundsW,
                                     cfg.boundsH, cfg.labelWidth, cfg.rowCount,
                                     metrics)) {
      DrumGridView::drawEditor(gfx, cfg, metrics, [&](int col, int rowIdx) {
        const DrumGridRow& r = grid_->rows[rowIdx];
        const int absStep = first + col;
        DrumGridView::CellState c{};
        if (!r.hasValid || absStep >= int(r.steps)) {
          c.outOfBounds = true;
          return c;
        }
        c.hit = r.hit(absStep);
        c.velocityKnown = false;
        // Corner mark for an off-centre hit (left early, right late), as on the local grid.
        if (c.hit) {
          if (const SeqtrakDrumPaste::Cell* cells = grid_->cells[rowIdx].get()) {
            c.velocity = cells[absStep].velocity;
            c.velocityKnown = c.velocity > 0 && c.velocity <= 127;
            c.timing = static_cast<int8_t>(int(cells[absStep].micro) -
                                           int(SeqtrakDrumPaste::kNeutral));
          }
          // The hit under HIT TIMING is drawn as a proportional tick by drawTiming.
          if (timingOpen_ && rowIdx == int(timingLane_) && absStep == int(timingStep_)) {
            c.timing = 0;
          }
        }
        c.sounding = playing_ && c.hit && r.steps > 0 &&
            (totalPlaySteps % int(r.steps)) == absStep;
        c.customOrLocked = c.hit && r.isCustom(absStep);
        return c;
      });
    }
    if ((sel.hasValid && sel.steps > 16) || playing_) {
      const int sbX = b.x + 36, sbY = b.y + 81, sbW = b.w - 40;
      gfx.fillRect(sbX, sbY, sbW, 1, palette.rule);
      const int total = std::max(1, selSteps);
      const int tx0 = sbX + (first * sbW) / total;
      const int visEnd = std::min(total, first + 16);
      const int tx1 = std::max(tx0 + 4, sbX + (visEnd * sbW) / total);
      gfx.fillRect(tx0, sbY, std::min(sbW, tx1 - tx0), 1, palette.cursor);
      if (playing_) {
        const int px = std::clamp(sbX + (playStep * (sbW - 2)) / total, sbX, sbX + sbW - 2);
        gfx.fillRect(px, sbY - 1, 2, 3, palette.live);
      }
    }

    gfx.setTextColor(palette.text);
    const auto errTag = [&](SessionState s) -> const char* {
      if (deviceReader().wireLocked()) return "USB LOCK";
      switch (s) {
        case SessionState::Timeout: return "TIMEOUT";
        case SessionState::Stale: return "STALE";
        case SessionState::Unsupported: return "UNSUP";
        case SessionState::TransportError:
          return (grid_->sawConnected && !deviceReader().usbConnected()) ? "OFFLINE" : "USB ERR";
        default: return "FAIL";
      }
    };
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (deviceReader().wireLocked()) {
      std::snprintf(line, sizeof(line), "%s: USB LOCKED (REPLUG)", kNames[lane_]);
    } else if (confirmLocked_) {
      std::snprintf(line, sizeof(line), "%s %d: CUSTOM/LOCK ENT=DEL ESC",
                    kNames[lane_], step_ + 1);
    } else if (deviceReader().editUnknown()) {
      std::snprintf(line, sizeof(line), "CHECK DEV L%u P%u  R RECOVER",
                    unsigned(deviceReader().unknownPart()) + 1,
                    unsigned(deviceReader().unknownSlot()) + 1);
    } else
#endif
    if (interrupted_ && !reading && !scanPaused) {
      std::snprintf(line, sizeof(line), "BAR %u  R CHECK BAR", unsigned(pasteBar_) + 1);
    } else if (scanPaused) {
      std::snprintf(line, sizeof(line), "%s %s%s", kNames[lane_],
                    stopNotice ? "STOP SEQTRAK" : "STALE", sel.hasValid ? " CACHE" : "");
    } else if (sel.state == DrumRowState::Failed || sel.state == DrumRowState::Unsupported) {
      if (stopNotice && sel.stalePlaying && sel.lastError == SessionState::Stale) {
        // The lane is read again by itself when the SEQTRAK stops; CACHE still says
        // what is shown.
        std::snprintf(line, sizeof(line), "%s STOP SEQTRAK%s", kNames[lane_],
                      sel.hasValid ? " CACHE" : "");
      } else if (sel.lastErrorAddr.high || sel.lastErrorAddr.middle || sel.lastErrorAddr.low) {
        std::snprintf(line, sizeof(line), "%s %s %02X%02X%02X%s",
                      kNames[lane_], errTag(sel.lastError),
                      unsigned(sel.lastErrorAddr.high),
                      unsigned(sel.lastErrorAddr.middle),
                      unsigned(sel.lastErrorAddr.low),
                      sel.hasValid ? " CACHE" : "");
      } else {
        std::snprintf(line, sizeof(line), "%s %s%s R RETRY",
                      kNames[lane_], errTag(sel.lastError), sel.hasValid ? " CACHE" : "");
      }
    } else if (sel.state == DrumRowState::Ready) {
      std::snprintf(line, sizeof(line), "%s STEP %d/%u P%u%s%s",
                    kNames[lane_], step_ + 1, unsigned(sel.steps),
                    unsigned(sel.slot) + 1,
                    editing_ ? " TX" : reading ? " READ" : "",
                    sel.dirty ? " CACHE" : "");
    } else {
      std::snprintf(line, sizeof(line), "%s STEP %d/%u%s", kNames[lane_], step_ + 1,
                    unsigned(sel.steps), reading ? " READ" : " CACHE");
    }
    gfx.drawText(4, b.y + 84, line);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (kBenchWrites && !timingOpen_ && !playing_ && !reading && !editing_ && !confirmLocked_ &&
        !deviceReader().wireLocked() && !deviceReader().editUnknown() &&
        sel.state == DrumRowState::Ready && !sel.dirty && step_ < sel.steps &&
        sel.hit(step_) && grid_->cells[lane_] && gfx.textWidth(line) < b.w - 80) {
      gfx.setTextColor(palette.cursor);
      gfx.drawText(b.x + b.w - 64, b.y + 84, "ALT+E TIME");
    }
#endif
  }

 private:
  // The refusals are the same for Alt+R, Aa and Opt.
  void openImport(Reader& reader) {
    if (playing_) {
      UI::showToast("STOP FIRST", 900);
      return;
    }
    if (editing_ || scanning_) {
      UI::showToast("WAIT FOR SYNC", 900);
      return;
    }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (reader.editUnknown()) {
      UI::showToast("CHECK DEVICE / R", 1200);
      return;
    }
#else
    (void)reader;
#endif
    confirmLocked_ = false;
    GP_MARK(SeqtrakImport, 1);
    import_.reset(new (std::nothrow) DrumRhythmImport{step_ / 16, project_, generation_, remembered_, this});
    if (!import_) UI::showToast("IMPORT: NO MEMORY", 1200);
  }

  // Closing keeps the position (group, rhythm, variant) for the next opening.
  void closeImport() {
    if (import_) remembered_ = import_->selection();
    import_.reset();
  }

  static constexpr uint8_t kMaxReadRetries = 2;
  static constexpr uint32_t kReadRetryBackoffMs = 200;
  static constexpr uint32_t kDirtyCoalesceMs = 60;

  struct GridState {
    std::array<DrumGridRow, kDrumLanes> rows{};
    std::array<uint8_t, 8> lockedHit{};
    SeqtrakDrumPaste::BarClip barClip{};
    std::array<std::unique_ptr<SeqtrakDrumPaste::Cell[]>, kDrumLanes> cells{};
    std::array<uint8_t, kDrumLanes> laneRetries{};
    std::array<uint8_t, kDrumLanes> positions{};
    int16_t pendingStep{-1};
    uint32_t lastUsbGen{};
    uint32_t dirtySinceMs{};
    uint32_t nextScanAttemptMs{};
    uint32_t playElapsedTicks{};
    uint8_t scanMask{};
    uint8_t positionMask{};
    uint8_t sharedMask{};
    uint8_t pendingDirtyMask{};
    uint8_t currentScanLane{kDrumLanes};
    bool awaiting{};
    bool contextKnown{};
    bool changed{};
    bool wasPlaying{};
    bool sawConnected{};
    bool disconnected{};
    bool retryWait{};
    bool scanPausedForPlay{};
    uint8_t freshBarLanes{};
    bool checkingBar{}, showBarResult{};
    SeqtrakDrumPaste::Readback barResult{};
  };

#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  void startStepEdit(DrumEditOp op, bool forceDeleteLocked) {
    if (!grid_ || editing_) return;
    const DrumGridRow& row = grid_->rows[lane_];
    if (row.state != DrumRowState::Ready || row.dirty ||
        step_ < 0 || step_ >= int(row.steps)) {
      return;
    }
    DrumEditRequest request{generation_, project_, lane_, row.slot, row.steps,
                            uint8_t(step_), op, 60, 100, 120, forceDeleteLocked};
    if (forceDeleteLocked) request.expectedRaw = grid_->lockedHit;
    if (deviceReader().applyDrumEdit(request)) {
      editing_ = true;
      editLane_ = lane_;
      editStep_ = uint8_t(step_);
      editOp_ = (op == DrumEditOp::Add) ? 1 : 2;
    } else {
      UI::showToast("EDIT REFUSED", 800);
    }
  }
#endif

  int nextScanLaneFromMask() const {
    if (!grid_ || grid_->scanMask == 0) return -1;
    const uint8_t start =
        grid_->currentScanLane < kDrumLanes ? uint8_t((grid_->currentScanLane + 1) % kDrumLanes) : 0;
    for (unsigned offset = 0; offset < kDrumLanes; ++offset) {
      const uint8_t lane = static_cast<uint8_t>((start + offset) % kDrumLanes);
      if (grid_->scanMask & (1u << lane)) return int(lane);
    }
    return -1;
  }

  void recomputeChanged() {
    if (!grid_) return;
    bool chg = grid_->pendingDirtyMask != 0;
    for (unsigned i = 0; i < kDrumLanes && !chg; ++i) {
      const auto& r = grid_->rows[i];
      if (r.dirty || r.state == DrumRowState::Failed || r.state == DrumRowState::Unsupported) {
        chg = true;
      }
    }
    grid_->changed = chg;
  }

  void abortRemainingScan(SessionState reason) {
    if (!grid_) return;
    grid_->checkingBar = false;
    for (unsigned i = 0; i < kDrumLanes; ++i) {
      if (grid_->scanMask & (1u << i)) {
        grid_->rows[i].state = DrumRowState::Failed;
        grid_->rows[i].lastError = reason;
        grid_->rows[i].dirty = true;
      }
    }
    grid_->scanMask = 0;
    grid_->pendingDirtyMask = 0;
    grid_->awaiting = false;
    grid_->retryWait = false;
    grid_->scanPausedForPlay = false;
    grid_->changed = true;
    scanning_ = false;
  }

  void beginScan() {
    if (!grid_) return;
    grid_->freshBarLanes = 0;
    for (unsigned i = 0; i < kDrumLanes; ++i) {
      if (!grid_->rows[i].hasValid) grid_->rows[i].state = DrumRowState::Pending;
      grid_->laneRetries[i] = 0;
    }
    grid_->scanMask = 0x7f;
    grid_->pendingDirtyMask = 0;
    grid_->currentScanLane = kDrumLanes;
    grid_->awaiting = false;
    grid_->contextKnown = false;
    grid_->changed = false;
    grid_->retryWait = false;
    grid_->scanPausedForPlay = false;
    scanning_ = true;
  }

  void beginSingleLaneScan(uint8_t lane) {
    if (!grid_ || lane >= kDrumLanes) return;
    if (!grid_->rows[lane].hasValid) grid_->rows[lane].state = DrumRowState::Pending;
    grid_->laneRetries[lane] = 0;
    grid_->scanMask |= static_cast<uint8_t>(1u << lane);
    grid_->pendingDirtyMask &= static_cast<uint8_t>(~(1u << lane));
    grid_->changed = false;
    grid_->retryWait = false;
    grid_->scanPausedForPlay = false;
    if (!grid_->awaiting) grid_->currentScanLane = kDrumLanes;
    scanning_ = true;
  }

  bool pasteBusy() const { return paste_ && paste_->busy(); }

  // Drops the packed cells of a dirty lane: the copy and the paste read the cells only
  // of a clean READY lane, and a rescan fills them again.
  void dropDirtyCells() {
    if (!grid_) return;
    for (unsigned i = 0; i < kDrumLanes; ++i) {
      if (grid_->rows[i].dirty) grid_->cells[i].reset();
    }
  }

  // Keys while the paste is open. Esc stops a write after its verified step, or closes
  // the preview. Enter writes (stopped transport only), T toggles TIMING in the preview.
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  // Alt+E on a hit. Nothing is sent until Enter.
  void openTiming() {
    if (!kBenchWrites) { UI::showToast("HIT TIMING READ ONLY", 1200); return; }
    if (!grid_) return;
    if (playing_) {
      UI::showToast("STOP FIRST", 900);
      return;
    }
    if (editing_ || scanning_ || grid_->awaiting || pasteBusy() || (import_ && import_->applying())) {
      UI::showToast("WAIT FOR SYNC", 900);
      return;
    }
    const DrumGridRow& row = grid_->rows[lane_];
    const SeqtrakDrumPaste::Cell* cells = grid_->cells[lane_].get();
    if (row.state != DrumRowState::Ready || row.dirty || !cells) {
      UI::showToast("REFRESH LANE", 900);
      return;
    }
    if (step_ < 0 || step_ >= int(row.steps)) {
      UI::showToast("OUT OF LENGTH", 900);
      return;
    }
    const SeqtrakDrumPaste::Cell c = cells[step_];
    if (!row.hit(step_) || !SeqtrakDrumPaste::isHit(c)) {
      UI::showToast("NO HIT", 900);
      return;
    }
    if (!SeqtrakDrumPaste::representable(c)) {
      UI::showToast("STEP LOCKED", 1200);
      return;
    }
    timingOpen_ = true;
    timingLane_ = lane_;
    timingStep_ = uint8_t(step_);
    timingCell_ = c;
    timingStart_ = c.micro;
    timingValue_ = c.micro;
  }

  // Left/Right by 10 (Ctrl by 1), Backspace to the centre, Enter writes once if the value
  // changed, Esc closes. Key repeat applies to Left/Right.
  void handleTiming(const UIEvent& e) {
    const bool esc = e.key == 27 || e.key == 96 || e.scancode == GROOVEPUTER_ESCAPE;
    const bool enter = e.key == '\n' || e.key == '\r';
    const bool backspace = e.key == 8 || e.key == 127;
    if (esc) {
      timingOpen_ = false;
      return;
    }
    if (enter) {
      commitTiming();
      return;
    }
    if (backspace) {
      timingValue_ = SeqtrakDrumPaste::kNeutral;
      return;
    }
    const int nav = UIInput::navCode(e);
    const int stepTicks = e.ctrl ? 1 : 10;
    if (nav == GROOVEPUTER_LEFT) {
      timingValue_ = uint8_t(std::max(0, int(timingValue_) - stepTicks));
    } else if (nav == GROOVEPUTER_RIGHT) {
      timingValue_ = uint8_t(std::min(119, int(timingValue_) + stepTicks));
    }
  }

  void commitTiming() {
    if (timingValue_ == timingStart_) {
      timingOpen_ = false;  // unchanged: close, nothing sent
      return;
    }
    if (playing_) {
      UI::showToast("STOP FIRST", 900);
      return;
    }
    if (editing_ || scanning_ || grid_->awaiting || pasteBusy()) {
      UI::showToast("WAIT FOR SYNC", 900);
      return;
    }
    const DrumGridRow& row = grid_->rows[timingLane_];
    const SeqtrakDrumPaste::Cell* cells = grid_->cells[timingLane_].get();
    if (row.state != DrumRowState::Ready || row.dirty || !cells || timingStep_ >= row.steps) {
      timingOpen_ = false;
      UI::showToast("REFRESH LANE", 900);
      return;
    }
    const SeqtrakDrumPaste::Cell cur = cells[timingStep_];
    if (cur.note != timingCell_.note || cur.velocity != timingCell_.velocity ||
        cur.gate != timingCell_.gate || cur.micro != timingCell_.micro ||
        SeqtrakDrumPaste::isHit(cur) != SeqtrakDrumPaste::isHit(timingCell_)) {
      timingOpen_ = false;  // the cell changed under the window: show the new state first
      UI::showToast("REFRESH LANE", 900);
      return;
    }
    seqtrak::DrumEditRequest req{};
    req.usbGeneration = generation_;
    req.project = project_;
    req.lane = timingLane_;
    req.slot = row.slot;
    req.steps = row.steps;
    req.step = timingStep_;
    req.op = seqtrak::DrumEditOp::Timing;
    req.note = cur.note;
    req.velocity = cur.velocity;
    req.gate = cur.gate;
    req.microtiming = timingValue_;
    req.replaceExpected = true;
    req.expectedRaw = SeqtrakDrumPaste::rawFromCell(cur);
    if (!deviceReader().applyDrumEdit(req)) {
      UI::showToast("EDIT REFUSED", 800);
      return;
    }
    editing_ = true;
    editLane_ = timingLane_;
    editStep_ = timingStep_;
    editOp_ = 3;
    lane_ = timingLane_;
    step_ = timingStep_;
    timingOpen_ = false;
  }

  // Result of a timing write. The cell takes the device readback, not the request.
  void finishTiming(uint8_t code, seqtrak::Reader& reader) {
    if (!grid_) return;
    if (code == 1 || code == 5) {
      const SeqtrakDrumPaste::Cell c =
          SeqtrakDrumPaste::cellFromScan(reader.drumEditReadback(), true);
      stepWritten(editLane_, editStep_, true, c);
      if (code == 1) {
        char text[24];
        std::snprintf(text, sizeof(text), "TIMING %+d WRITTEN",
                      int(c.micro) - int(SeqtrakDrumPaste::kNeutral));
        UI::showToast(text, 1200);
      } else {
        UI::showToast("TIMING NOT ACCEPTED", 1500);
      }
      return;
    }
    if (code == 4) {
      stepLocked(editLane_, editStep_);
      UI::showToast("STEP LOCKED", 1200);
      return;
    }
    if (code == 2) {
      UI::showToast(reader.drumLockReadFailed() ? "LOCK READ FAILED" : "NOT WRITTEN", 1000);
      return;
    }
    // Unknown state: the lane is read again before anything else.
    DrumGridRow& row = grid_->rows[editLane_];
    row.dirty = true;
    grid_->pendingDirtyMask |= static_cast<uint8_t>(1u << editLane_);
    grid_->dirtySinceMs = nowMs_;
    grid_->changed = true;
    UI::showToast(reader.wireLocked() ? "USB LOCKED: REPLUG" : "CHECK DEVICE / R", 1200);
  }

#endif

  // The first step of the page draw() shows: the playhead's page while playing (unless
  // editing or the lock is held), else the cursor's page. Shared by draw() and drawTiming().
  int pageFirstStep() const {
    const DrumGridRow& sel = grid_->rows[lane_];
    const int selSteps = (sel.hasValid && sel.steps > 0) ? int(sel.steps) : 16;
    const int totalPlaySteps = playing_ ? int(grid_->playElapsedTicks / 24u) : 0;
    const int playStep = playing_ ? (totalPlaySteps % selSteps) : 0;
    return (playing_ && !editing_ && !confirmLocked_) ? (playStep / 16) * 16
                                                      : (step_ / 16) * 16;
  }

#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  void drawTiming(IGfx& gfx) const {
    const auto& b = Layout::CONTENT;
    static constexpr const char* kNames[] = {
        "KICK", "SNARE", "CLAP", "HAT1", "HAT2", "PERC1", "PERC2"};
    const int value = int(timingValue_) - int(SeqtrakDrumPaste::kNeutral);
    const int start = int(timingStart_) - int(SeqtrakDrumPaste::kNeutral);
    const bool changed = timingValue_ != timingStart_;
    // Same grid geometry as draw(). The edited cell gets a focus outline; inside it the
    // micro timing is a proportional tick (120 ticks span the cell), the original dim.
    DrumGridView::LayoutMetrics m{};
    DrumGridView::computeMetrics(b.x + 2, b.y + 10, b.w - 4, 72, 34, int(kDrumLanes), m);
    const auto palette = UI::arrangementStyle();
    const IGfxColor highlight = palette.cursor, original = palette.secondary;
    const int cellW = std::max(1, m.cellW - 1);
    const int cellH = std::max(1, m.stripeH - 1);
    const int col = int(timingStep_) - pageFirstStep();
    const bool onPage = col >= 0 && col < 16;
    const int laneY = m.gridY + int(timingLane_) * m.stripeH;
    // The window keeps off the edited cell; with the cell off the shown page it sits centred.
    const TimingWindow::Rect area{b.x + 2, b.y + 10, b.w - 4, 73};
    const TimingWindow::Rect cell = onPage
        ? TimingWindow::Rect{m.gridX + DrumGridGeometry::editorColumnX(col), laneY, m.cellW, m.stripeH}
        : TimingWindow::Rect{area.x + area.w / 2, area.y + area.h / 2, 0, 0};
    if (onPage) {
      gfx.drawRect(cell.x, laneY, cellW, cellH, highlight);
      const auto tickX = [&](int v) {
        return std::clamp(cell.x + (v + 60) * cellW / 120, cell.x, cell.x + cellW - 2);
      };
      gfx.fillRect(tickX(start), laneY + 1, 2, cellH - 2, original);
      gfx.fillRect(tickX(value), laneY + 1, 2, cellH - 2, highlight);
    }
    constexpr int winW = TimingWindow::kDrumW, winH = TimingWindow::kDrumH;
    const TimingWindow::Rect win = TimingWindow::place(area, winW, winH, cell);
    gfx.fillRect(win.x, win.y, win.w, win.h, palette.background);
    TimingWindow::frame(gfx, win.x, win.y, win.w, win.h, palette.divider);
    char line[48];
    const int tx = win.x + 4;
    std::snprintf(line, sizeof(line), "HIT TIMING  %s S%u", kNames[timingLane_],
                  unsigned(timingStep_) + 1u);
    TimingWindow::chipText(gfx, tx, win.y + 3, line, palette.text, palette.background);
    std::snprintf(line, sizeof(line), "TIMING %+d TICKS", value);
    TimingWindow::chipText(gfx, tx, win.y + 12, line, highlight, palette.background);
    std::snprintf(line, sizeof(line), "WAS %+d TICKS", start);
    TimingWindow::chipText(gfx, tx, win.y + 21, line, original, palette.background);
    // Stack the two markers so even a one-tick change remains legible numerically.
    const int mid = win.x + win.w - 29, axis = win.y + 20;
    gfx.fillRect(mid - 24, axis, 49, 1, palette.rule);
    gfx.fillRect(mid, axis - 3, 1, 7, palette.divider);
    gfx.fillRect(mid + start * 23 / 60 - 1, axis + 1, 3, 5, original);
    gfx.fillRect(mid + value * 23 / 60 - 1, axis - 5, 3, 5, highlight);
    const char* action = changed ? "ENT WRITE  ESC CANCEL" : "ESC CLOSE";
    UI::publishShellInfo(action, "L/R 10 CTRL 1");
    UI::drawStandardFooter(gfx, "L/R 10 CTRL 1 BKSP 0", action);
  }
#endif

  void closePaste() {
    if (paste_ && paste_->hasReadback()) {
      interrupted_ = std::move(paste_);
      // Reconnect or a dirty notification may have started a background
      // rescan behind the summary. It must not own the next explicit R.
      if (scanning_) {
        abortRemainingScan(SessionState::Stale);
        deviceReader().close();
      }
    } else paste_.reset();
  }

  // Keep the interrupted plan through Esc and page changes. No clipboard
  // or cached grid cell is required to compare the next complete read.
  bool handleBarCheck(const UIEvent& e, Reader& reader, bool toggle) {
    using SeqtrakDrumPaste::ReadbackState;
    if (toggle) return true;
    const bool esc = e.key == 27 || e.key == 96 || e.scancode == GROOVEPUTER_ESCAPE ||
                     UIInput::seqtrakShortcut(e);
    if (esc) {
      if (!grid_->showBarResult) return false;
      const auto& result = grid_->barResult;
      if (result.state == ReadbackState::Compared || result.state == ReadbackState::Changed) {
        if (result.lane < kDrumLanes && result.step < grid_->rows[result.lane].steps) {
          selectLane(result.lane);
          step_ = result.step;
        }
        interrupted_.reset();
      }
      grid_->showBarResult = false;
      return true;
    }
    if (e.repeat || e.meta || e.alt) return true;
    if ((e.key == 'r' || e.key == 'R' || (e.ctrl && e.scancode == GROOVEPUTER_R))) {
      if (playing_) UI::showToast("STOP FIRST", 900);
      else if (reader.wireLocked() || !reader.usbConnected()) UI::showToast("RECONNECT USB", 1000);
      else if (reader.editUnknown() && !reader.unknownIsDrum()) UI::showToast("CHECK MELODY", 1000);
      else if (!scanning_) {
        grid_->showBarResult = false;
        grid_->checkingBar = true;
        grid_->lastUsbGen = reader.usbGeneration();
        grid_->sawConnected = true;
        grid_->disconnected = false;
        beginScan();
        if (reader.editUnknown()) {
          lane_ = reader.unknownPart();
          // Only this lane may be requested until the reader clears UNKNOWN.
          grid_->currentScanLane = (lane_ + kDrumLanes - 1) % kDrumLanes;
        }
      }
      return true;
    }
    if (grid_->showBarResult && (e.key == 8 || e.key == 127) &&
        (grid_->barResult.state == ReadbackState::WrongTarget ||
         grid_->barResult.state == ReadbackState::Incomplete)) {
      // Forget only the comparison. Never acknowledge a Reader write.
      grid_->showBarResult = false;
      interrupted_.reset();
      UI::showToast("CHECK DISMISSED", 900);
      return true;
    }
    if (!grid_->showBarResult && !scanning_) UI::showToast("R CHECK BAR", 900);
    return true;
  }

  void drawBarResult(IGfx& gfx) const {
    using SeqtrakDrumPaste::ReadbackState;
    const auto& b = Layout::CONTENT;
    const auto& result = grid_->barResult;
    const auto palette = UI::arrangementStyle();
    UI::publishShellFeelOverlay(false);
    gfx.fillRect(b.x, b.y, b.w, b.h, IGfxColor::Black());
    char line[48];
    gfx.setTextColor(palette.cursor);
    std::snprintf(line, sizeof(line), "SEQTRAK DRUMS   BAR %u", unsigned(pasteBar_) + 1);
    gfx.drawText(4, b.y, line);
    const bool compared = result.state == ReadbackState::Compared;
    const bool changed = result.state == ReadbackState::Changed;
    gfx.setTextColor(compared ? palette.text : palette.warning);
    if (compared) {
      std::snprintf(line, sizeof(line), "READ +%u/%u  %u MISSING", unsigned(result.found),
                    unsigned(result.planned), unsigned(result.planned - result.found));
      gfx.drawText(4, b.y + 17, line);
    } else {
      gfx.drawText(4, b.y + 17, changed ? "CHANGED / CHECK HITS" :
                   result.state == ReadbackState::WrongTarget ? "CHECK PATTERN" : "READ INCOMPLETE");
    }
    gfx.setTextColor(palette.text);
    if (result.lane < kDrumLanes && result.step < 128) {
      std::snprintf(line, sizeof(line), "%s L%u STEP %u", compared ? "FIRST MISSING" : "CHECK",
                    unsigned(result.lane) + 1, unsigned(result.step) + 1);
      gfx.drawText(4, b.y + 33, line);
    }
    gfx.drawText(4, b.y + 53, "NO AUTOMATIC RETRY");
    if (compared && result.found < result.planned)
      gfx.drawText(4, b.y + 67, grid_->barClip.laneMask ?
                   "ESC THEN CTRL+V TO PREVIEW" : "ESC THEN COPY SOURCE AGAIN");
    else if (!compared && !changed) gfx.drawText(4, b.y + 67, "BS DROP CHECK ONLY");
    UI::publishShellInfo("R READ AGAIN", "ESC BACK");
    UI::drawStandardFooter(gfx, "R READ AGAIN", "ESC BACK");
  }

  void handlePaste(const UIEvent& e) {
    if (e.repeat) return;
    const bool esc = e.key == 27 || e.key == 96 || e.scancode == GROOVEPUTER_ESCAPE;
    const bool enter = e.key == '\n' || e.key == '\r';
    const bool timingKey = e.key == 't' || e.key == 'T';
    if (esc) {
      if (paste_->busy()) {
        paste_->requestStop();
      } else {
        closePaste();
      }
      return;
    }
    if (paste_->phase() == SeqtrakDrumPaste::Phase::Summary) {
      if (enter) closePaste();
      else if (paste_->hasReadback() && (e.key == 'r' || e.key == 'R')) {
        closePaste();
        handleBarCheck(e, deviceReader(), false);
      }
      return;
    }
    if (paste_->busy()) return;
    if (timingKey) {
      if (!kBenchWrites) { UI::showToast("TIMING OFF / CENTERED", 1200); return; }
      pasteTiming_ = !paste_->timingOn();
      paste_->setTiming(*this, pasteTiming_);
      return;
    }
    if (enter) {
      if (playing_) {
        UI::showToast("STOP FIRST", 900);
        return;
      }
      if (scanning_ || grid_->awaiting) {
        UI::showToast("WAIT FOR SYNC", 900);
        return;
      }
      if (!paste_->start(*this))
        UI::showToast(paste_->previewOnly() ? "PROTECTED / USE EMPTY BAR" : "PLAN UPDATED", 1200);
    }
  }

  void drawPaste(IGfx& gfx) const {
    const auto& b = Layout::CONTENT;
    const auto palette = UI::arrangementStyle();
    UI::publishShellFeelOverlay(false);
    gfx.fillRect(b.x, b.y, b.w, b.h, IGfxColor::Black());
    char line[64];
    std::snprintf(line, sizeof(line), "PASTE BAR %u -> BAR %u",
                  unsigned(grid_->barClip.sourceBar) + 1u, unsigned(pasteBar_) + 1u);
    gfx.drawText(4, b.y, line);
    gfx.setTextColor(palette.text);
    if (paste_->phase() == SeqtrakDrumPaste::Phase::Summary) {
      const SeqtrakDrumPaste::Summary& s = paste_->summary();
      const char* title = (s.stop != SeqtrakDrumPaste::Stop::None || paste_->hasReadback()) ? "PASTE STOPPED"
          : paste_->plan().size() == 0 ? "NOTHING TO WRITE" : "PASTE COMPLETE";
      gfx.drawText(4, b.y + 14, title);
      std::snprintf(line, sizeof(line), "WRITTEN %u  DELETED %u  LOCKED %u",
                    unsigned(s.written), unsigned(s.deleted), unsigned(s.lockedSkipped));
      gfx.drawText(4, b.y + 28, line);
      const char* reason = SeqtrakDrumPaste::reasonText(s);
      if (*reason) gfx.drawText(4, b.y + 42, reason);
      if (s.hole) {
        std::snprintf(line, sizeof(line), "OLD HIT REMOVED, LANE %u, STEP %u",
                      unsigned(s.holeLane) + 1u, unsigned(s.holeStep) + 1u);
        gfx.drawText(4, b.y + 54, line);
      }
      if (s.stop == SeqtrakDrumPaste::Stop::TimingNotAccepted) {
        gfx.setTextColor(palette.warning);
        gfx.drawText(4, b.y + 66, "T OFF, PASTE AGAIN");
        gfx.setTextColor(palette.text);
      }
      if (paste_->hasReadback()) {
        gfx.setTextColor(palette.warning);
        gfx.drawText(4, b.y + 66, "R CHECK BAR / NO RETRY");
      }
      UI::publishShellInfo("ENT/ESC CLOSE", paste_->hasReadback() ? "R CHECK BAR" : "");
      UI::drawStandardFooter(gfx, "ENT/ESC CLOSE", paste_->hasReadback() ? "R CHECK BAR" : "");
      return;
    }
    if (paste_->busy()) {
      std::size_t op = paste_->index() + 1;
      if (op > paste_->plan().size()) op = paste_->plan().size();
      std::snprintf(line, sizeof(line), "OP %u/%u", unsigned(op), unsigned(paste_->plan().size()));
      gfx.drawText(4, b.y + 14, line);
      std::snprintf(line, sizeof(line), "WRITTEN %u  LOCKED %u",
                    unsigned(paste_->summary().written), unsigned(paste_->summary().lockedSkipped));
      gfx.drawText(4, b.y + 28, line);
      UI::publishShellInfo("WRITING & VERIFYING", "ESC STOP");
      UI::drawStandardFooter(gfx, "WRITING & VERIFYING", "ESC STOP");
      return;
    }
    // Preview lines: pitch 11 from b.y + 13. The preview has at most six lines, and the
    // guard keeps every line box inside CONTENT (the footer keys are drawn by the shell).
    char text[192];
    SeqtrakDrumPaste::previewText(*paste_, text, sizeof(text));
    int y = b.y + 13;
    for (const char* p = text; *p && y + 11 <= b.y + b.h;) {
      const char* nl = std::strchr(p, '\n');
      const std::size_t n = nl ? static_cast<std::size_t>(nl - p) : std::strlen(p);
      std::snprintf(line, sizeof(line), "%.*s", int(n), p);
      gfx.drawText(4, y, line);
      y += 11;
      p = nl ? nl + 1 : p + n;
    }
    const char* right = kBenchWrites && paste_->plan().counts().offCentre > 0 ? "T TIMING" : "";
    const char* action = paste_->previewOnly() ? "READ ONLY / ESC BACK" : "ENT WRITE  ESC CANCEL";
    UI::publishShellInfo(action, right);
    UI::drawStandardFooter(gfx, action, right);
  }

  std::unique_ptr<GridState> grid_;
  std::unique_ptr<SeqtrakDrumPaste::DrumBarPaste> paste_, interrupted_;
  uint32_t nowMs_{};
  uint8_t pasteBar_{};
  bool pasteTiming_{kBenchWrites};
  // Alt+E HIT TIMING window: one existing hit, value 0..119 (centre 60). No heap.
  bool timingOpen_{};
  uint8_t timingLane_{}, timingStep_{}, timingStart_{}, timingValue_{};
  SeqtrakDrumPaste::Cell timingCell_{};
  std::unique_ptr<DrumRhythmImport> import_;
  RhythmBrowser::Selection remembered_{};
  uint32_t generation_{}, previousRevision_{};
  uint8_t project_{}, lane_{};
  uint8_t editLane_{}, editStep_{}, editOp_{};
  int step_{};
  bool open_{}, playing_{}, scanning_{}, editing_{}, confirmLocked_{};
};

inline DrumPatterns& drumPatterns() {
  static DrumPatterns screen;
  return screen;
}

}  // namespace seqtrak
#endif
