#pragma once
#include "src/midi/seqtrak/config.h"

#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
#include "components/drum_grid_view.h"
#include "screen_geometry.h"
#include "seqtrak_drum_import.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/midi/seqtrak/quick_midi.h"
#include "src/midi/seqtrak/reader.h"
#include "ui_common.h"
#include "ui_input.h"
#include "ui_widgets.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <new>

namespace seqtrak {

// Seven-lane SEQTRAK drum grid backed by verified USB SysEx reads & writes.
// Cached per-lane state is allocated lazily so closed UI costs zero extra BSS.
class DrumPatterns {
 public:
  bool open() const { return open_ && grid_ != nullptr; }
  bool canSwitchView() const {
    return !editing_ && !(import_ && import_->applying());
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

  void enterLane(bool playing, uint8_t lane) {
    enter(playing);
    if (open()) selectLane(lane);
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
    if (!open_ && !grid_ && !import_) return;
    open_ = false;
    playing_ = false;
    scanning_ = false;
    editing_ = false;
    confirmLocked_ = false;
    closeImport();
    grid_.reset();
    quickMidi().cancelPending();
    deviceReader().close();
  }

  void tick(bool playing, uint32_t now, uint32_t playElapsedTicks = 0) {
    if (!open()) return;
    if (!offered()) {
      close();
      return;
    }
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
    if (usbGen != 0) grid_->lastUsbGen = usbGen;

    // Playback the browser started to hear a rhythm touches nothing on the
    // device: the grid stays valid and is not scanned again when it stops.
    const bool gridPlaying = playing && !(import_ && import_->auditioning());
    const bool stoppedNow = grid_->wasPlaying && !gridPlaying;
    grid_->wasPlaying = gridPlaying;
    playing_ = playing;

    const uint8_t dirty = reader.takeDrumDirtyMask();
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
    if (reader.status() == SessionState::Ready && reader.takeRefresh()) {
      grid_->changed = true;
    }

#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (editing_) {
      if (reader.editFinished()) {
        editing_ = false;
        const uint8_t code = reader.editOutcomeCode();
        DrumGridRow& targetRow = grid_->rows[editLane_];
        if (code == 1) {
          targetRow.setHit(editStep_, editOp_ == 1);
          if (editOp_ == 2) targetRow.setCustom(editStep_, false);
          UI::showToast(editOp_ == 1 ? "ADDED" : "DELETED", 600);
        } else if (code == 4) {
          targetRow.setCustom(editStep_, true);
          lane_ = editLane_;
          step_ = editStep_;
          if (editOp_ == 2) {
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
    // Not inside DEVICE_EDIT: browsing and hearing need it in every build.
    if (import_) {
      import_->tick(playing_, project_, generation_, grid_->rows, reader);
    }

    if (playing) {
      if (scanning_ || grid_->awaiting) {
        scanning_ = false;
        grid_->awaiting = false;
        grid_->retryWait = false;
        grid_->scanMask = 0;
        reader.close();
      }
      return;
    }

    if (editing_ || (import_ && import_->applying())) return;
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
        row.dirty = false;
        row.lastErrorAddr = {};
        row.lastError = SessionState::Idle;
        row.state = DrumRowState::Ready;
        row.hasValid = true;
        if (scanLane == lane_ && row.steps) {
          step_ = std::min<int>(step_, row.steps - 1);
        }
        for (unsigned step = 0; step < snapshot->steps && step < 128; ++step) {
          if (snapshot->hit(step)) {
            row.setHit(int(step), true);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
            if (!DrumStepEdit::isDefaultStandardHit(snapshot->raw[step])) {
              row.setCustom(int(step), true);
            }
#endif
          }
        }
        grid_->scanMask &= static_cast<uint8_t>(~(1u << scanLane));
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
          row.lastError = err;
          row.lastErrorAddr = reader.lastRequest();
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

    if (e.alt && !e.ctrl && !e.meta &&
        (e.key == 'r' || e.key == 'R' || e.scancode == GROOVEPUTER_R)) {
      if (e.repeat) return true;
      openImport(reader);
      return true;
    }
    if (e.meta || e.alt) return true;

    const int nav = UIInput::navCode(e);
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
        DrumBarClipboard clip{};
        clip.sourceBar = static_cast<uint8_t>(bar);
        for (uint8_t lane = 0; lane < kDrumLanes; ++lane) {
          const auto& row = grid_->rows[lane];
          if (row.state != DrumRowState::Ready || row.dirty ||
              int(row.steps) <= bar * 16) {
            continue;
          }
          const int valid = std::min<int>(16, int(row.steps) - bar * 16);
          clip.validLaneMask |= static_cast<uint8_t>(1u << lane);
          clip.validSteps[lane] = static_cast<uint8_t>(valid);
          uint16_t mask = 0;
          for (int s = 0; s < valid; ++s) {
            if (row.hit(bar * 16 + s)) mask |= static_cast<uint16_t>(1u << s);
          }
          clip.hits[lane] = mask;
        }
        if (clip.validLaneMask == 0) {
          UI::showToast("BAR NOT READY", 900);
          return true;
        }
        grid_->barClip = clip;
        char msg[24];
        std::snprintf(msg, sizeof(msg), "COPIED BAR %d", bar + 1);
        UI::showToast(msg, 800);
        return true;
      }
      // pasteBar
      if (grid_->barClip.validLaneMask == 0) {
        UI::showToast("NO COPIED BAR", 900);
        return true;
      }
      if (playing_) {
        UI::showToast("STOP FIRST", 900);
        return true;
      }
      import_.reset(new (std::nothrow) DrumRhythmImport{
          grid_->barClip, bar, grid_->rows, project_, generation_, remembered_});
      if (!import_) UI::showToast("PASTE: NO MEMORY", 1200);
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
    if (import_) {
      import_->draw(gfx);
      return;
    }
    static constexpr const char* kNames[] = {
        "KICK", "SNARE", "CLAP", "HAT1", "HAT2", "PERC1", "PERC2"};
    const auto& b = Layout::CONTENT;
    char line[48];
    UI::publishShellFeelOverlay(false);
    gfx.fillRect(b.x, b.y, b.w, b.h, IGfxColor::Black());

    const DrumGridRow& sel = grid_->rows[lane_];
    const int totalPlaySteps = playing_ ? int(grid_->playElapsedTicks / 24u) : 0;
    const int selSteps = (sel.hasValid && sel.steps > 0) ? int(sel.steps) : 16;
    const int playStep = playing_ ? (totalPlaySteps % selSteps) : 0;
    const int first = (playing_ && !editing_ && !confirmLocked_)
        ? (playStep / 16) * 16
        : (step_ / 16) * 16;

    gfx.setTextColor(IGfxColor(0xff8a3d));
    if (sel.hasValid && sel.steps) {
      std::snprintf(line, sizeof(line), "SEQTRAK DRUMS BAR %d/%u",
                    first / 16 + 1, (unsigned(sel.steps) + 15) / 16);
    } else {
      std::snprintf(line, sizeof(line), "SEQTRAK DRUMS BAR -/-");
    }
    gfx.drawText(4, b.y, line);

    const char* badge = "READ ONLY";
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (deviceReader().wireLocked()) badge = "USB LOCK";
    else if (deviceReader().editUnknown()) badge = "CHECK DEV";
    else if (confirmLocked_) badge = "CONFIRM?";
    else if (playing_) badge = "READ ONLY";
    else if (editing_) badge = "VERIFY";
    else if (scanning_) badge = "SCANNING";
    else if (grid_->sawConnected && !deviceReader().usbConnected()) badge = "OFFLINE";
    else if (sel.state != DrumRowState::Ready || sel.dirty) badge = "R REFRESH";
    else badge = "ENT EDIT";
#endif
    gfx.setTextColor(COLOR_WHITE);
    gfx.drawText(174, b.y, badge);

    UI::publishShellInfo(grid_->changed ? "CHANGED  R REFRESH" : "1-7 TRACK  ALT+R IMP",
                         "ESC BACK");
    UI::drawStandardFooter(gfx, "L/R STEP C+L/R BAR",
                           badge[0] == 'E' ? "ENT EDIT ALT+R IMP" : "R ALL CTRL+R ROW");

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

    DrumGridView::LayoutMetrics metrics{};
    if (DrumGridView::computeMetrics(cfg.boundsX, cfg.boundsY, cfg.boundsW,
                                     cfg.boundsH, cfg.labelWidth, cfg.rowCount,
                                     metrics)) {
      DrumGridView::draw(gfx, cfg, metrics, [&](int col, int rowIdx) {
        const DrumGridRow& r = grid_->rows[rowIdx];
        const int absStep = first + col;
        DrumGridView::CellState c{};
        if (!r.hasValid || absStep >= int(r.steps)) {
          c.outOfBounds = true;
          return c;
        }
        c.hit = r.hit(absStep);
        const bool activeHit = playing_ && c.hit && r.steps > 0 &&
            (totalPlaySteps % int(r.steps)) == absStep;
        c.velocity = c.hit ? (activeHit ? 127 : 100) : 0;
        c.accent = activeHit;
        c.customOrLocked = c.hit && r.isCustom(absStep);
        return c;
      });
    }
    if ((sel.hasValid && sel.steps > 16) || playing_) {
      const int sbX = b.x + 36, sbY = b.y + 81, sbW = b.w - 40;
      gfx.fillRect(sbX, sbY, sbW, 2, IGfxColor(0x292f39));
      const int total = std::max(1, selSteps);
      const int tx0 = sbX + (first * sbW) / total;
      const int visEnd = std::min(total, first + 16);
      const int tx1 = std::max(tx0 + 4, sbX + (visEnd * sbW) / total);
      gfx.fillRect(tx0, sbY, std::min(sbW, tx1 - tx0), 2, IGfxColor(0xff8a3d));
      if (playing_) {
        const int px = std::clamp(sbX + (playStep * (sbW - 2)) / total, sbX, sbX + sbW - 2);
        gfx.fillRect(px, sbY - 1, 2, 3, COLOR_WHITE);
      }
    }

    gfx.setTextColor(COLOR_WHITE);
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
    if (sel.state == DrumRowState::Failed || sel.state == DrumRowState::Unsupported) {
      if (sel.lastErrorAddr.high || sel.lastErrorAddr.middle || sel.lastErrorAddr.low) {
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
                    editing_ ? " TX" : scanning_ ? " READ" : "",
                    sel.dirty ? " CACHE" : "");
    } else {
      std::snprintf(line, sizeof(line), "%s STEP %d/%u%s", kNames[lane_], step_ + 1,
                    unsigned(sel.steps), scanning_ ? " READ" : " CACHE");
    }
    gfx.drawText(4, b.y + 84, line);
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
    import_.reset(new (std::nothrow) DrumRhythmImport{step_ / 16, project_, generation_, remembered_});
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
    DrumBarClipboard barClip{};
    std::array<uint8_t, kDrumLanes> laneRetries{};
    std::array<uint8_t, kDrumLanes> positions{};
    uint32_t lastUsbGen{};
    uint32_t dirtySinceMs{};
    uint32_t nextScanAttemptMs{};
    uint32_t playElapsedTicks{};
    uint8_t scanMask{};
    uint8_t positionMask{};
    uint8_t pendingDirtyMask{};
    uint8_t currentScanLane{kDrumLanes};
    bool awaiting{};
    bool contextKnown{};
    bool changed{};
    bool wasPlaying{};
    bool sawConnected{};
    bool disconnected{};
    bool retryWait{};
  };

#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  void startStepEdit(DrumEditOp op, bool forceDeleteLocked) {
    if (!grid_ || editing_) return;
    const DrumGridRow& row = grid_->rows[lane_];
    if (row.state != DrumRowState::Ready || row.dirty ||
        step_ < 0 || step_ >= int(row.steps)) {
      return;
    }
    if (deviceReader().applyDrumEdit({generation_, project_, lane_, row.slot,
                                      row.steps, uint8_t(step_), op, 60, 100,
                                      120, forceDeleteLocked})) {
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
    grid_->changed = true;
    scanning_ = false;
  }

  void beginScan() {
    if (!grid_) return;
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
    if (!grid_->awaiting) grid_->currentScanLane = kDrumLanes;
    scanning_ = true;
  }

  std::unique_ptr<GridState> grid_;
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
