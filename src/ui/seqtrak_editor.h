#pragma once
#include "src/midi/seqtrak/config.h"

#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
#include <cstdio>
#include <memory>
#include <cstring>
#include "phrase_notes_view.h"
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
#include "src/state/seqtrak_import.h"
#endif

namespace seqtrak {
// Shared by both synth pages; the underlying page remains unchanged.
class Editor {
 public:
  static bool offered() {
    return GroovePuterMidi::midiDeviceProfileRuntime().profile() ==
           GroovePuterMidi::MidiDeviceProfile::SeqtrakNative;
  }
  bool open() const { return open_; }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  bool canSwitchToDrums() const {
    return open_ && !hardwareApplying_ && !hardwareDelta_ && !hardwareConfirm_ &&
           !calibrating_ && !import_ && !pendingImport_ && !deviceReader().editUnknown();
  }
#endif
  void enter(MiniAcid& engine, AudioGuard guard, int voice) {
    ownerVoice_ = voice == 1 ? 1 : 0;
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
    engine_ = &engine;
    guard_ = guard;
    voice_ = voice;
#else
    (void)engine;
    (void)guard;
    (void)voice;
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    hardwareField_ = DeviceField::Gate;
    hardwareDelta_ = 0;
    hardwareConfirm_ = hardwareApplying_ = false;
    calibrating_ = false;
    originKnown_ = false;
    origin_ = 0;
#endif
    list_ = !calibrated_;
    open_ = true;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    // Keep the affected part visible across re-entry until an explicit read.
    if (deviceReader().editUnknown()) { part_ = deviceReader().unknownPart(); return; }
#endif
    part_ = rememberedPart_[ownerVoice_];
    pull();
  }
  void close() {
    if (!open_) return;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    saveBookmark();
#endif
    open_ = false;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    displayed_.reset();
    pendingImport_ = 0;
    pendingPull_ = false;
#endif
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
    import_.reset();
#endif
#ifdef SEQTRAK_EDIT_SIMULATOR
    edit_.reset();
    session_.release(handle_);
#else
    deviceReader().close();
#endif
  }
  const Snapshot* current() const {
#ifdef SEQTRAK_EDIT_SIMULATOR
    return session_.snapshot(handle_);
#else
    return deviceReader().view();
#endif
  }
  void tick(bool playing, uint32_t now = millis()) {
    (void)now;
    if (!open_) return;
    if (!offered() || playing) {
      close();
      return;
    }
#ifdef SEQTRAK_EDIT_SIMULATOR
    if (apply_) advance();
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    bool followEdit = false;
    if (hardwareApplying_) {
      // Ready can precede the terminal result. Consume both in the same tick.
      if (!deviceReader().editFinished()) return;
      followEdit = deviceReader().editSucceeded() && hardwareField_ != DeviceField::Delete;
      hardwareApplying_ = false;
      if (hardwareField_ >= DeviceField::Add) hardwareField_ = DeviceField::Gate;
      if (deviceReader().editSucceeded()) refreshPending_ = false;
      hardwareDelta_ = 0;
      notice_ = deviceReader().editSucceeded() ? "VERIFIED" : deviceReader().editUnknown() ? "CHECK DEVICE" : "STALE";
    }
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    auto& reader = deviceReader();
    if (pendingPull_ && !reader.editUnknown()) {
      if (reader.status() == SessionState::Idle) {
        if (reader.request(part_)) pendingPull_ = false;
      } else if (reader.status() == SessionState::Ready) {
        pendingPull_ = false;
      }
    }
    if (!reader.view() && reader.status()!=SessionState::Reading) {
      hardwareDelta_=0;
      hardwareConfirm_=calibrating_=false;
      import_.reset();
      if (hardwareField_>=DeviceField::Add) hardwareField_=DeviceField::Gate;
    }
    if (reader.editUnknown()) part_ = reader.unknownPart();
    else if (reader.takeRefresh()) refreshPending_=true;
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
      revision_ = s->revision;
      part_ = s->localPart;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      // A fresh read after a reconnect can restore navigation on an identical
      // pattern. Never reuse calibration, a draft or an edit from the old USB session.
      const bool same = displayed_ && displayed_->project==s->project &&
          displayed_->slot==s->slot && displayed_->localPart==s->localPart &&
          (displayed_->usbGeneration==s->usbGeneration ||
           (displayed_->mode==s->mode && displayed_->steps==s->steps &&
            displayed_->count==s->count && displayed_->raw==s->raw));
      const int oldStep=focus_.step, oldIndex=focus_.index;
      const auto oldTop=focus_.top;
      const bool explicitChoice=focus_.explicitChoice;
      const int oldRow=same ? focus_.row(*displayed_) : 0;
      if (!same) pitchScroll_=0;
      focus_.load(*s,origin_);
      if (same || followEdit) {
        focus_.top=std::min<unsigned>(oldTop,s->count>5 ? s->count-5 : 0);
        int match=-1;
        if (followEdit || (same && oldIndex>=0 && oldIndex<displayed_->count)) {
          const auto& wanted=followEdit ? hardwareAfter_ : displayed_->raw[oldIndex];
          for (unsigned i=0;i<s->count;++i) {
            const auto& n=s->raw[i];
            if (n==wanted) { match=int(i); break; }
            if (n[0]==wanted[0] && n[1]==wanted[1] && n[3]==wanted[3]) match=int(i);
          }
        }
        if (match>=0 || (list_ && s->count)) {
          focus_.index=match>=0 ? match : focus_.rows[std::min(oldRow,int(s->count)-1)];
          focus_.selectRow(*s,0);
          focus_.explicitChoice=followEdit || (match>=0 && explicitChoice);
        } else {
          focus_.move(*s,oldStep-focus_.step);
        }
      } else {
        restoreBookmark(*s);
      }
      // Only draw this copy while USB owns the read buffers. Never edit it.
      if (!displayed_) displayed_.reset(new (std::nothrow) Snapshot);
      if (displayed_) *displayed_=*s;
#else
      pitchScroll_=0;
      focus_.load(*s,origin_);
#endif
    }
  }
  bool handle(UIEvent& e) {
    if (e.event_type != GROOVEPUTER_KEY_DOWN) return true;
    const bool esc = e.key == 27 || e.key == 8 || e.scancode == GROOVEPUTER_ESCAPE;
    const bool enter = e.key == '\n' || e.key == '\r';
    const int nav = UIInput::navCode(e);
    const auto* s = current();
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (deviceReader().editUnknown()) part_ = deviceReader().unknownPart();
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    const bool erase = e.key==8 || e.key==127;
    const int pitch = UIInput::melodyPitch(e,list_);
    if (e.ctrl && !e.alt && !e.meta && s && revision_==s->revision &&
        !hardwareApplying_ && !hardwareConfirm_ && !hardwareDelta_ && !calibrating_ && !import_ &&
        (nav==GROOVEPUTER_LEFT || nav==GROOVEPUTER_RIGHT)) {
      focus_.move(*s,nav==GROOVEPUTER_RIGHT ? 16 : -16);
      if (list_ && focus_.index<0) list_=false;
      notice_=nullptr;
      return true;
    }
#endif
    if (e.ctrl || e.meta) return true;
    if (!offered()) {
      close();
      return true;
    }
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
    if (import_) {
      if (esc)
        import_.reset();
      else if (enter && s) {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        pendingImport_ = 2;
#else
        MelodyPromotion::SdFileSystem storage;
        // The control loop runs this transaction synchronously.
        auto result = SeqtrakImport::commit(*engine_, guard_, *import_, *s, true, storage);
        notice_ = result == SeqtrakImport::Error::None ? "IMPORTED" : "IMPORT FAILED";
        import_.reset();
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
    if (!s && !hardwareApplying_ && (hardwareDelta_ || calibrating_ || hardwareConfirm_)) {
      hardwareDelta_=0;
      hardwareConfirm_=calibrating_=false;
      hardwareField_=DeviceField::Gate;
      notice_="STALE";
      return true;
    }
    if (calibrating_) {
      if (esc) { calibrating_ = false; return true; }
      if (enter && s && calibrationRevision_ == s->revision) {
        origin_ = calibrationOrigin_;
        const auto& anchor = s->raw[focus_.index];
        anchorTick_ = anchor[0]*128 + anchor[1];
        anchorPitch_ = anchor[3];
        calibrationProject_ = s->project;
        calibrationPart_ = s->localPart;
        originKnown_ = true;
        calibrating_ = false;
        const int selected = focus_.index;
        focus_.load(*s, origin_);
        focus_.index = selected;
        focus_.selectRow(*s, 0);
        notice_ = "GRID ALIGNED";
      }
      return true;
    }
    if (hardwareApplying_) {
      if (esc) deviceReader().cancelEdit();
      return true;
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
                                     hardwareField_, hardwareDelta_, origin_)) {
          hardwareApplying_ = true;
        } else {
          hardwareConfirm_=hardwareField_>=DeviceField::Add;
          notice_ = "BUSY";
        }
      }
      return true;
    }
    if (hardwareDelta_) {
      if (esc) { if (hardwareField_ >= DeviceField::Add) hardwareField_ = DeviceField::Gate; hardwareDelta_ = 0; notice_ = "DRAFT CANCELLED"; return true; }

      if (s && pitch && hardwareField_==DeviceField::Pitch)
        adjustHardware(*s,pitch);
      else if (s && hardwareField_ < DeviceField::Add && e.alt && (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT))
        adjustHardware(*s, nav == GROOVEPUTER_RIGHT ? 1 : -1);
      return true;
    }
#endif
    if (esc
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        && !(erase && s)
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
      const auto* old=displayed_.get();
      if (old && old->localPart==part_ && !deviceReader().editUnknown() && !e.alt) {
        if ((e.key=='v' || e.key=='V') && calibrated_) {
          list_=!list_;
          if (list_ && focus_.index<0) focus_.selectRow(*old,0);
        } else if (list_ && (nav==GROOVEPUTER_UP || nav==GROOVEPUTER_DOWN))
          focus_.selectRow(*old,nav==GROOVEPUTER_UP ? -1 : 1);
        else if (!list_ && (nav==GROOVEPUTER_LEFT || nav==GROOVEPUTER_RIGHT))
          focus_.move(*old,nav==GROOVEPUTER_LEFT ? -1 : 1);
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
    if (pitch) {
      pitchScroll_=0;
      hardwareField_=DeviceField::Pitch;
      adjustHardware(*s,pitch);
      return true;
    }
    if (enter ||
        (!e.alt && (erase || e.key=='d' || e.key=='D'))) {
      const bool fresh = enter;
      const bool remove = erase;
      int pos=0;
      if (fresh && !e.alt && focus_.chord(*s,pos)>0) {
        notice_="ALT+ENTER ADD CHORD"; return true;
      }
      if (!fresh && (focus_.index<0 || (!list_ && !focus_.explicitChoice && focus_.chord(*s,pos)>1))) {
        notice_="SELECT NOTE"; return true;
      }
      const auto op = remove ? DeviceField::Delete : DeviceField::Add;
      draftIndex_ = fresh ? s->count : uint8_t(focus_.index);
      const int delta = fresh ? focus_.step+1 : remove ? 1 :
          (s->raw[draftIndex_][6]*128+s->raw[draftIndex_][7]+119)/120;
      if (!DeviceEdit::preview(*s,draftIndex_,op,delta,hardwareAfter_,origin_)) {
        notice_="FULL / LIMIT / OVERLAP"; return true;
      }
      hardwareField_=op;
      hardwareDelta_=delta;
      notice_=nullptr;
      if (fresh) {
        if (deviceReader().applyEdit(s->revision, draftIndex_, op, delta, origin_))
          hardwareApplying_=true;
        else { hardwareDelta_=0; hardwareField_=DeviceField::Gate; notice_="BUSY"; }
      } else hardwareConfirm_=true;
      return true;
    }
    if (!e.alt && (e.key == 'k' || e.key == 'K')) {
      if (focus_.index < 0) { notice_ = "NO NOTE"; return true; }
      const auto& raw = s->raw[focus_.index];
      calibrationOrigin_ = (raw[0] * 128 + raw[1]) % 120;
      calibrationRevision_ = s->revision;
      calibrating_ = true;
      return true;
    }
    if (e.alt && (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT)) {
      adjustHardware(*s, nav == GROOVEPUTER_RIGHT ? 1 : -1);
      return true;
    }
    if (!e.alt && (e.key == 'f' || e.key == 'F')) {
      hardwareField_ = DeviceField((unsigned(hardwareField_) + 1) % 4);
      notice_ = nullptr;
      return true;
    }
#endif
    if (e.alt && !list_ && (nav==GROOVEPUTER_UP || nav==GROOVEPUTER_DOWN)) {
      pitchScroll_=std::clamp(pitchScroll_+(nav==GROOVEPUTER_UP ? 1 : -1),-118,118);
      return true;
    }
    if (e.alt) return true;
    pitchScroll_=0;
    notice_ = nullptr;
    if ((e.key == 'v' || e.key == 'V') && calibrated_) {
      list_ = !list_;
      if (list_ && focus_.index < 0) focus_.selectRow(*s, 0);
    } else if (e.key == 'c' || e.key == 'C') {
      int position;
      focus_.chord(*s, position, true);
    } else if (list_ && (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN)) {
      focus_.selectRow(*s, nav == GROOVEPUTER_UP ? -1 : 1);
    } else if (!list_ && (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT)) {
      focus_.move(*s, nav == GROOVEPUTER_LEFT ? -1 : 1);
    }
    return true;
  }
  // Called by the control loop after releasing its outer audio mutation gate.
  void serviceImport() {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (!pendingImport_) return;
    const int action = pendingImport_;
    pendingImport_ = 0;
    const auto* s = current();
    if (!open_ || !s || revision_ != s->revision) { import_.reset(); notice_ = "STALE"; return; }
    if (action == 1) { previewImport(*s); return; }
    if (!import_) return;
    MelodyPromotion::SdFileSystem storage;
    const auto result = SeqtrakImport::commit(*engine_, guard_, *import_, *s, true, storage);
    notice_ = result == SeqtrakImport::Error::None ? "IMPORTED" : "IMPORT FAILED";
    import_.reset();
#endif
  }
  void draw(IGfx& gfx);

 private:
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  struct Bookmark {
    uint32_t generation{};
    uint16_t tick{}, step{}, anchorTick{};
    uint8_t anchorPitch{}, steps{};
    bool aligned{};
    uint8_t project{}, slot{}, pitch{}, top{};
    int8_t pitchScroll{};
    bool valid{}, list{}, selected{}, explicitChoice{};
  };
  static_assert(sizeof(Bookmark) * 6 <= 200, "SEQTRAK bookmarks must stay small");
  Bookmark bookmarks_[2][3]{};

  void saveBookmark() {
    const auto* s = current();
    if (!s || s->revision != revision_) s=displayed_.get();
    if (!s || s->localPart != part_ || part_ >= 3) return;
    auto& b = bookmarks_[ownerVoice_][part_];
    b.generation=s->usbGeneration; b.project=s->project; b.slot=s->slot;
    b.aligned = originKnown_;
    b.anchorTick = anchorTick_;
    b.anchorPitch = anchorPitch_;
    b.steps = uint8_t(s->steps);
    b.step=focus_.step; b.top=focus_.top; b.pitchScroll=pitchScroll_;
    b.list=list_; b.explicitChoice=focus_.explicitChoice;
    b.selected=focus_.index>=0 && focus_.index<s->count;
    if (b.selected) {
      const auto& n=s->raw[focus_.index];
      b.tick=n[0]*128+n[1]; b.pitch=n[3];
    }
    b.valid=true;
  }
  // A bookmarked step must refer to the same raw time after visiting Drums.
  // Recover a manual grid only if the exact calibration note still exists.
  void restoreAlignment(const Snapshot& s) {
    if (s.localPart >= 3) return;
    const auto& b = bookmarks_[ownerVoice_][s.localPart];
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
    if (s.localPart >= 3) return;
    const auto& b=bookmarks_[ownerVoice_][s.localPart];
    if (!b.valid || b.project!=s.project || b.slot!=s.slot || b.generation!=s.usbGeneration) return;
    list_=b.list && calibrated_;
    pitchScroll_=b.pitchScroll;
    focus_.top=std::min<unsigned>(b.top,s.count>5 ? s.count-5 : 0);
    focus_.move(s, int(b.step)-focus_.step);
    // Keep the step, but respect a note added there since the last visit.
    if (!b.selected) return;
    for (unsigned i=0;i<s.count;++i) {
      const auto& n=s.raw[i];
      if (n[0]*128+n[1]==b.tick && n[3]==b.pitch) {
        focus_.index=i;
        focus_.step=focus_.stepFor(s,i);
        focus_.explicitChoice=b.explicitChoice;
        return;
      }
    }
  }
#endif
  void pull() {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    saveBookmark();
    refreshPending_=false;
#endif
    revision_ = 0;
    notice_ = nullptr;
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
    import_.reset();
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
    import_.emplace();
    const auto result =
        SeqtrakImport::preview(*engine_, guard_, voice_, s,
#ifdef SEQTRAK_EDIT_SIMULATOR
                               true,
#else
                               originKnown_,
#endif
                               origin_, authority, *import_);
    if (result != SeqtrakImport::Error::None) {
      using Error = SeqtrakImport::Error;
      notice_ = result == Error::NoSlot             ? "NO FREE SLOT"
                : result == Error::InvalidAuthority ? "NO MATERIAL"
                : result == Error::InvalidLength    ? "UNSUPPORTED LENGTH"
                : result == Error::UnknownOrigin    ? "K ALIGN GRID FIRST"
                                                    : "IMPORT BLOCKED";
      if (import_->eventIndex != 0xffff) {
        std::snprintf(problem_, sizeof(problem_), "CHECK NOTE %u: %s",
                      unsigned(import_->eventIndex) + 1,
                      result == Error::Inexact ? "TIMING" : "INVALID");
        notice_ = problem_;
      }
      import_.reset();
    }
  }
  MiniAcid* engine_{};
  AudioGuard guard_{};
  int voice_{};
  char problem_[32]{};
  std::optional<SeqtrakImport::Preview> import_;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  int pendingImport_{};
  bool pendingPull_{};
#endif
#endif
#ifdef SEQTRAK_EDIT_SIMULATOR
  void adjust(const Snapshot& s, int direction) {
    int position;
    if (focus_.index < 0) {
      notice_ = "NO NOTE";
      return;
    }
    if (focus_.chord(s, position) > 1 && !focus_.explicitChoice && !list_) {
      notice_ = "C SELECT NOTE";
      return;
    }
    EditCapabilities caps{};
    caps.enabled[part_][unsigned(field_)] = true;
    caps.overlapDifferentPitches = true;
    const EventRef ref{s.sessionId, s.revision, uint8_t(focus_.index)};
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
      if (!valid || !device_.apply(*edit_, part_, focus_.index)) {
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
      const int selected = focus_.index;
      const auto& s = *current();
      revision_ = s.revision;
      focus_.load(s, origin_);
      focus_.index = selected;
      focus_.selectRow(s, 0);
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
  std::unique_ptr<Snapshot> displayed_;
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
  void adjustHardware(const Snapshot& s, int direction) {
    if (focus_.index < 0) { notice_ = "NO NOTE"; return; }
    int position = 0;
    if (focus_.chord(s, position) > 1 && !focus_.explicitChoice && !list_) {
      notice_ = "C SELECT NOTE"; return;
    }
    std::array<uint8_t, 8> candidate{};
    if (hardwareDelta_+direction==0) { hardwareDelta_=0; notice_=nullptr; return; }
    if (!DeviceEdit::preview(s, uint8_t(focus_.index), hardwareField_,
                             hardwareDelta_ + direction, candidate, origin_)) {
      notice_ = "LIMIT OR OVERLAP";
      UI::showToast("LIMIT OR OVERLAP", 900);
      return;
    }
    draftIndex_ = uint8_t(focus_.index);
    hardwareDelta_ += direction;
    hardwareAfter_ = candidate;
    notice_ = nullptr;
  }
  uint8_t draftIndex_{};
  DeviceField hardwareField_{DeviceField::Gate};
  std::array<uint8_t, 8> hardwareAfter_{};
  int hardwareDelta_{};
  bool hardwareConfirm_{}, hardwareApplying_{};
#endif
  PhraseNotesView::RemoteFocus focus_{};
  uint32_t revision_{};
  uint8_t part_{};
  uint8_t rememberedPart_[2]{0, 1};
  uint8_t ownerVoice_{};
  int pitchScroll_{};
  bool open_{}, list_{!calibrated_};
  const char* notice_{};
};
inline Editor& editor() {
  static Editor instance;
  return instance;
}

}  // namespace seqtrak
#endif
