#pragma once
#include "editor_origin.h"
#include "src/platform/gp_breadcrumb.h"
#include "src/midi/seqtrak/config.h"

#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
#include <cstdio>
#include <memory>
#include <new>
#include <cstring>
#include "phrase_notes_view.h"
#include "seqtrak_roll_pitch_map.h"
#include "ui_input.h"
#include "ui_common.h"
#include "ui_utils.h"
#include "screen_geometry.h"
#include "src/midi/seqtrak/reader.h"
#include "src/midi/midi_device_profile_runtime.h"
#ifdef SEQTRAK_EDIT_SIMULATOR
#include "src/midi/seqtrak/simulator.h"
#endif
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
#include <optional>
#include "project_key.h"
#include "src/state/seqtrak_import.h"
#endif
#include "src/midi/seqtrak/quick_midi.h"
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
#include "src/midi/seqtrak/bar_clipboard.h"
#include "src/phrase/shared_melody_bar_clipboard.h"
#endif

namespace seqtrak {
// A held note can be targeted only where one of the same three spans that
// the Roll draws crosses the cursor. Do not fold arbitrary onsets modulo the
// cycle: malformed or out-of-range events must not become hidden targets.
inline bool visibleSustainAtStep(const Snapshot& snapshot, unsigned index,
                                 int origin, int step) {
  const int cycleTicks = int(snapshot.steps) * 120;
  if (cycleTicks <= 0 || step < 0 || step >= snapshot.steps || index >= snapshot.count) return false;
  const auto& note = snapshot.raw[index];
  const int start = note[0] * 128 + note[1] - origin;
  const int gate = note[6] * 128 + note[7];
  const int cursor = step * 120;
  for (const int offset : {0, cycleTicks, -cycleTicks}) {
    const int begin = start + offset;
    const int end = std::min(begin + gate, cycleTicks);
    if (begin < cursor && cursor < end && end > 0 && begin < cycleTicks) return true;
  }
  return false;
}
// Shared by both synth pages; the underlying page remains unchanged.
// Footer text for a whole-melody replace: OLD/NEW or DEL/ADD progress with the S/D counts
// on the left. The caller prints the key hint on the right.
// Writes run DEL (base rows), then CUT (Gate edits, `cuts`), then ADD (`news` rows); `done`
// counts every write so far.
inline void formatMelodyPasteFooter(char* left, size_t leftSize, bool writing, unsigned base,
                                    unsigned news, unsigned done, unsigned s, unsigned d,
                                    unsigned cuts = 0) {
  if (!writing && cuts) {
    std::snprintf(left, leftSize, "-%u CUT %u +%u S%u D%u", base, cuts, news, s, d);
  } else if (!writing) {
    std::snprintf(left, leftSize, "OLD %u NEW %u S%u D%u", base, news, s, d);
  } else if (done < base) {
    std::snprintf(left, leftSize, "DEL %u/%u S%u D%u", done + 1, base, s, d);
  } else if (done < base + cuts) {
    std::snprintf(left, leftSize, "CUT %u/%u S%u D%u", done - base + 1, cuts, s, d);
  } else {
    std::snprintf(left, leftSize, "ADD %u/%u S%u D%u", done - base - cuts + 1, news, s, d);
  }
}

class Editor {
 public:
  static bool offered() {
    return GroovePuterMidi::midiDeviceProfileRuntime().profile() ==
           GroovePuterMidi::MidiDeviceProfile::SeqtrakNative;
  }
  bool open() const { return open_; }
  int ownerVoice() const { return ownerVoice_; }
#ifdef SEQTRAK_EDIT_SIMULATOR
  bool canSwitchToDrums() const {
    return open_ && state_ && !delta_ && !apply_ && !state_->import_;
  }
#endif
  // Alt+Up/Down scrolls the pitch window (and key repeat follows it) only on the
  // plain Roll: no modal, draft, preview, confirmation or import is open.
  bool plainRollView() const {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    return rollVisible() && canSwitchToDrums();
#else
    return rollVisible();
#endif
  }
  // Preserve the local melody viewport across a source switch. Standalone
  // Studio and edit controls use the compact grid with transport and fields.
  bool linkedRollVisible() const {
    if (!plainRollView()) return false;
    const auto view = state_->link.view;
    return view == GroovePuterUi::EditorView::Roll || view == GroovePuterUi::EditorView::List;
  }
  bool rollVisible() const {
    if (!open_ || list_ || !state_) return false;
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
    if (state_->import_) return false;
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (calibrating_ || lengthProposalSteps_) return false;
    if (state_->displayed_ && state_->displayed_->localPart == part_ && !deviceReader().editUnknown() && !current())
      return true;
#endif
    const auto* snapshot = current();
    return snapshot && snapshot->revision == revision_;
  }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  const Snapshot* barPreview() const { return state_ && state_->barPaste_ ? state_->barPaste_->get() : nullptr; }
  uint8_t barClipboardCount() const { return state_ && state_->barClipboard_ ? state_->barClipboard_->count() : 0; }
  uint16_t gateStepTicks() const { return gateStepTicks_; }
  int noteOrigin() const { return origin_; }
  // TIME as the 1-based step of the nearest 1/16 grid line plus a signed offset
  // in Yamaha ticks: first step "1 +0", "5 +3". A position before the loop start
  // stays on step 1 with a negative offset ("1 -10", "1 -70"); the grid line is
  // never below step 1.
  static void formatTimeTicks(int ticks, char* out, unsigned size) {
    int cell = (ticks + 60 >= 0) ? (ticks + 60) / 120 : -((-(ticks + 60) + 119) / 120);
    if (cell < 0) cell = 0;
    std::snprintf(out, size, "%d %+d", cell + 1, ticks - cell * 120);
  }
  // Length of the next inserted note (remembered insert gate, in Yamaha ticks).
  uint16_t newNoteGate() const { return state_ && part_ < 4 ? state_->insertDefaults_[part_].gate : 0; }
  bool newNoteWindowOpen() const { return open_ && insertDraft_ && newNoteWindow_; }
  // The window flag without its draft: must never be true (a stale flag leaks Ctrl chords).
  bool newNoteWindowStale() const { return newNoteWindow_ && !insertDraft_; }
  bool insertDraftOpen() const { return open_ && insertDraft_; }
  uint16_t insertDraftGate() const { return state_ && insertDraft_ ? state_->insertDraftData_.gate : 0; }
  uint8_t insertDraftPitch() const { return state_ && insertDraft_ ? state_->insertDraftData_.pitch : 0; }
  uint8_t insertDraftVelocity() const { return state_ && insertDraft_ ? state_->insertDraftData_.velocity : 0; }
  int focusStep() const { return state_ ? state_->focus_.step : -1; }
  int focusIndex() const { return state_ ? state_->focus_.index : -1; }
  uint16_t lengthProposalSteps() const { return lengthProposalSteps_; }
  LengthPreviewError lengthProposalError() const { return lengthProposalError_; }
  // Lowest pitch row of the Roll window (tests: the view holds through redraws).
  int rollLowPitch() const { return rollView_.lowPitch; }
  uint8_t rollZoomBars() const { return rollZoomBars_; }
  bool canSwitchToDrums() const {
    return open_ && state_ && !lengthProposalSteps_ && !barPreview() && !hardwareApplying_ && !hardwareDelta_ && !hardwareConfirm_ &&
           !insertDraft_ && !noteSettingsOpen_ &&
           !calibrating_ && !state_->import_ && !pendingImport_ && !deviceReader().editUnknown();
  }
#endif
  void enterPart(MiniAcid& engine, AudioGuard guard, int voice, uint8_t part,
                 const GroovePuterUi::EditorOrigin* origin = nullptr) {
    const uint8_t targetVoice = voice == 1 ? 1 : 0;
    if (part < 4
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        && !deviceReader().editUnknown()
#endif
        ) {
      rememberedPart_[targetVoice] = part;
    }
    enter(engine, guard, voice, origin);
  }
  void enter(MiniAcid& engine, AudioGuard guard, int voice,
             const GroovePuterUi::EditorOrigin* origin = nullptr) {
    ownerVoice_ = voice == 1 ? 1 : 0;
    engine_ = &engine;
    rollView_.invalidate();
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
    guard_ = guard;
    voice_ = voice;
#else
    (void)guard;
    (void)voice;
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    hardwareField_ = DeviceField::Gate;
    hardwareDelta_ = 0;
    hardwareConfirm_ = hardwareApplying_ = false;
    insertDraft_ = false;
    newNoteWindow_ = false;
    noteSettingsOpen_ = false;
    noteSettingsField_ = 0;
    calibrating_ = false;
    originKnown_ = false;
    origin_ = 0;
#endif
    if (!ensureState()) {
      open_ = false;
      notice_ = "NO MEMORY";
      return;
    }
    list_ = !calibrated_;
    state_->link = origin ? *origin : GroovePuterUi::EditorOrigin{};
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    state_->linkGeneration = deviceReader().usbGeneration();
    if (deviceReader().editUnknown()) state_->link.position = -1;
#endif
    open_ = true;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    // Keep the affected part visible across re-entry until an explicit read.
    if (deviceReader().editUnknown()) { part_ = deviceReader().unknownPart(); return; }
#endif
    part_ = rememberedPart_[ownerVoice_];
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    state_->wasPlaying_ = false;
    state_->pasteWriting_ = false;
    state_->pasteWaiting_ = false;
#endif
    pull();
  }
  void close() {
    if (!open_) return;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (state_) saveBookmark();
#endif
    open_ = false;
    quickMidi().cancelPending();
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (state_) {
      state_->displayed_.reset();
      resetPaste();
      state_->barClipboard_.reset();
    }
    pendingImport_ = 0;
    pendingPull_ = false;
    insertDraft_ = false;
    newNoteWindow_ = false;
    noteSettingsOpen_ = false;
    lengthProposalSteps_ = 0;
    lengthProposalRevision_ = 0;
    lengthProposalError_ = LengthPreviewError::Ok;
#endif
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
    if (state_) state_->import_.reset();
#endif
#ifdef SEQTRAK_EDIT_SIMULATOR
    edit_.reset();
    session_.release(handle_);
#else
    deviceReader().setStatusWatch(false);
    (void)deviceReader().takeDeviceStopped();
    deviceReader().close();
#endif
  }
#ifndef SEQTRAK_EDIT_SIMULATOR
  // STOP SEQTRAK: poll the status only while that notice shows, and read again
  // once the device reports stopped. Writes, pastes and windows never poll.
  void serviceDeviceStop(bool playing) {
    auto& reader = deviceReader();
    bool busy = playing;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    busy = busy || hardwareApplying_ || hardwareDelta_ || hardwareConfirm_ || insertDraft_ ||
           newNoteWindow_ || noteSettingsOpen_ || lengthProposalSteps_ != 0;
    if (state_) {
      busy = busy || state_->pasteWriting_ || state_->pasteWaiting_ || state_->barPaste_ ||
             state_->import_;
    }
#endif
    reader.setStatusWatch(!busy && reader.status() == SessionState::Stale && reader.devicePlaying());
    if (!busy && reader.takeDeviceStopped()) pull();
  }
#endif
  const Snapshot* current() const {
#ifdef SEQTRAK_EDIT_SIMULATOR
    return session_.snapshot(handle_);
#else
    return deviceReader().view();
#endif
  }
  void tick(bool playing, uint32_t now = millis()) {
    (void)now;
    if (!open_ || !state_) return;
    if (!offered()) {
      close();
      return;
    }
#ifndef SEQTRAK_EDIT_SIMULATOR
    serviceDeviceStop(playing);
#else
    (void)playing;
#endif
#ifdef SEQTRAK_EDIT_SIMULATOR
    if (apply_) advance();
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    bool followEdit = false;
    if (playing || deviceReader().status() != SessionState::Ready ||
        deviceReader().editUnknown() || refreshPending_) {
      lengthProposalSteps_ = 0;
      lengthProposalShown_ = false;
    }
    if (playing) state_->wasPlaying_ = true;
    else if (state_->wasPlaying_) {
      state_->wasPlaying_ = false;
      if (!deviceReader().editUnknown())
        pendingPull_ = true;
    }
    if (state_->pasteWriting_) {
      serviceBarPaste(playing);
      return;
    }
    if (hardwareApplying_) {
      // Ready can precede the terminal result. Consume both in the same tick.
      if (!deviceReader().editFinished()) return;
      const DeviceField finishedField = hardwareField_;
      followEdit = deviceReader().editSucceeded() && finishedField != DeviceField::Delete && finishedField != DeviceField::Length;
      hardwareApplying_ = false;
      hardwareField_ = DeviceField::Gate;
      if (deviceReader().editSucceeded()) {
        refreshPending_ = false;
        if (finishedField != DeviceField::Delete && finishedField != DeviceField::Length) {
          syncInsertDefaultsFromRaw(state_->hardwareAfter_);
          if (finishedField == DeviceField::Gate || finishedField == DeviceField::Add) {
            rememberGateFromRaw(state_->hardwareAfter_);
          }
        }
      }
      hardwareDelta_ = 0;
      notice_ = deviceReader().editSucceeded() ? "VERIFIED" : deviceReader().editUnknown() ? "CHECK DEVICE" : "STALE";
    }
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    auto& reader = deviceReader();
    if (state_->barPaste_ && (!reader.view() || refreshPending_ ||
        reader.view()->revision != revision_ || reader.editUnknown())) {
      resetPaste();
      notice_ = "PREVIEW STALE";
    }
    if (pendingPull_ && !playing && !hardwareApplying_ && !reader.editUnknown()) {
      if (reader.status() != SessionState::Reading) {
        if (reader.request(part_)) {
          pendingPull_ = false;
          return;  // Do not adopt the previous part's still-published snapshot.
        }
      }
    }
    if (!reader.view() && reader.status()!=SessionState::Reading) {
      hardwareDelta_=0;
      hardwareConfirm_=calibrating_=false;
      insertDraft_=noteSettingsOpen_=false;
      newNoteWindow_=false;
      state_->import_.reset();
      if (hardwareField_>=DeviceField::Add) hardwareField_=DeviceField::Gate;
    }
    if (reader.editUnknown()) part_ = reader.unknownPart();
    else if (reader.takeRefresh()) refreshPending_=true;
    if (reader.editUnknown() || refreshPending_ ||
        (state_->linkGeneration && reader.usbGeneration() != state_->linkGeneration) ||
        (reader.status() != SessionState::Reading && !reader.view() && !pendingPull_))
      state_->link.position = -1;
#endif
    const auto* s = current();
    if (s && revision_ != s->revision) {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      if (originKnown_ && (s->project != calibrationProject_ || s->localPart != calibrationPart_)) {
        originKnown_ = false;
        origin_ = 0;
      }
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      if (calibrationGeneration_ != s->usbGeneration || calibrationSlot_ != s->slot) {
        originKnown_ = false;
        origin_ = 0;
      }
      calibrationGeneration_ = s->usbGeneration;
      calibrationSlot_ = s->slot;
      if (!originKnown_) restoreAlignment(*s);
      if (!originKnown_) {
        origin_ = 0;
        estimated_ = false;
        if (s->count) {
          const int first = s->raw[0][0]*128+s->raw[0][1];
          bool consistent = true, distinct = false;
          for (unsigned i=1; i<s->count; ++i) {
            const int t = s->raw[i][0]*128+s->raw[i][1];
            consistent &= (t-first)%120 == 0;
            distinct |= t != first;
          }
          if (consistent && distinct) { origin_ = first%120; estimated_ = true; }
        }
      }
#endif
      if (part_ != s->localPart) state_->link.position = -1;
      revision_ = s->revision;
      part_ = s->localPart;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      lengthProposalSteps_ = 0;
      lengthProposalRevision_ = 0;
      lengthProposalError_ = LengthPreviewError::Ok;
      // A fresh read after a reconnect can restore navigation on an identical
      // pattern. Never reuse calibration, a draft or an edit from the old USB session.
      const auto* disp = state_->displayed_.get();
      const bool same = disp && disp->project==s->project &&
          disp->slot==s->slot && disp->localPart==s->localPart &&
          (disp->usbGeneration==s->usbGeneration ||
           (disp->mode==s->mode && disp->steps==s->steps &&
            disp->count==s->count && disp->raw==s->raw));
      auto& focus = state_->focus_;
      const int oldStep=focus.step, oldIndex=focus.index;
      const auto oldTop=focus.top;
      const bool explicitChoice=focus.explicitChoice;
      const int oldRow=same ? focus.row(*disp) : 0;
      if (!same) rollView_.invalidate();
      focus.load(*s,origin_);
      if (same || followEdit) {
        focus.top=std::min<unsigned>(oldTop,s->count>5 ? s->count-5 : 0);
        int match=-1;
        if (followEdit || (same && oldIndex>=0 && oldIndex<disp->count)) {
          const auto& wanted=followEdit ? state_->hardwareAfter_ : disp->raw[oldIndex];
          for (unsigned i=0;i<s->count;++i) {
            const auto& n=s->raw[i];
            if (n==wanted) { match=int(i); break; }
            if (n[0]==wanted[0] && n[1]==wanted[1] && n[3]==wanted[3]) match=int(i);
          }
        }
        if (match>=0 || (list_ && s->count)) {
          focus.index=match>=0 ? match : focus.rows[std::min(oldRow,int(s->count)-1)];
          focus.selectRow(*s,0);
          focus.explicitChoice=followEdit || (match>=0 && explicitChoice);
        } else {
          focus.move(*s,oldStep-focus.step);
        }
      } else {
        restoreBookmark(*s);
      }
      applyLinkedPosition(*s);
      if (focus.index >= 0 && focus.index < s->count) {
        syncInsertDefaultsFromRaw(s->raw[focus.index]);
      }
      // Only draw this copy while USB owns the read buffers. Never edit it.
      if (!state_->displayed_) {
        GP_MARK_LIGHT(SeqtrakAlloc, 1);  // light: this path runs per frame
        state_->displayed_.reset(new (std::nothrow) Snapshot);
      }
      if (state_->displayed_) *state_->displayed_=*s;
      if (state_->interrupted_) showPasteReadback(*s);
#else
      rollView_.invalidate();
      state_->focus_.load(*s,origin_);
      applyLinkedPosition(*s);
#endif
    }
  }
  bool handle(UIEvent& e) {
    if (e.event_type == GROOVEPUTER_APPLICATION_EVENT) {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      if (e.app_event_type == GROOVEPUTER_APP_EVENT_CYCLE_GRID) return cycleNewNoteLength();
#endif
      return true;
    }
    if (e.event_type != GROOVEPUTER_KEY_DOWN) return true;
    if (!state_) return true;
    const bool esc = e.key == 27 || e.key == 8 || e.scancode == GROOVEPUTER_ESCAPE;
    const bool enter = e.key == '\n' || e.key == '\r';
    const int nav = UIInput::navCode(e);
    if (nav || (e.key >= '1' && e.key <= '3') || e.key == 'r' || e.key == 'R')
      state_->link.position = -1;
    const auto* s = current();
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (lengthProposalSteps_) {
      const bool lengthKey = !e.ctrl && !e.meta &&
          (e.key == 'l' || e.key == 'L' || e.scancode == GROOVEPUTER_L);
      if (esc) {
        lengthProposalSteps_ = 0;
        lengthProposalShown_ = false;
        notice_ = "LENGTH CANCELLED";
        return true;
      }
      if (enter) {
        if (e.alt || e.ctrl || e.meta || e.repeat || !lengthProposalShown_) return true;
      } else if (!lengthKey) {
        lengthProposalSteps_ = 0;
        lengthProposalShown_ = false;
      }
    }
    if (state_->pasteWriting_) {
      if (e.key == 27 || (e.scancode == GROOVEPUTER_ESCAPE && e.key != 8 && e.key != 127)) {
        state_->pasteStop_ = true;
        // A whole-melody write runs to its verified end; cancelling it could leave
        // the device unknown. A bar paste keeps the earlier cancel.
        if (state_->pasteWaiting_ && !state_->pasteReplace_ && !deviceReader().editFinished()) {
          deviceReader().cancelEdit();
        }
      }
      return true;
    }
    // Playback invalidates the authoritative snapshot. Keep the view open,
    // but defer all editor commands until both transports are stopped.
    if (engine_ && engine_->isPlaying()) {
      if (e.key == 27 || (e.scancode == GROOVEPUTER_ESCAPE && e.key != 8)) close();
      else notice_ = "STOP FIRST";
      return true;
    }
    if (deviceReader().editUnknown()) part_ = deviceReader().unknownPart();
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    const bool erase = e.key==8 || e.key==127;
    const int pitch = UIInput::melodyPitch(e,list_);
    if (barPreview()) {
      if (enter && !e.alt && !e.ctrl && !e.meta && !e.repeat) {
        if (!s || s->revision != revision_ || refreshPending_ || deviceReader().editUnknown()) {
          notice_ = "R READ FIRST"; return true;
        }
        if (state_->pasteReplace_) {
          // The base copy and the plan were made at preview; the revision check above
          // holds, and the write verifies every row again before each edit.
          if (!state_->pasteBase_ || !state_->pasteWhole_ || !state_->barPaste_ ||
              state_->pasteBase_->count != s->count) {
            notice_ = "PASTE STALE"; return true;
          }
          if (previewOnly(state_->pasteBaseCount_, state_->pasteGates_)) {
            notice_ = "PROTECTED / USE EMPTY BARS";
            return true;
          }
          if (state_->pasteTotal_ == 0) {
            // The melody already reads this way: nothing to write, nothing sent.
            resetPaste();
            notice_ = "NO CHANGE";
            return true;
          }
        } else {
          state_->pasteBaseCount_ = s->count;
        }
        state_->pasteIndex_ = 0;
        state_->pasteWriting_ = true;
        state_->pasteWaiting_ = false;
        state_->pasteStop_ = false;
        notice_ = "PASTE VERIFYING";
        return true;
      }
      const bool undo = e.ctrl && !e.alt && !e.meta &&
          (e.key == 'z' || e.key == 'Z' || e.key == 0x1a || e.scancode == GROOVEPUTER_Z);
      if (undo || e.key == 27 ||
          (e.scancode == GROOVEPUTER_ESCAPE && e.key != 8 && e.key != 127)) {
        if (undo && !state_->pasteReplace_) {
          state_->barPaste_->undo();
          notice_ = "UNDO PREVIEW CTRL Y REDO";
        } else {
          resetPaste();
          notice_ = "PREVIEW CANCELLED";
        }
      } else {
        notice_ = "ENTER WRITE ESC CANCEL";
      }
      return true;
    }
    const bool redoBar = e.ctrl && !e.alt && !e.meta &&
        (e.key == 'y' || e.key == 'Y' || e.key == 0x19 || e.scancode == GROOVEPUTER_Y);
    if (redoBar && state_->barPaste_) {
      if (!e.repeat && s && revision_ == s->revision && !refreshPending_ &&
          !deviceReader().editUnknown() && !hardwareApplying_ && !hardwareDelta_ &&
          !hardwareConfirm_ && !insertDraft_ && !noteSettingsOpen_ &&
          state_->barPaste_->redo()) {
        notice_ = "LOCAL PREVIEW CTRL Z UNDO";
      } else {
        notice_ = "REDO UNAVAILABLE";
      }
      return true;
    }
    const bool copyBar = e.ctrl && !e.alt && !e.meta &&
        (e.key == 'c' || e.key == 'C' || e.key == 0x03 || e.scancode == GROOVEPUTER_C);
    const bool pasteBar = e.ctrl && !e.alt && !e.meta &&
        (e.key == 'v' || e.key == 'V' || e.key == 0x16 || e.scancode == GROOVEPUTER_V);
    // Ctrl+Fn+C copies the whole melody; plain Ctrl+C (no Fn) stays the bar copy.
    const bool copyMelody = e.ctrl && !e.alt && e.meta &&
        (e.key == 'c' || e.key == 'C' || e.key == 0x03 || e.scancode == GROOVEPUTER_C);
    if (copyBar || pasteBar || copyMelody) {
      if (e.repeat) return true;
      if (!s || revision_ != s->revision || refreshPending_ || deviceReader().editUnknown()) {
        notice_ = "R READ FIRST"; return true;
      }
      if (hardwareApplying_ || hardwareDelta_ || hardwareConfirm_ || calibrating_ ||
          state_->import_ || pendingImport_ || insertDraft_ || noteSettingsOpen_) {
        notice_ = "FINISH EDIT FIRST"; return true;
      }
      const bool effectiveOriginKnown = originKnown_ || s->count == 0;
      const int32_t effectiveOrigin = originKnown_ ? origin_ : 0;
      if (!effectiveOriginKnown) { notice_ = "K ALIGN GRID FIRST"; return true; }
      const uint16_t targetBar = static_cast<uint16_t>(state_->focus_.step / 16);
      if (copyMelody) {
        const auto result = SharedMelodyBarClipboard::storeMelodyFromSeqtrak(
            *s, effectiveOrigin, effectiveOriginKnown);
        if (result != BarClipboardError::Ok) {
          if (result == BarClipboardError::NoMemory) {
            SharedMelodyBarClipboard::clear();
            state_->barClipboard_.reset();
          }
          notice_ = result == BarClipboardError::EmptyClipboard ? "MELODY EMPTY" : barErrorText(result);
          return true;
        }
        state_->barClipboard_.reset();
        std::snprintf(state_->problem_, sizeof(state_->problem_),
                      "COPIED MELODY %u BARS %u NOTES", unsigned(s->steps / 16), unsigned(s->count));
        notice_ = state_->problem_;
        return true;
      }
      if (copyBar) {
        GP_MARK(SeqtrakAlloc, 2);
        auto clipboard = std::unique_ptr<BarClipboard>(new (std::nothrow) BarClipboard);
        if (!clipboard) { notice_ = "NO MEMORY"; return true; }
        const auto result = clipboard->copy(*s, targetBar, effectiveOrigin, effectiveOriginKnown);
        if (result != BarClipboardError::Ok) { notice_ = barErrorText(result); return true; }
        const auto stored = SharedMelodyBarClipboard::storeFromSeqtrak(
            *s, targetBar, effectiveOrigin, effectiveOriginKnown);
        if (stored != BarClipboardError::Ok) {
          SharedMelodyBarClipboard::clear();
          state_->barClipboard_.reset();
          notice_ = barErrorText(stored);
          return true;
        }
        state_->barClipboard_ = std::move(clipboard);
        state_->nativeClipSeq_ = SharedMelodyBarClipboard::sequence();
        notice_ = "BAR COPIED";
      } else if (SharedMelodyBarClipboard::holdsMelody()) {
        previewWholeMelody(*s, effectiveOrigin, effectiveOriginKnown);
      } else {
        const bool tryNative =
            state_->barClipboard_ && state_->barClipboard_->valid() &&
            state_->nativeClipSeq_ == SharedMelodyBarClipboard::sequence();
        if (!tryNative && !SharedMelodyBarClipboard::hasBar()) {
          notice_ = "NO COPIED BAR";
          return true;
        }
        GP_MARK(SeqtrakAlloc, 3);
        auto preview = std::unique_ptr<BarPastePreview>(new (std::nothrow) BarPastePreview);
        if (!preview) { notice_ = "NO MEMORY"; return true; }
        BarClipboardError result = BarClipboardError::EmptyClipboard;
        if (tryNative) {
          result = preview->begin(*state_->barClipboard_, *s, targetBar,
                                  effectiveOrigin, effectiveOriginKnown);
        }
        if (!tryNative ||
            ((result == BarClipboardError::DifferentContext ||
              result == BarClipboardError::StaleRevision) &&
             SharedMelodyBarClipboard::hasBar())) {
          GP_MARK(SeqtrakAlloc, 4);
          auto candidate = std::unique_ptr<Snapshot>(new (std::nothrow) Snapshot);
          if (!candidate) { notice_ = "NO MEMORY"; return true; }
          result = SharedMelodyBarClipboard::previewPasteToSeqtrak(
              *s, targetBar, effectiveOrigin, effectiveOriginKnown, *candidate);
          if (result == BarClipboardError::Ok) preview->adopt(*candidate);
        }
        if (result != BarClipboardError::Ok || !preview->get()) {
          notice_ = barErrorText(result);
          return true;
        }
        resetPaste();
        state_->pasteOrigin_ = effectiveOrigin;
        state_->pasteTotal_ = static_cast<uint16_t>(preview->get()->count - s->count);
        state_->barPaste_ = std::move(preview);
        list_ = false;
        notice_ = "ENTER WRITE ESC CANCEL";
      }
      return true;
    }
    // ASCII Ctrl+C (0x03) shares the numeric code with GROOVEPUTER_LEFT (3),
    // so never treat raw 0x03 without a LEFT scancode as a bar jump.
    const bool ctrlArrowJump = !(e.key == 0x03 && e.scancode == GROOVEPUTER_NO_SCANCODE);
    if (e.ctrl && !e.alt && !e.meta && ctrlArrowJump && s && revision_==s->revision &&
        !hardwareApplying_ && !hardwareConfirm_ && !hardwareDelta_ && !calibrating_ && !state_->import_ &&
        !insertDraft_ && !noteSettingsOpen_ &&
        (nav==GROOVEPUTER_LEFT || nav==GROOVEPUTER_RIGHT)) {
      state_->focus_.wrapBar(*s,nav==GROOVEPUTER_RIGHT ? 1 : -1);
      if (list_ && state_->focus_.index<0) list_=false;
      if (state_->focus_.index >= 0 && state_->focus_.index < s->count) {
        syncInsertDefaultsFromRaw(s->raw[state_->focus_.index]);
      }
      notice_=nullptr;
      return true;
    }
    if (e.meta || (e.ctrl && !noteSettingsOpen_ && !newNoteWindowOpen())) return true;
#else
    if (e.ctrl || e.meta) return true;
#endif
    if (!offered()) {
      close();
      return true;
    }
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
    if (state_->import_) {
      if (esc)
        state_->import_.reset();
      else if (enter && s) {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        pendingImport_ = 2;
#else
        MelodyPromotion::SdFileSystem storage;
        // The control loop runs this transaction synchronously.
        auto result = SeqtrakImport::commit(*engine_, guard_, *state_->import_, *s, true, storage);
        notice_ = result == SeqtrakImport::Error::None ? "IMPORTED" : "IMPORT FAILED";
        state_->import_.reset();
#endif
      }
      return true;
    }
#endif
#ifdef SEQTRAK_EDIT_SIMULATOR
    if (apply_) {
      if (esc) {
        edit_->cancel();
        finish(false);
      }
      return true;
    }
    if (delta_) {
      if (esc) {
        edit_.emplace(session_);
        delta_ = 0;
        notice_ = "DRAFT CANCELLED";
        return true;
      }
      if (enter) {
        if (edit_->confirm()) apply_ = true;
        return true;
      }
      if (s && e.alt && (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT))
        adjust(*s, nav == GROOVEPUTER_RIGHT ? 1 : -1);
      return true;
    }
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (!s && !hardwareApplying_ &&
        (hardwareDelta_ || calibrating_ || hardwareConfirm_ || insertDraft_ || noteSettingsOpen_)) {
      hardwareDelta_=0;
      hardwareConfirm_=calibrating_=insertDraft_=noteSettingsOpen_=false;
      newNoteWindow_=false;
      hardwareField_=DeviceField::Gate;
      notice_="STALE";
      return true;
    }
    if (calibrating_) {
      if (esc) { calibrating_ = false; return true; }
      if (enter && s && calibrationRevision_ == s->revision) {
        origin_ = calibrationOrigin_;
        auto& focus = state_->focus_;
        const auto& anchor = s->raw[focus.index];
        anchorTick_ = anchor[0]*128 + anchor[1];
        anchorPitch_ = anchor[3];
        calibrationProject_ = s->project;
        calibrationPart_ = s->localPart;
        originKnown_ = true;
        calibrating_ = false;
        const int selected = focus.index;
        focus.load(*s, origin_);
        focus.index = selected;
        focus.selectRow(*s, 0);
        notice_ = "GRID ALIGNED";
      }
      return true;
    }
    if (hardwareApplying_) {
      if (esc) deviceReader().cancelEdit();
      return true;
    }
    if (noteSettingsOpen_) {
      return handleNoteSettings(e, s, esc, enter, nav);
    }
    if (insertDraft_) {
      return handleInsertDraft(e, s, esc, enter, nav);
    }
    if (hardwareConfirm_ || (hardwareDelta_ && enter)) {
      if (!s || s->revision!=revision_) {
        hardwareConfirm_=false;
        hardwareDelta_=0;
        hardwareField_=DeviceField::Gate;
        notice_="STALE";
        return true;
      }
      if (esc) { if (hardwareField_ >= DeviceField::Add) { hardwareDelta_=0; hardwareField_=DeviceField::Gate; } hardwareConfirm_ = false; return true; }
      if (enter && s) {
        hardwareConfirm_ = false;
        if (deviceReader().applyEdit(s->revision, draftIndex_,
                                     hardwareField_, hardwareDelta_, origin_, {}, hardwareUnit_)) {
          hardwareApplying_ = true;
        } else {
          hardwareConfirm_=hardwareField_>=DeviceField::Add;
          notice_ = "BUSY";
        }
      }
      return true;
    }
    if (hardwareDelta_) {
      if (esc) {
        hardwareField_ = DeviceField::Gate;
        hardwareDelta_ = 0;
        if (s && state_->focus_.index >= 0 && state_->focus_.index < s->count) {
          syncInsertDefaultsFromRaw(s->raw[state_->focus_.index]);
        }
        notice_ = "DRAFT CANCELLED";
        return true;
      }

      if (!e.alt && (e.key == 'q' || e.key == 'Q' || e.scancode == GROOVEPUTER_Q)) {
        if (s && state_->focus_.index >= 0 && hardwareField_ < DeviceField::Add) {
          requestAuditionNote(state_->hardwareAfter_[3], state_->hardwareAfter_[4]);
        }
        return true;
      }
      if (s && pitch) {
        if (hardwareField_ == DeviceField::Pitch) {
          adjustHardware(*s, pitch);
        } else {
          notice_ = "ENT WRITE / ESC CANCEL";
          UI::showToast(notice_, 900);
        }
      } else if (s && e.alt && (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT)) {
        if (hardwareField_ == DeviceField::Gate) {
          adjustHardware(*s, nav == GROOVEPUTER_RIGHT ? 1 : -1);
        } else {
          notice_ = "ENT WRITE / ESC CANCEL";
          UI::showToast(notice_, 900);
        }
      }
      return true;
    }
#endif
    if (esc
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        && !erase
#endif
        ) {
      close();
      return true;
    }
    if (!e.alt && ((enter && !s
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
                    && deviceReader().editUnknown()
#endif
                    ) || e.key=='r' || e.key=='R')) {
      pull();
      return true;
    }
    if (!e.alt && e.key >= '1' && e.key <= '3') {
#ifndef SEQTRAK_EDIT_SIMULATOR
      if (deviceReader().status() == SessionState::Reading) { notice_ = "BUSY"; return true; }
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      if (deviceReader().editUnknown() && e.key - '1' != part_) {
        notice_ = "CHECK AFFECTED PART";
        return true;
      }
      saveBookmark();
#endif
      part_ = e.key - '1';
      rememberedPart_[ownerVoice_] = part_;
      pull();
      return true;
    }
    if (!s || revision_ != s->revision) {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      // The last snapshot is navigable, but never an authority for edits/imports.
      const auto* old=state_->displayed_.get();
      if (old && old->localPart==part_ && !deviceReader().editUnknown() && !e.alt) {
        auto& focus = state_->focus_;
        if ((e.key=='v' || e.key=='V') && calibrated_) {
          list_=!list_;
          if (list_ && (focus.index < 0 || focus.step != focus.stepFor(*old, focus.index)))
            focus.selectRow(*old,0);
        } else if (list_ && (nav==GROOVEPUTER_UP || nav==GROOVEPUTER_DOWN))
          focus.selectRow(*old,nav==GROOVEPUTER_UP ? -1 : 1);
        else if (!list_ && (nav==GROOVEPUTER_LEFT || nav==GROOVEPUTER_RIGHT))
          focus.wrapStep(*old,nav==GROOVEPUTER_LEFT ? -1 : 1);
      }
#endif
      return true;
    }
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
    if (!e.alt && (e.key == 'i' || e.key == 'I')) {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      pendingImport_ = 1;
#else
      previewImport(*s);
#endif
      return true;
    }
#endif
#ifdef SEQTRAK_EDIT_SIMULATOR
    if (e.alt && (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT)) {
      adjust(*s, nav == GROOVEPUTER_RIGHT ? 1 : -1);
      return true;
    }
    if (e.key == 'f' || e.key == 'F') {
      field_ = EditField((unsigned(field_) + 1) % 3);
      notice_ = nullptr;
      return true;
    }
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (!e.alt && !e.ctrl && !e.meta &&
        (e.key == 'g' || e.key == 'G' || e.scancode == GROOVEPUTER_G)) {
      gateStepTicks_ = gateStepTicks_ == 120 ? 10 : gateStepTicks_ == 10 ? 1 : 120;
      notice_ = gateStepTicks_ == 1 ? "GATE STEP 1 TICK" :
          gateStepTicks_ == 10 ? "GATE STEP 10 TICKS" : "GATE STEP 120 TICKS";
      return true;
    }
    if (lengthProposalSteps_ && lengthProposalRevision_ == s->revision && enter && !e.alt && !e.ctrl) {
      if (lengthProposalError_ != LengthPreviewError::Ok) {
        notice_ = lengthProposalError_ == LengthPreviewError::NoteOutsidePattern ?
            "NOTE OUTSIDE LENGTH" : "INVALID PATTERN";
        return true;
      }
      if (!originKnown_ && s->count) { notice_ = "K ALIGN GRID FIRST"; return true; }
      if (lengthProposalSteps_ == s->steps) { lengthProposalSteps_ = 0; notice_ = "LENGTH UNCHANGED"; return true; }
      if (deviceReader().applyEdit(s->revision, 0, DeviceField::Length,
                                   lengthProposalSteps_, origin_)) {
        hardwareApplying_ = true;
        hardwareField_ = DeviceField::Length;
        lengthProposalSteps_ = 0;
        notice_ = "VERIFY LENGTH";
      } else notice_ = "BUSY OR STALE";
      return true;
    }
    if (!e.ctrl && !e.meta && (e.key == 'l' || e.key == 'L' || e.scancode == GROOVEPUTER_L)) {
      const uint16_t currentProposal = lengthProposalRevision_ == s->revision &&
          lengthProposalSteps_ ? lengthProposalSteps_ : s->steps;
      lengthProposalSteps_ = nextLengthPreset(currentProposal, e.alt ? -1 : 1);
      lengthProposalShown_ = false;
      lengthProposalRevision_ = s->revision;
      lengthProposalError_ = previewPatternLength(*s, lengthProposalSteps_, origin_, &lengthImpact_);
      notice_ = nullptr;
      return true;
    }
    if (!e.alt && !e.ctrl && !e.meta &&
        (e.key == 'j' || e.key == 'J' || e.scancode == GROOVEPUTER_J)) {
      rollZoomBars_ = rollZoomBars_ == 1 ? 2 : rollZoomBars_ == 2 ? 4 : 1;
      notice_ = nullptr;
      return true;
    }
    if (pitch) {
      hardwareField_ = DeviceField::Pitch;
      adjustHardware(*s, pitch);
      if (hardwareDelta_ == 0) hardwareField_ = DeviceField::Gate;
      return true;
    }
    if (enter ||
        (!e.alt && (erase || e.key=='d' || e.key=='D'))) {
      const bool fresh = enter;
      const bool remove = erase;
      auto& focus = state_->focus_;
      int pos=0;
      if (fresh && e.alt && !e.ctrl && !e.meta && focus.chord(*s,pos)>0) {
        // An occupied step: Alt+Enter opens NEW NOTE (same window as Alt+E on an
        // empty step), prefilled from the focused note or the cell's first note.
        // Nothing is sent until Enter in the window.
        if (e.repeat) return true;
        if (!list_ && focus.index >= 0 &&
            PhraseNotesView::event(*s, focus.index, origin_).start >=
                int32_t(s->steps) * PhraseNotesView::cell) {
          notice_ = "SELECT IN LIST"; return true;
        }
        if (!list_ && focus.index < 0 && sustainedNotes(*s, false) > 1) {
          notice_ = "C SELECT NOTE"; return true;
        }
        int source = focus.index;
        for (int r = 0; source < 0 && r < int(s->count); ++r) {
          const int i = focus.rows[r];
          if (PhraseNotesView::event(*s, i, origin_).start >=
              int32_t(s->steps) * PhraseNotesView::cell) continue;
          if (focus.stepFor(*s, i) == focus.step) source = i;
        }
        if (source < 0) { notice_ = "NO NOTE AT CURSOR"; return true; }
        const auto& raw = s->raw[source];
        auto& draftData = state_->insertDraftData_;
        draftData = part_ < 4 ? state_->insertDefaults_[part_] : InsertDefaults{};
        draftData.pitch = std::min<uint8_t>(raw[3], 127);
        draftData.velocity = std::clamp<uint8_t>(raw[4], 1, 127);
        draftData.gate = static_cast<uint16_t>(
            std::clamp(int(raw[6]) * 128 + int(raw[7]), 1, 16383));
        insertDraft_ = true;
        newNoteWindow_ = true;
        insertDraftStep_ = focus.step;
        noteSettingsField_ = 0;
        notice_ = nullptr;
        return true;
      }
      if (fresh && !e.alt && focus.chord(*s,pos)>0) {
        notice_="ALT+ENTER ADD CHORD"; return true;
      }
      if (!fresh && !list_ && focus.index >= 0 &&
          PhraseNotesView::event(*s, focus.index, origin_).start >=
              int32_t(s->steps) * PhraseNotesView::cell) {
        notice_ = "SELECT IN LIST"; return true;
      }
      if (!fresh && !list_ && focus.index < 0) {
        const int sustained = sustainedNotes(*s, false);
        if (sustained > 1) { notice_ = "C SELECT NOTE"; return true; }
      }
      if (!fresh && focus.index < 0) {
        notice_ = "NO NOTE AT CURSOR"; return true;
      }
      if (!fresh && !list_ && !focus.explicitChoice && focus.chord(*s,pos)>1) {
        notice_ = "C SELECT NOTE"; return true;
      }
      const auto op = remove ? DeviceField::Delete : DeviceField::Add;
      draftIndex_ = fresh ? s->count : uint8_t(focus.index);
      const int delta = fresh ? focus.step+1 : remove ? 1 :
          (s->raw[draftIndex_][6]*128+s->raw[draftIndex_][7]+119)/120;
      const InsertDefaults insertCfg =
          (fresh && part_ < 4) ? state_->insertDefaults_[part_] : InsertDefaults{};
      const auto err = DeviceEdit::previewDetailed(*s, draftIndex_, op, delta, state_->hardwareAfter_, origin_, insertCfg);
      if (err != PreviewError::Ok) {
        notice_ = fresh ? insertErrorText(err) : previewErrorText(err); return true;
      }
      hardwareField_=op;
      hardwareDelta_=delta;
      notice_=nullptr;
      if (fresh) {
        if (deviceReader().applyEdit(s->revision, draftIndex_, op, delta, origin_, insertCfg))
          hardwareApplying_=true;
        else { hardwareDelta_=0; hardwareField_=DeviceField::Gate; notice_="BUSY"; }
      } else hardwareConfirm_=true;
      return true;
    }
    if (!e.alt && (e.key == 'n' || e.key == 'N' || e.scancode == GROOVEPUTER_N)) {
      insertDraft_ = true;
      newNoteWindow_ = false;
      insertDraftStep_ = state_->focus_.step;
      state_->insertDraftData_ = part_ < 4 ? state_->insertDefaults_[part_] : InsertDefaults{};
      notice_ = nullptr;
      return true;
    }
    if (!e.alt && (e.key == 'm' || e.key == 'M' || e.scancode == GROOVEPUTER_M)) {
      keyLock_ = !keyLock_;
      rollView_.invalidate();
      notice_ = keyLock_ ? "KEY LOCK" : "CHROMATIC";
      return true;
    }
    if (!e.alt && (e.key == 'q' || e.key == 'Q' || e.scancode == GROOVEPUTER_Q)) {
      if (state_->focus_.index >= 0) {
        const auto& raw = s->raw[state_->focus_.index];
        requestAuditionNote(raw[3], raw[4]);
        notice_ = nullptr;
      } else {
        notice_ = "NO NOTE";
      }
      return true;
    }
    if (e.alt && (e.key == 'e' || e.key == 'E' || e.scancode == GROOVEPUTER_E)) {
      auto& focus = state_->focus_;
      if (!list_ && focus.index >= 0 &&
          PhraseNotesView::event(*s, focus.index, origin_).start >=
              int32_t(s->steps) * PhraseNotesView::cell) {
        notice_ = "SELECT IN LIST"; return true;
      }
      if (!list_ && focus.index < 0 && sustainedNotes(*s, false) > 1) {
        notice_ = "C SELECT NOTE"; return true;
      }
      if (focus.index < 0) {
        // An empty step (or the one sustained note covering it) opens NEW NOTE.
        insertDraft_ = true;
        newNoteWindow_ = true;
        insertDraftStep_ = focus.step;
        state_->insertDraftData_ = part_ < 4 ? state_->insertDefaults_[part_] : InsertDefaults{};
        noteSettingsField_ = 0;
        notice_ = nullptr;
        return true;
      }
      int position = 0;
      if (focus.chord(*s, position) > 1 && !focus.explicitChoice && !list_) {
        notice_ = "C SELECT NOTE"; return true;
      }
      noteSettingsOpen_ = true;
      noteSettingsField_ = 0;
      notice_ = nullptr;
      return true;
    }
    if (!e.alt && (e.key == 'k' || e.key == 'K')) {
      if (state_->focus_.index < 0) { notice_ = "NO NOTE"; return true; }
      const auto& raw = s->raw[state_->focus_.index];
      calibrationOrigin_ = (raw[0] * 128 + raw[1]) % 120;
      calibrationRevision_ = s->revision;
      calibrating_ = true;
      return true;
    }
    if (e.alt && (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT)) {
      hardwareField_ = DeviceField::Gate;
      adjustHardware(*s, nav == GROOVEPUTER_RIGHT ? 1 : -1);
      return true;
    }
#endif
    if (e.alt && !list_ && (nav==GROOVEPUTER_UP || nav==GROOVEPUTER_DOWN)) {
      rollView_.scroll += nav==GROOVEPUTER_UP ? 1 : -1;
      return true;
    }
    if (e.alt) return true;
    notice_ = nullptr;
    using UIInput::MelodyNav;
    const auto command = UIInput::melodyNav(e, list_);
    if (command == MelodyNav::ToggleView && calibrated_) {
      list_ = !list_;
      if (list_ && (state_->focus_.index < 0 || state_->focus_.step != state_->focus_.stepFor(*s, state_->focus_.index)))
        state_->focus_.selectRow(*s, 0);
    } else if (command == MelodyNav::NextChordNote) {
      int position;
      const int count = state_->focus_.chord(*s, position);
      if (!list_ && count == 0) {
        sustainedNotes(*s, true);
      } else if (count > 1 && state_->focus_.index >= 0 && !state_->focus_.explicitChoice) {
        // The displayed first chord note is selected by the first press.
        // Subsequent presses move through the other notes.
        state_->focus_.explicitChoice = true;
      } else {
        state_->focus_.chord(*s, position, true);
      }
    } else if (command == MelodyNav::Previous || command == MelodyNav::Next) {
      const int delta = command == MelodyNav::Previous ? -1 : 1;
      if (list_) state_->focus_.selectRow(*s, delta);
      else state_->focus_.wrapStep(*s, delta);
    }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (state_->focus_.index >= 0 && state_->focus_.index < s->count) {
      syncInsertDefaultsFromRaw(s->raw[state_->focus_.index]);
    }
#endif
    return true;
  }
  // Called by the control loop after releasing its outer audio mutation gate.
  void serviceImport() {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (!pendingImport_) return;
    const int action = pendingImport_;
    pendingImport_ = 0;
    const auto* s = current();
    if (!open_ || !state_ || !s || revision_ != s->revision) {
      if (state_) state_->import_.reset();
      notice_ = "STALE";
      return;
    }
    GP_MARK(SeqtrakImport, 1);
    if (action == 1) { previewImport(*s); return; }
    if (!state_->import_) return;
    MelodyPromotion::SdFileSystem storage;
    GP_MARK(SeqtrakImport, 2);
    const auto result = SeqtrakImport::commit(*engine_, guard_, *state_->import_, *s, true, storage);
    notice_ = result == SeqtrakImport::Error::None ? "IMPORTED" : "IMPORT FAILED";
    state_->import_.reset();
#endif
  }
  void draw(IGfx& gfx);

 private:
  template <class NoteAt>
  SeqtrakRollPitchMap::Result makeRollPitchMap(const Snapshot& snapshot,
                                               int activeStep, int anchor,
                                               bool pinAnchor, int targetId, NoteAt noteAt) {
    int zoomBars = 1;
    const bool* mask = nullptr;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    bool scaleMask[128]{};
    zoomBars = rollZoomBars_;
    if (keyLock_ && engine_) {
      const auto& gen = engine_->sceneManager().currentScene().generatorParams;
      if (gen.scale != GroovePuterRhythm::kScaleChromatic) {
        const auto root = ProjectKey::pitchClass(gen.scaleRoot);
        const auto scale = static_cast<ProjectKey::ScaleTypeValue>(gen.scale);
        for (int p = 0; p < 128; ++p) scaleMask[p] = ProjectKey::inScale(p, root, scale);
        mask = scaleMask;
      }
    }
#endif
    if (linkedRollVisible())
      return MelodyRollPitchMap::build(snapshot.count, snapshot.steps, zoomBars,
          activeStep, state_->focus_.step, anchor, pinAnchor, targetId, rollView_, mask, noteAt);
    return SeqtrakRollPitchMap::build<SeqtrakRollPitchMap::kVisibleRows>(snapshot.count, snapshot.steps, zoomBars,
        activeStep, state_->focus_.step, anchor, pinAnchor, targetId, rollView_, mask, noteAt);
  }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  static const char* barErrorText(BarClipboardError error) {
    switch (error) {
      case BarClipboardError::InvalidOrigin: return "K ALIGN GRID FIRST";
      case BarClipboardError::IncompleteBar: return "INCOMPLETE BAR";
      case BarClipboardError::CrossingBoundary: return "NOTE CROSSES BAR";
      case BarClipboardError::DifferentContext: return "DIFFERENT PATTERN";
      case BarClipboardError::StaleRevision: return "R READ FIRST";
      case BarClipboardError::DestinationOccupied: return "BAR NOT EMPTY";
      case BarClipboardError::TooManyNotes: return "MAX 127 NOTES";
      case BarClipboardError::EmptyClipboard: return "NO COPIED BAR";
      case BarClipboardError::OutOfRange: return "OUT OF RANGE";
      case BarClipboardError::InvalidPattern: return "INVALID PATTERN";
      case BarClipboardError::MelodyLength: return "MELODY: 1/2/4/8 BARS ONLY";
      case BarClipboardError::NoMemory: return "NO MEMORY";
      case BarClipboardError::GateCrossesLoop: return "NOTE PAST LOOP END";
      case BarClipboardError::Ok: return "";
    }
    return "BAR ERROR";
  }
#endif
  // Select notes sounding at the beginning of an empty grid cell. Onsets in
  // the cell keep precedence, so inserting notes in empty cells still works.
  int sustainedNotes(const Snapshot& snapshot, bool cycle) {
    auto& focus = state_->focus_;
    if (focus.unmatchedLink && !cycle) return 0;
    const int anchor = focus.index < 0 ? 60 : snapshot.raw[focus.index][3];
    auto noteAt = [&](unsigned i) { return PhraseNotesView::event(snapshot, i, origin_); };
    const auto map = makeRollPitchMap(snapshot, focus.step, anchor, focus.index >= 0, focus.index, noteAt).map;
    uint8_t matches[128]{};
    int count = 0;
    int selected = -1;
    for (unsigned i = 0; i < snapshot.count; ++i) {
      const auto& note = snapshot.raw[i];
      if (map.rowFor(note[3]) < 0 ||
          !visibleSustainAtStep(snapshot, i, origin_, focus.step)) continue;
      int at = count++;
      while (at && snapshot.raw[matches[at-1]][3] > note[3]) {
        matches[at] = matches[at-1];
        --at;
      }
      matches[at] = static_cast<uint8_t>(i);
    }
    for (int i = 0; i < count; ++i)
      if (matches[i] == focus.index) selected = i;
    if (cycle && count) {
      focus.unmatchedLink = false;
      focus.index = matches[(selected + 1) % count];
      focus.explicitChoice = true;
    } else if (!cycle && count == 1 && focus.index < 0) {
      focus.index = matches[0];
    }
    return count;
  }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  struct Bookmark {
    uint32_t generation{};
    uint16_t tick{}, step{}, anchorTick{};
    uint8_t anchorPitch{}, steps{};
    bool aligned{};
    uint8_t project{}, slot{}, pitch{}, top{};
    bool valid{}, list{}, selected{}, explicitChoice{};
  };
  static_assert(sizeof(Bookmark) * 6 <= 200, "SEQTRAK bookmarks must stay small");

  void saveBookmark() {
    if (!state_) return;
    const auto* s = current();
    if (!s || s->revision != revision_) s=state_->displayed_.get();
    if (!s || s->localPart != part_ || part_ >= 4) return;
    auto& b = state_->bookmarks_[ownerVoice_][part_];
    const auto& focus = state_->focus_;
    b.generation=s->usbGeneration; b.project=s->project; b.slot=s->slot;
    b.aligned = originKnown_;
    b.anchorTick = anchorTick_;
    b.anchorPitch = anchorPitch_;
    b.steps = uint8_t(s->steps);
    b.step=focus.step; b.top=focus.top;
    b.list=list_; b.explicitChoice=focus.explicitChoice;
    b.selected=focus.index>=0 && focus.index<s->count;
    if (b.selected) {
      const auto& n=s->raw[focus.index];
      b.tick=n[0]*128+n[1]; b.pitch=n[3];
    }
    b.valid=true;
  }
  // A bookmarked step must refer to the same raw time after visiting Drums.
  // Recover a manual grid only if the exact calibration note still exists.
  void restoreAlignment(const Snapshot& s) {
    if (!state_ || s.localPart >= 4) return;
    const auto& b = state_->bookmarks_[ownerVoice_][s.localPart];
    if (!b.valid || !b.aligned || b.project!=s.project || b.slot!=s.slot ||
        b.steps!=s.steps || b.generation!=s.usbGeneration) return;
    for (unsigned i=0; i<s.count; ++i) {
      const auto& n = s.raw[i];
      if (n[0]*128+n[1]!=b.anchorTick || n[3]!=b.anchorPitch) continue;
      calibrationProject_ = s.project;
      calibrationPart_ = s.localPart;
      anchorTick_ = b.anchorTick;
      anchorPitch_ = b.anchorPitch;
      origin_ = anchorTick_ % 120;
      originKnown_ = true;
      return;
    }
  }
  void restoreBookmark(const Snapshot& s) {
    if (!state_ || s.localPart >= 4) return;
    const auto& b=state_->bookmarks_[ownerVoice_][s.localPart];
    if (!b.valid || b.project!=s.project || b.slot!=s.slot || b.generation!=s.usbGeneration) return;
    auto& focus = state_->focus_;
    list_=b.list && calibrated_;
    rollView_.invalidate();
    focus.top=std::min<unsigned>(b.top,s.count>5 ? s.count-5 : 0);
    focus.move(s, int(b.step)-focus.step);
    // Keep the step, but respect a note added there since the last visit.
    if (!b.selected) return;
    for (unsigned i=0;i<s.count;++i) {
      const auto& n=s.raw[i];
      if (n[0]*128+n[1]==b.tick && n[3]==b.pitch) {
        focus.index=i;
        focus.step=focus.stepFor(s,i);
        focus.explicitChoice=b.explicitChoice;
        return;
      }
    }
  }
#endif
  void applyLinkedPosition(const Snapshot& s) {
    const auto target = state_->link;
    state_->link.position = -1;
    if (target.position < 0 || !s.steps ||
        (state_->linkGeneration && s.usbGeneration != state_->linkGeneration)) return;
    auto& focus = state_->focus_;
    focus.move(s, target.step() - focus.step);
    if (target.step() >= s.steps) UI::showToast("END OF PART", 1200);
    // A pitched origin must not arm another note in the same time cell.
    if (target.pitch >= 0) {
      focus.index = -1;
      for (int i = 0; i < s.count; ++i) {
        const auto note = PhraseNotesView::event(s, i, focus.origin);
        if (note.pitch == target.pitch && note.start == target.position) {
          focus.index = i;
          focus.explicitChoice = true;
          break;
        }
      }
    }
    focus.unmatchedLink = target.pitch >= 0 && focus.index < 0;
    list_ = target.view == GroovePuterUi::EditorView::List && focus.index >= 0;
    focus.top = PhraseNotesView::scroll(0, focus.row(s), s.count);
    rollView_.invalidate();
  }
  void pull() {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    saveBookmark();
    refreshPending_=false;
    insertDraft_=false;
    newNoteWindow_=false;
    noteSettingsOpen_=false;
    lengthProposalSteps_=0;
    lengthProposalRevision_=0;
    lengthProposalError_=LengthPreviewError::Ok;
#endif
    revision_ = 0;
    notice_ = nullptr;
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
    if (state_) state_->import_.reset();
#endif
#ifdef SEQTRAK_EDIT_SIMULATOR
    edit_.reset();
    session_.release(handle_);
    handle_ = device_.pull(session_, part_);
    edit_.emplace(session_);
    delta_ = 0;
    apply_ = false;
#else
    if (deviceReader().status() != SessionState::Reading) {
      if (!deviceReader().request(part_)) notice_ = "BUSY";
    }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    else pendingPull_ = true;
#endif
#endif
    tick(false);
  }
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
  void previewImport(const Snapshot& s) {
    using namespace GroovePuterMaterial;
    if (GroovePuterMidi::externalClockOwnsTransport()) {
      notice_ = "DISABLE MIDI FOLLOW";
      return;
    }
    if (!s.count) {
      notice_ = "EMPTY";
      return;
    }
    const int page = engine_->currentPageIndex();
    const int slot = songPatternFromPageBankIndex(page, engine_->current303BankIndex(voice_),
                                                  engine_->display303LocalPatternIndex(voice_));
    const MaterialAddress address{uint8_t(voice_), uint8_t(slot)};
    if (slot < 0 || slot > 255 || !materialAddressIsResident(address, page)) {
      notice_ = "NO MATERIAL";
      return;
    }
    const MaterialReference authority{address, residentId(engine_->sceneManager().currentScene(),
                                                          voice_, residentSlotFor(address))};
    GP_MARK(SeqtrakAlloc, 6);
    state_->import_.reset(new (std::nothrow) SeqtrakImport::Preview());
    if (!state_->import_) { notice_ = "NO MEMORY"; return; }
    const auto result =
        SeqtrakImport::preview(*engine_, guard_, voice_, s,
#ifdef SEQTRAK_EDIT_SIMULATOR
                               true,
#else
                               originKnown_,
#endif
                               origin_, authority, *state_->import_);
    if (result != SeqtrakImport::Error::None) {
      using Error = SeqtrakImport::Error;
      notice_ = result == Error::NoSlot             ? "NO FREE SLOT"
                : result == Error::InvalidAuthority ? "NO MATERIAL"
                : result == Error::InvalidLength    ? "UNSUPPORTED LENGTH"
                : result == Error::UnknownOrigin    ? "K ALIGN GRID FIRST"
                                                    : "IMPORT BLOCKED";
      if (state_->import_->eventIndex != 0xffff) {
        std::snprintf(state_->problem_, sizeof(state_->problem_), "CHECK NOTE %u: %s",
                      unsigned(state_->import_->eventIndex) + 1,
                      result == Error::Inexact ? "TIMING" : "INVALID");
        notice_ = state_->problem_;
      }
      state_->import_.reset();
    }
  }
  AudioGuard guard_{};
  int voice_{};
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  int pendingImport_{};
  bool pendingPull_{};
#endif
#endif
#ifdef SEQTRAK_EDIT_SIMULATOR
  void adjust(const Snapshot& s, int direction) {
    int position;
    auto& focus = state_->focus_;
    if (focus.index < 0) {
      notice_ = "NO NOTE";
      return;
    }
    if (focus.chord(s, position) > 1 && !focus.explicitChoice && !list_) {
      notice_ = "C SELECT NOTE";
      return;
    }
    EditCapabilities caps{};
    caps.enabled[part_][unsigned(field_)] = true;
    caps.overlapDifferentPitches = true;
    const EventRef ref{s.sessionId, s.revision, uint8_t(focus.index)};
    if (!edit_->stage(handle_, ref, field_, delta_ + direction, caps, device_.context(part_))) {
      notice_ = "LIMIT OR OVERLAP";
      return;
    }
    delta_ += direction;
    notice_ = nullptr;
  }
  void finish(bool ok) {
    apply_ = false;
    delta_ = 0;
    notice_ = ok ? "VERIFIED" : edit_->state() == EditState::Unknown ? "CHECK DEVICE" : "STALE";
    if (!ok) session_.release(handle_);
    edit_.emplace(session_);
  }
  void advance() {
    const auto h = device_.pull(session_, part_);
    const auto c = device_.context(part_);
    if (edit_->state() == EditState::Checking) {
      const bool valid = edit_->checkSnapshot(h, c);
      session_.release(h);
      if (!valid || !device_.apply(*edit_, part_, state_->focus_.index)) {
        edit_->fail();
        finish(false);
      }
    } else {
      if (!edit_->verifySnapshot(h, c)) {
        session_.release(h);
        finish(false);
        return;
      }
      session_.release(handle_);
      handle_ = h;
      auto& focus = state_->focus_;
      const int selected = focus.index;
      const auto& s = *current();
      revision_ = s.revision;
      focus.load(s, origin_);
      focus.index = selected;
      focus.selectRow(s, 0);
      finish(true);
    }
  }
  SimulatedDevice device_;
  Session session_;
  SnapshotHandle handle_{};
  std::optional<EditSimulator> edit_;
  EditField field_{EditField::Gate};
  int delta_{};
  bool apply_{};
  static constexpr bool calibrated_ = true;
  static constexpr int origin_ = 60;
#else
  // Roll uses raw time until the synth origin has been measured on hardware.
  static constexpr bool calibrated_ = true;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  int origin_ = 0;
  bool refreshPending_{};
  bool estimated_{};
  uint32_t calibrationGeneration_{};
  uint8_t calibrationSlot_{};
  uint16_t anchorTick_{};
  uint8_t anchorPitch_{};
  int calibrationOrigin_{};
  uint32_t calibrationRevision_{};
  uint8_t calibrationProject_{}, calibrationPart_{};
  bool originKnown_{}, calibrating_{};
#else
  static constexpr int origin_ = 0;
#endif
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  // Aa cycles the length of the next insert: 1/32 1/16 1/8 1/4 1/2 1 BAR.
  // A length between two steps goes to the next larger one; above 1 BAR it wraps to 1/32.
  static constexpr uint16_t nextNewNoteLength(uint16_t current) {
    constexpr uint16_t kLengths[6] = {60, 120, 240, 480, 960, 1920};
    for (const uint16_t value : kLengths)
      if (value > current) return value;
    return kLengths[0];
  }
  // Short label for the Roll, or nullptr for a length that is not in the cycle.
  static const char* newNoteLengthName(uint16_t ticks) {
    switch (ticks) {
      case 60: return "1/32";
      case 120: return "1/16";
      case 240: return "1/8";
      case 480: return "1/4";
      case 960: return "1/2";
      case 1920: return "1 BAR";
      default: return nullptr;
    }
  }
  static const char* insertErrorText(PreviewError err) {
    return err == PreviewError::EndOfCycle ? "END OF LOOP: Aa LENGTH" : previewErrorText(err);
  }
  // Aa changes only the next insert length (and an open NEW draft). It never
  // edits a note and never sends anything to the device.
  bool cycleNewNoteLength() {
    if (!state_ || part_ >= 4 || !open_) return true;
    if (hardwareApplying_ || hardwareDelta_ || hardwareConfirm_ || calibrating_ ||
        state_->import_ || pendingImport_ || barPreview() || state_->pasteWriting_) {
      return true;
    }
    const uint16_t base = insertDraft_ ? state_->insertDraftData_.gate
                                       : state_->insertDefaults_[part_].gate;
    const uint16_t next = nextNewNoteLength(base);
    state_->insertDefaults_[part_].gate = next;
    if (insertDraft_) state_->insertDraftData_.gate = next;
    switch (next) {
      case 60: notice_ = "NEW NOTE 1/32"; break;
      case 120: notice_ = "NEW NOTE 1/16"; break;
      case 240: notice_ = "NEW NOTE 1/8"; break;
      case 480: notice_ = "NEW NOTE 1/4"; break;
      case 960: notice_ = "NEW NOTE 1/2"; break;
      default: notice_ = "NEW NOTE 1 BAR"; break;
    }
    return true;
  }
  static const char* previewErrorText(PreviewError err) {
    switch (err) {
      case PreviewError::MaxNotes: return "MAX 127 NOTES";
      case PreviewError::EndOfCycle: return "END OF LOOP";
      case PreviewError::OutOfBounds: return "OUT OF RANGE";
      case PreviewError::SamePitchOverlap: return "SAME NOTE OVERLAP";
      case PreviewError::DifferentPitchOverlap: return "NOTE OVERLAP";
      case PreviewError::ValueRange: return "VALUE LIMIT";
      default: return "LIMIT OR OVERLAP";
    }
  }
  // Focus, moves and pitch/velocity edits remember pitch and velocity only.
  // The remembered gate (the length of the next insert) changes only through
  // rememberGateFromRaw(), on an explicit and verified gate edit or insert.
  void syncInsertDefaultsFromRaw(const std::array<uint8_t, 8>& raw) {
    if (!state_ || part_ >= 4) return;
    state_->insertDefaults_[part_].pitch = std::min<uint8_t>(raw[3], 127);
    state_->insertDefaults_[part_].velocity = std::clamp<uint8_t>(raw[4], 1, 127);
  }
  void rememberGateFromRaw(const std::array<uint8_t, 8>& raw) {
    if (!state_ || part_ >= 4) return;
    const int gate = int(raw[6]) * 128 + int(raw[7]);
    state_->insertDefaults_[part_].gate = static_cast<uint16_t>(std::clamp(gate, 1, 16383));
  }
  void requestAuditionNote(uint8_t pitch, uint8_t vel) const {
    if (part_ >= 4 || hardwareApplying_ ||
        deviceReader().status() != SessionState::Ready) {
      return;
    }
    seqtrak::quickMidi().requestAudition(uint8_t(7 + part_), pitch, vel ? vel : 100);
  }
  int pitchStepDelta(int curPitch, int direction) const {
    if (!keyLock_ || !engine_ || (direction != 1 && direction != -1)) {
      return direction;
    }
    const auto& gen = engine_->sceneManager().currentScene().generatorParams;
    const uint8_t root = ProjectKey::pitchClass(gen.scaleRoot);
    const auto scale = static_cast<ProjectKey::ScaleTypeValue>(gen.scale);
    const int next = ProjectKey::step(curPitch, direction, root, scale);
    return next < 0 ? 0 : next - curPitch;
  }
  bool handleInsertDraft(const UIEvent& e, const Snapshot* s, bool esc, bool enter, int nav) {
    if (!s || s->revision != revision_) {
      insertDraft_ = false;
      newNoteWindow_ = false;
      notice_ = "STALE";
      return true;
    }
    const bool altE = newNoteWindow_ && e.alt && !e.ctrl && !e.meta &&
        (e.key == 'e' || e.key == 'E' || e.scancode == GROOVEPUTER_E);
    if (esc || altE) {
      insertDraft_ = false;
      newNoteWindow_ = false;
      notice_ = "DRAFT CANCELLED";
      return true;
    }
    auto& draftData = state_->insertDraftData_;
    if (enter && !e.alt && !e.ctrl && !e.meta) {
      std::array<uint8_t, 8> candidate{};
      const auto err = DeviceEdit::previewDetailed(
          *s, s->count, DeviceField::Add, insertDraftStep_ + 1,
          candidate, origin_, draftData);
      if (err != PreviewError::Ok) {
        notice_ = insertErrorText(err);
        return true;
      }
      if (part_ < 4) state_->insertDefaults_[part_] = draftData;
      if (deviceReader().applyEdit(s->revision, s->count, DeviceField::Add,
                                   insertDraftStep_ + 1, origin_, draftData)) {
        hardwareApplying_ = true;
        hardwareField_ = DeviceField::Add;
        draftIndex_ = s->count;
        state_->hardwareAfter_ = candidate;
        insertDraft_ = false;
        newNoteWindow_ = false;
        notice_ = nullptr;
      } else {
        notice_ = "BUSY";
      }
      return true;
    }
    if (newNoteWindow_ && !e.alt && !e.ctrl && !e.meta &&
        (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN)) {
      noteSettingsField_ = static_cast<uint8_t>(
          std::clamp(int(noteSettingsField_) + (nav == GROOVEPUTER_DOWN ? 1 : -1), 0, 2));
      notice_ = nullptr;
      return true;
    }
    if (newNoteWindow_ && !e.alt && (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT)) {
      const int dir = nav == GROOVEPUTER_RIGHT ? 1 : -1;
      if (noteSettingsField_ == 0) {
        const int delta = pitchStepDelta(int(draftData.pitch), dir);
        if (delta == 0) { notice_ = "VALUE LIMIT"; return true; }
        draftData.pitch = static_cast<uint8_t>(std::clamp(int(draftData.pitch) + delta, 0, 127));
        requestAuditionNote(draftData.pitch, draftData.velocity);
      } else if (noteSettingsField_ == 1) {
        // NEW NOTE gate in ticks: plain 10, Ctrl 1 (the Alt step is below).
        draftData.gate = static_cast<uint16_t>(
            std::clamp(int(draftData.gate) + dir * (e.ctrl ? 1 : 10), 1, 16383));
      } else {
        const int curVel = int(draftData.velocity);
        const int target = std::clamp(curVel + (e.ctrl ? dir : dir * 5), 1, 127);
        if (target == curVel) { notice_ = "VALUE LIMIT"; return true; }
        draftData.velocity = static_cast<uint8_t>(target);
      }
      notice_ = nullptr;
      return true;
    }
    if (!e.alt && (e.key == 'q' || e.key == 'Q' || e.scancode == GROOVEPUTER_Q)) {
      requestAuditionNote(draftData.pitch, draftData.velocity);
      return true;
    }
    if (e.alt && (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT)) {
      // In the NEW NOTE window Alt moves the gate by one cell (120 ticks) only.
      if (newNoteWindow_ && noteSettingsField_ != 1) return true;
      const int cell = newNoteWindow_ ? 120 : int(gateStepTicks_);
      const int stepTicks = nav == GROOVEPUTER_RIGHT ? cell : -cell;
      draftData.gate = static_cast<uint16_t>(
          std::clamp(int(draftData.gate) + stepTicks, 1, 16383));
      notice_ = nullptr;
      return true;
    }
    const int draftPitch = UIInput::melodyPitch(e, false);
    if (draftPitch != 0) {
      const int delta = pitchStepDelta(int(draftData.pitch), draftPitch);
      if (delta == 0) {
        notice_ = "VALUE LIMIT";
        return true;
      }
      draftData.pitch = static_cast<uint8_t>(
          std::clamp(int(draftData.pitch) + delta, 0, 127));
      requestAuditionNote(draftData.pitch, draftData.velocity);
      notice_ = nullptr;
    }
    return true;
  }
  bool handleNoteSettings(const UIEvent& e, const Snapshot* s, bool esc, bool enter, int nav) {
    const auto& focus = state_->focus_;
    if (!s || s->revision != revision_ || focus.index < 0 || focus.index >= s->count) {
      noteSettingsOpen_ = false;
      hardwareDelta_ = 0;
      hardwareField_ = DeviceField::Gate;
      notice_ = "STALE";
      return true;
    }
    const bool altE = e.alt && !e.meta && !e.ctrl &&
        (e.key == 'e' || e.key == 'E' || e.scancode == GROOVEPUTER_E);
    if (esc || altE) {
      if (altE && hardwareDelta_ != 0) {
        notice_ = "ENT WRITE / ESC CANCEL";
        UI::showToast(notice_, 900);
        return true;
      }
      noteSettingsOpen_ = false;
      hardwareField_ = DeviceField::Gate;
      if (esc && hardwareDelta_ != 0) {
        hardwareDelta_ = 0;
        syncInsertDefaultsFromRaw(s->raw[focus.index]);
        notice_ = "DRAFT CANCELLED";
      } else {
        notice_ = nullptr;
      }
      return true;
    }
    if (enter && !e.alt && !e.ctrl) {
      noteSettingsOpen_ = false;
      if (hardwareDelta_ != 0) {
        if (deviceReader().applyEdit(s->revision, draftIndex_,
                                     hardwareField_, hardwareDelta_, origin_, {}, hardwareUnit_)) {
          hardwareApplying_ = true;
          notice_ = nullptr;
        } else {
          notice_ = "BUSY";
        }
      } else {
        hardwareField_ = DeviceField::Gate;
      }
      return true;
    }
    if (!e.alt && !e.ctrl && (e.key == 'q' || e.key == 'Q' || e.scancode == GROOVEPUTER_Q)) {
      const auto& raw = (hardwareDelta_ && hardwareField_ < DeviceField::Add)
          ? state_->hardwareAfter_ : s->raw[focus.index];
      requestAuditionNote(raw[3], raw[4]);
      return true;
    }
    if (!e.alt && !e.ctrl && (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN)) {
      const int next = std::clamp(int(noteSettingsField_) + (nav == GROOVEPUTER_DOWN ? 1 : -1), 0, 3);
      if (next != noteSettingsField_ && hardwareDelta_ != 0) {
        notice_ = "ENT WRITE / ESC CANCEL";
        UI::showToast(notice_, 900);
        return true;
      }
      noteSettingsField_ = static_cast<uint8_t>(next);
      notice_ = nullptr;
      return true;
    }
    if (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT) {
      static constexpr DeviceField kFields[4] = {
          DeviceField::Pitch, DeviceField::Gate, DeviceField::Velocity, DeviceField::Move};
      const int dir = nav == GROOVEPUTER_RIGHT ? 1 : -1;
      hardwareField_ = kFields[noteSettingsField_];
      if (noteSettingsField_ == 1 || noteSettingsField_ == 3) {
        // GATE and TIME are ticks: plain 10, Ctrl 1, Alt 120 (one 1/16 cell).
        adjustHardware(*s, dir * (e.alt ? 120 : e.ctrl ? 1 : 10), 1);
      } else if (e.alt) {
        // PITCH and VELOCITY keep their plain keys; Alt does nothing.
      } else if (noteSettingsField_ == 2) {
        const int curVel = (hardwareDelta_ && hardwareField_ == DeviceField::Velocity)
            ? int(state_->hardwareAfter_[4]) : int(s->raw[focus.index][4]);
        const int targetVel = std::clamp(curVel + (e.ctrl ? dir : dir * 5), 1, 127);
        const int step = targetVel - curVel;
        if (step == 0) {
          notice_ = "VALUE LIMIT";
          UI::showToast(notice_, 900);
          return true;
        }
        adjustHardware(*s, step);
      } else {
        adjustHardware(*s, dir);
      }
    }
    return true;
  }
  // unit: gate ticks per unit of a Gate draft (0 = the outside-window step).
  // Gate and Move drafts are totals in ticks; the draft keeps its unit.
  void adjustHardware(const Snapshot& s, int direction, uint16_t unit = 0) {
    auto& focus = state_->focus_;
    if (!list_ && focus.index >= 0 &&
        PhraseNotesView::event(s, focus.index, origin_).start >=
            int32_t(s.steps) * PhraseNotesView::cell) {
      notice_ = "SELECT IN LIST"; return;
    }
    if (!list_ && focus.index < 0 && sustainedNotes(s, false) > 1) {
      notice_ = "C SELECT NOTE"; return;
    }
    if (focus.index < 0) { notice_ = "NO NOTE"; return; }
    int position = 0;
    if (focus.chord(s, position) > 1 && !focus.explicitChoice && !list_) {
      notice_ = "C SELECT NOTE"; return;
    }
    if (hardwareField_ == DeviceField::Pitch) {
      const int curPitch = hardwareDelta_ ? int(state_->hardwareAfter_[3]) : int(s.raw[focus.index][3]);
      direction = pitchStepDelta(curPitch, direction);
      if (direction == 0) {
        notice_ = "VALUE LIMIT";
        UI::showToast(notice_, 900);
        return;
      }
    }
    std::array<uint8_t, 8> candidate{};
    if (hardwareDelta_+direction==0) {
      hardwareDelta_=0;
      notice_=nullptr;
      if (hardwareField_ == DeviceField::Pitch) {
        requestAuditionNote(s.raw[focus.index][3], s.raw[focus.index][4]);
      }
      return;
    }
    if (hardwareDelta_ == 0) hardwareUnit_ = unit ? unit : gateStepTicks_;
    const auto err = DeviceEdit::previewDetailed(s, uint8_t(focus.index), hardwareField_,
                                                 hardwareDelta_ + direction, candidate, origin_, {}, hardwareUnit_);
    if (err != PreviewError::Ok) {
      notice_ = previewErrorText(err);
      UI::showToast(notice_, 900);
      return;
    }
    draftIndex_ = uint8_t(focus.index);
    hardwareDelta_ += direction;
    state_->hardwareAfter_ = candidate;
    syncInsertDefaultsFromRaw(state_->hardwareAfter_);
    if (hardwareField_ == DeviceField::Pitch) {
      requestAuditionNote(state_->hardwareAfter_[3], state_->hardwareAfter_[4]);
    }
    notice_ = nullptr;
  }
  int insertDraftStep_{};
  bool insertDraft_{};
  bool newNoteWindow_{};  // The insert draft is the NEW NOTE window (Alt+E on an empty step).
  bool keyLock_{};
  bool noteSettingsOpen_{};
  uint8_t noteSettingsField_{};
  uint16_t gateStepTicks_{120};
  uint16_t hardwareUnit_{1};  // gate ticks per unit of the current Gate draft
  uint16_t lengthProposalSteps_{};
  bool lengthProposalShown_{};
  uint32_t lengthProposalRevision_{};
  LengthPreviewError lengthProposalError_{LengthPreviewError::Ok};
  LengthImpact lengthImpact_{};
  uint8_t rollZoomBars_{1};
  uint8_t draftIndex_{};
  DeviceField hardwareField_{DeviceField::Gate};
  int hardwareDelta_{};
  bool hardwareConfirm_{}, hardwareApplying_{};
#endif
  struct State {
    PhraseNotesView::RemoteFocus focus_{};
    GroovePuterUi::EditorOrigin link{};
    uint32_t linkGeneration{};
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
    char problem_[64]{};
    std::unique_ptr<SeqtrakImport::Preview> import_;
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    Bookmark bookmarks_[2][4]{};
    InsertDefaults insertDefaults_[4]{};
    InsertDefaults insertDraftData_{};
    std::array<uint8_t, 8> hardwareAfter_{};
    std::unique_ptr<Snapshot> displayed_;
    std::unique_ptr<BarClipboard> barClipboard_;
    std::unique_ptr<BarPastePreview> barPaste_;
    // Only a readback can consume this copy. It cannot be confirmed or redone.
    std::unique_ptr<BarPastePreview> interrupted_;
    std::array<uint32_t, 4> addedRows_{};
    // Whole-melody replace: the base rows (copied at preview) and the write plan made
    // from them and the candidate. The plan holds indices, not row copies.
    std::unique_ptr<Snapshot> pasteBase_;
    std::unique_ptr<SharedMelodyBarClipboard::WholePlan> pasteWhole_;
    uint16_t pasteGates_{};  // Gate edits (one per cut note), written after the deletes
    uint32_t nativeClipSeq_{};
    int32_t pasteOrigin_{};
    uint16_t pasteBaseCount_{}, pasteIndex_{}, pasteTotal_{};
    uint16_t pasteShortened_{}, pasteDropped_{};
    bool pasteWriting_{}, pasteWaiting_{}, pasteStop_{}, wasPlaying_{}, pasteReplace_{};
#endif
  };
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  // Drops every paste preview and write state (counts included). Used by Esc,
  // Ctrl+Z on a melody preview, the view-change path and close().
  void resetPaste() {
    if (!state_) return;
    auto& st = *state_;
    st.barPaste_.reset();
    st.pasteBase_.reset();
    st.pasteWhole_.reset();
    st.pasteGates_ = 0;
    st.pasteWriting_ = st.pasteWaiting_ = st.pasteStop_ = false;
    st.pasteReplace_ = false;
    st.pasteShortened_ = st.pasteDropped_ = 0;
    st.pasteIndex_ = st.pasteBaseCount_ = st.pasteTotal_ = 0;
  }
  // Left and right footer strings for a melody replace preview or write (both fit the
  // 240 px footer: the left text is at most 24 characters, the right at most 9).
  void melodyPasteFooter(char* left, size_t leftSize, char* right, size_t rightSize) const {
    const auto& st = *state_;
    const unsigned base = st.pasteBaseCount_, total = st.pasteTotal_;
    const unsigned cuts = st.pasteGates_;
    const unsigned news = total > base + cuts ? total - base - cuts : 0u;
    // Left: progress and the S/D counts. Right: the key hint, always.
    formatMelodyPasteFooter(left, leftSize, st.pasteWriting_, base, news, pasteDone(),
                            st.pasteShortened_, st.pasteDropped_, cuts);
    std::snprintf(right, rightSize, "%s", previewOnly(base, cuts) ? "READ ONLY" :
                  st.pasteWriting_ ? "ESC STOP" : "ENTER WRITE");
  }
  // Writes done so far: deletes, Gate edits and adds, in that order.
  unsigned pasteDone() const { return state_->pasteIndex_; }
  // Whole-melody preview: the covered bars are replaced on write; other notes are kept.
  void previewWholeMelody(const Snapshot& base, int32_t origin, bool originKnown) {
    using namespace seqtrak;
    resetPaste();
    auto wrapped = std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer>(
        new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer{});
    auto candidate = std::unique_ptr<Snapshot>(new (std::nothrow) Snapshot);
    auto preview = std::unique_ptr<BarPastePreview>(new (std::nothrow) BarPastePreview);
    if (!wrapped || !candidate || !preview) { notice_ = "NO MEMORY"; return; }
    MelodyBarClipboard::PasteStats stats{};
    const auto result = SharedMelodyBarClipboard::previewMelodyPasteToSeqtrak(
        base, static_cast<uint16_t>(state_->focus_.step), origin, originKnown,
        *wrapped, *candidate, stats);
    if (result != BarClipboardError::Ok) {
      notice_ = result == BarClipboardError::TooManyNotes ? "MAX 127 NOTES" : barErrorText(result);
      return;
    }
    auto plan = std::unique_ptr<SharedMelodyBarClipboard::WholePlan>(
        new (std::nothrow) SharedMelodyBarClipboard::WholePlan);
    auto baseCopy = std::unique_ptr<Snapshot>(new (std::nothrow) Snapshot(base));
    if (!plan || !baseCopy) { notice_ = "NO MEMORY"; return; }
    if (!SharedMelodyBarClipboard::planWholeWrite(base, *candidate, *plan)) {
      notice_ = "PASTE INVALID"; return;
    }
    const unsigned gates = plan->gateCount, dels = plan->delCount, adds = plan->addCount;
    preview->adopt(*candidate);
    state_->pasteOrigin_ = origin;
    state_->pasteReplace_ = true;
    state_->pasteBase_ = std::move(baseCopy);
    state_->pasteWhole_ = std::move(plan);
    state_->pasteGates_ = static_cast<uint16_t>(gates);
    state_->pasteBaseCount_ = static_cast<uint16_t>(dels);
    state_->pasteShortened_ = stats.shortened;
    state_->pasteDropped_ = stats.dropped;
    state_->pasteTotal_ = static_cast<uint16_t>(dels + gates + adds);
    state_->barPaste_ = std::move(preview);
    list_ = false;
    notice_ = previewOnly(dels, gates) ? "READ ONLY / ESC BACK" : "ENTER WRITE  ESC CANCEL";
    UI::showToast(previewOnly(dels, gates) ? "READ ONLY / USE EMPTY BARS" :
                  (kBenchWrites ? "PASTE MELODY: REPLACE BARS  ENTER" : "PASTE MELODY / ENTER WRITE"), 2000);
  }
  // A lost acknowledgement may hide an accepted Add. Compare the full new
  // read, consuming each row once even when the device sorted the events.
  void showPasteReadback(const Snapshot& read) {
    auto& st = *state_;
    const auto* expected = st.interrupted_->get();
    bool changed = !expected || read.project != expected->project || read.slot != expected->slot ||
                   read.localPart != expected->localPart || read.mode != expected->mode ||
                   read.steps != expected->steps || read.revision == expected->revision;
    bool used[128]{};
    unsigned total = 0, missing = 0;
    if (!changed) {
      for (unsigned i = 0; i < expected->count; ++i) {
        const bool added = st.addedRows_[i / 32] & (uint32_t{1} << (i % 32));
        if (added) ++total;
        unsigned j = 0;
        while (j < read.count && (used[j] || read.raw[j] != expected->raw[i])) ++j;
        if (j < read.count) used[j] = true;
        else if (added) ++missing;
        else changed = true;
      }
      changed |= read.count + missing != expected->count;
    }
    if (changed)
      std::snprintf(st.problem_, sizeof(st.problem_), "P%u CHANGED / CHECK NOTES", unsigned(read.slot) + 1);
    else
      std::snprintf(st.problem_, sizeof(st.problem_), "READ P%u +%u/%u  %u MISSING",
                    unsigned(read.slot) + 1, total - missing, total, missing);
    notice_ = st.problem_;
    st.interrupted_.reset();
  }
  // Every melody summary carries the counts: "PASTE OK 12/12 S1 D0", a stopped
  // partial "MELODY PARTIAL 3/12 S1 D0". Bar summaries keep their old text.
  void finishBarPaste(const char* reason) {
    auto& st = *state_;
    const unsigned total = st.pasteTotal_;
    const bool replace = st.pasteReplace_;
    const bool partial = replace && st.pasteIndex_ > 0 && st.pasteIndex_ < total;
    if (!replace) {
      std::snprintf(st.problem_, sizeof(st.problem_), "%s %u/%u", reason,
                    unsigned(st.pasteIndex_), total);
    } else {
      const bool stopped = std::strcmp(reason, "PASTE STOPPED") == 0;
      const char* label = (partial && stopped) ? "MELODY PARTIAL" : reason;
      const char* suffix = (partial && !stopped) ? " PARTIAL" : "";
      std::snprintf(st.problem_, sizeof(st.problem_), "%s %u/%u S%u D%u%s", label,
                    pasteDone(), total, unsigned(st.pasteShortened_),
                    unsigned(st.pasteDropped_), suffix);
    }
    notice_ = st.problem_;
    if (deviceReader().editUnknown() && st.barPaste_ && st.barPaste_->get() &&
        (!replace || (!st.pasteBaseCount_ && !st.pasteGates_))) {
      st.addedRows_ = {};
      for (unsigned j = 0; j < total; ++j) {
        const unsigned i = replace ? st.pasteWhole_->add[j] : st.pasteBaseCount_ + j;
        st.addedRows_[i / 32] |= uint32_t{1} << (i % 32);
      }
      st.interrupted_ = std::move(st.barPaste_);
    }
    st.pasteWriting_ = st.pasteWaiting_ = st.pasteStop_ = false;
    st.pasteReplace_ = false;
    st.pasteBase_.reset();
    st.pasteWhole_.reset();
    st.pasteGates_ = 0;
    st.pasteShortened_ = st.pasteDropped_ = 0;
    st.barPaste_.reset();
    st.barClipboard_.reset();
    revision_ = 0;
  }
  // Gate edits are one-tick steps: a cut is one edit whose delta is the gate difference.
  static constexpr uint16_t kGateStepTicks = 1;
  // Writes in order: the deletes (span rows only), then the Gate edits that shorten the kept
  // notes running into the span, then the adds. Each op is verified before it is sent,
  // so Esc or a cable cut leaves every kept note in place, shortened ones included.
  void serviceBarPaste(bool playing) {
    auto& st = *state_;
    auto& reader = deviceReader();
    if (playing) st.pasteStop_ = true;
    if (st.pasteWaiting_) {
      if (st.pasteStop_ && !st.pasteReplace_ && !reader.editFinished()) reader.cancelEdit();
      if (!reader.editFinished()) return;
      st.pasteWaiting_ = false;
      if (!reader.editSucceeded()) {
        finishBarPaste(reader.editUnknown() ? "CHECK DEVICE" : "PASTE STOPPED");
        return;
      }
      ++st.pasteIndex_;
      GP_MARK_LIGHT(SeqtrakPaste, st.pasteIndex_);
    }
    if (st.pasteStop_) { finishBarPaste("PASTE STOPPED"); return; }
    const auto* target = st.barPaste_ ? st.barPaste_->get() : nullptr;
    const auto* currentSnapshot = reader.view();
    if (!target || !currentSnapshot || reader.editUnknown() || refreshPending_) {
      finishBarPaste("PASTE STALE"); return;
    }
    const unsigned done = st.pasteIndex_;
    InsertDefaults none{};
    std::array<uint8_t, 8> out{};
    const int32_t origin = st.pasteOrigin_;
    auto findRow = [&](const std::array<uint8_t, 8>& want) -> int {
      for (unsigned j = 0; j < currentSnapshot->count; ++j) {
        if (currentSnapshot->raw[j] == want) return int(j);
      }
      return -1;
    };
    if (!st.pasteReplace_) {
      // A plain bar paste: rows are only added, in target order.
      const unsigned base = st.pasteBaseCount_;
      if (currentSnapshot->usbGeneration != target->usbGeneration ||
          currentSnapshot->project != target->project || currentSnapshot->slot != target->slot ||
          currentSnapshot->mode != target->mode || currentSnapshot->localPart != target->localPart ||
          currentSnapshot->steps != target->steps || currentSnapshot->count != base + done) {
        finishBarPaste("PASTE STALE"); return;
      }
      bool matched[128]{};
      for (unsigned i = 0; i < base + done; ++i) {
        bool found = false;
        for (unsigned j = 0; j < currentSnapshot->count; ++j) {
          if (!matched[j] && target->raw[i] == currentSnapshot->raw[j]) {
            matched[j] = found = true; break;
          }
        }
        if (!found) { finishBarPaste("PASTE STALE"); return; }
      }
      if (done >= st.pasteTotal_) { finishBarPaste("PASTE OK"); return; }
      const auto& row = target->raw[base + done];
      const int position = int(row[0]) * 128 + row[1] - origin;
      if (position < 0) { finishBarPaste("PASTE RANGE"); return; }
      InsertDefaults insert{};
      insert.pitch = row[3]; insert.velocity = row[4]; insert.releaseVelocity = row[5];
      insert.gate = uint16_t(row[6] * 128u + row[7]);
      insert.timeOffset = uint8_t(position % 120);
      const int step = position / 120 + 1;
      if (DeviceEdit::previewDetailed(*currentSnapshot, currentSnapshot->count, DeviceField::Add,
                                      step, out, origin, insert) != PreviewError::Ok ||
          out != row) { finishBarPaste("PASTE INVALID"); return; }
      if (!reader.applyEdit(currentSnapshot->revision, currentSnapshot->count, DeviceField::Add,
                            step, origin, insert)) { finishBarPaste("PASTE BUSY"); return; }
      st.pasteWaiting_ = true;
      return;
    }
    const auto* base = st.pasteBase_.get();
    const auto* plan = st.pasteWhole_.get();
    if (!base || !plan) { finishBarPaste("PASTE STALE"); return; }
    const unsigned dels = plan->delCount, cuts = plan->gateCount, adds = plan->addCount;
    const unsigned total = dels + cuts + adds;
    const unsigned dDone = done < dels ? done : dels;
    const unsigned gDone = done > dels ? (done - dels < cuts ? done - dels : cuts) : 0u;
    const unsigned aDone = done > dels + cuts ? (done - dels - cuts < adds ? done - dels - cuts : adds) : 0u;
    const unsigned expectCount = (base->count - dels) + (dels - dDone) + aDone;
    if (currentSnapshot->usbGeneration != target->usbGeneration ||
        currentSnapshot->project != target->project || currentSnapshot->slot != target->slot ||
        currentSnapshot->mode != target->mode || currentSnapshot->localPart != target->localPart ||
        currentSnapshot->steps != target->steps || currentSnapshot->count != expectCount) {
      finishBarPaste("PASTE STALE"); return;
    }
    // Every row the device must hold now is on it, each once: kept rows (cut ones at the
    // gate they have reached), deletes not yet sent, and adds already written.
    bool matched[128]{};
    auto holds = [&](const std::array<uint8_t, 8>& want) {
      for (unsigned j = 0; j < currentSnapshot->count; ++j) {
        if (!matched[j] && want == currentSnapshot->raw[j]) { matched[j] = true; return true; }
      }
      return false;
    };
    for (unsigned b = 0; b < base->count; ++b) {
      unsigned delPos = dels;
      for (unsigned p = 0; p < dels; ++p) {
        if (plan->del[p] == b) { delPos = p; break; }
      }
      if (delPos < dels && delPos < dDone) continue;  // deleted already
      const auto want = delPos < dels ? base->raw[b]
                                      : SharedMelodyBarClipboard::rowAfterGates(*base, uint8_t(b), *plan, gDone);
      if (!holds(want)) { finishBarPaste("PASTE STALE"); return; }
    }
    for (unsigned j = 0; j < aDone; ++j) {
      if (!holds(target->raw[plan->add[j]])) { finishBarPaste("PASTE STALE"); return; }
    }
    if (done >= total) {
      // Whole result: the device holds exactly the preview rows, each once.
      bool finalMatched[128]{};
      for (unsigned t = 0; t < target->count; ++t) {
        bool found = false;
        for (unsigned j = 0; j < currentSnapshot->count; ++j) {
          if (!finalMatched[j] && target->raw[t] == currentSnapshot->raw[j]) {
            finalMatched[j] = found = true; break;
          }
        }
        if (!found) { finishBarPaste("PASTE STALE"); return; }
      }
      if (!originKnown_ && done > 0) {
        origin_ = origin;
        originKnown_ = true;
        calibrationProject_ = currentSnapshot->project;
        calibrationPart_ = currentSnapshot->localPart;
      }
      finishBarPaste("PASTE OK");
      return;
    }
    if (done < dels) {
      // The row's index in the current view is the index the device deletes.
      const int index = findRow(base->raw[plan->del[dDone]]);
      if (index < 0) { finishBarPaste("PASTE STALE"); return; }
      std::array<uint8_t, 8> removed{};
      if (DeviceEdit::previewDetailed(*currentSnapshot, uint8_t(index), DeviceField::Delete, 1,
                                      removed, origin, none) != PreviewError::Ok) {
        finishBarPaste("PASTE INVALID"); return;
      }
      if (!reader.applyEdit(currentSnapshot->revision, uint8_t(index), DeviceField::Delete, 1,
                            origin, none)) { finishBarPaste("PASTE BUSY"); return; }
      st.pasteWaiting_ = true;
      return;
    }
    if (done < dels + cuts) {
      // One Gate edit per cut note: the gate falls by the difference, in 1-tick steps.
      const auto& op = plan->gates[gDone];
      const auto before = SharedMelodyBarClipboard::rowAfterGates(*base, op.row, *plan, gDone);
      const auto after = SharedMelodyBarClipboard::rowAfterGates(*base, op.row, *plan, gDone + 1);
      const int index = findRow(before);
      if (index < 0) { finishBarPaste("PASTE STALE"); return; }
      const int delta = -int(op.delta);
      if (DeviceEdit::previewDetailed(*currentSnapshot, uint8_t(index), DeviceField::Gate, delta,
                                      out, origin, none, kGateStepTicks) != PreviewError::Ok ||
          out != after) { finishBarPaste("PASTE INVALID"); return; }
      if (!reader.applyEdit(currentSnapshot->revision, uint8_t(index), DeviceField::Gate, delta,
                            origin, none, kGateStepTicks)) { finishBarPaste("PASTE BUSY"); return; }
      st.pasteWaiting_ = true;
      return;
    }
    const auto& row = target->raw[plan->add[aDone]];
    const int position = int(row[0]) * 128 + row[1] - origin;
    if (position < 0) { finishBarPaste("PASTE RANGE"); return; }
    InsertDefaults insert{};
    insert.pitch = row[3]; insert.velocity = row[4]; insert.releaseVelocity = row[5];
    insert.gate = uint16_t(row[6] * 128u + row[7]);
    insert.timeOffset = uint8_t(position % 120);
    const int step = position / 120 + 1;
    if (DeviceEdit::previewDetailed(*currentSnapshot, currentSnapshot->count, DeviceField::Add,
                                    step, out, origin, insert) != PreviewError::Ok ||
        out != row) { finishBarPaste("PASTE INVALID"); return; }
    if (!reader.applyEdit(currentSnapshot->revision, currentSnapshot->count, DeviceField::Add,
                          step, origin, insert)) { finishBarPaste("PASTE BUSY"); return; }
    st.pasteWaiting_ = true;
  }
#endif
  bool ensureState() {
    if (!state_) {
      GP_MARK(SeqtrakAlloc, 5);
      state_.reset(new (std::nothrow) State{});
    }
    return state_ != nullptr;
  }
  std::unique_ptr<State> state_;
  MiniAcid* engine_{};
  uint32_t revision_{};
  uint8_t part_{};
  uint8_t rememberedPart_[2]{0, 1};
  uint8_t ownerVoice_{};
  SeqtrakRollPitchMap::View rollView_{};
  bool open_{}, list_{!calibrated_};
  const char* notice_{};
};
inline Editor& editor() {
  static Editor instance;
  return instance;
}

}  // namespace seqtrak
#endif
