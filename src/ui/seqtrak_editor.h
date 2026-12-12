#pragma once

#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
#include <cstdio>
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
#include <optional>
#include "src/state/seqtrak_import.h"
#endif

namespace seqtrak {
// Shared by both synth pages. UI ownership ends when leaving the MIDI tab.
class Editor {
 public:
  static bool offered() {
    return GroovePuterMidi::midiDeviceProfileRuntime().profile() ==
           GroovePuterMidi::MidiDeviceProfile::SeqtrakNative;
  }
  bool open() const { return open_; }
  void enter(MiniAcid& engine, AudioGuard guard, int voice) {
#ifdef SEQTRAK_EDIT_SIMULATOR
    engine_ = &engine;
    guard_ = guard;
    voice_ = voice;
#else
    (void)engine;
    (void)guard;
    (void)voice;
#endif
    list_ = !calibrated_;
    open_ = true;
    part_ = 0;
    pull();
  }
  void close() {
    if (!open_) return;
    open_ = false;
#ifdef SEQTRAK_EDIT_SIMULATOR
    import_.reset();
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
  void tick(bool playing) {
    if (!open_) return;
    if (!offered() || playing) {
      close();
      return;
    }
#ifdef SEQTRAK_EDIT_SIMULATOR
    if (apply_) advance();
#endif
    const auto* s = current();
    if (s && revision_ != s->revision) {
      revision_ = s->revision;
      focus_.load(*s, origin_);
    }
  }
  bool handle(UIEvent& e) {
    if (e.event_type != GROOVEPUTER_KEY_DOWN) return true;
    const bool esc = e.key == 27 || e.key == 8 || e.scancode == GROOVEPUTER_ESCAPE;
    const bool enter = e.key == '\n' || e.key == '\r';
    const int nav = UIInput::navCode(e);
    const auto* s = current();
    if (e.ctrl || e.meta) return true;
    if (!offered()) {
      close();
      return true;
    }
#ifdef SEQTRAK_EDIT_SIMULATOR
    if (import_) {
      if (esc)
        import_.reset();
      else if (enter && s) {
        MelodyPromotion::SdFileSystem storage;
        // The SDL control loop is the sole project writer. No other
        // UI command can run during this synchronous transaction.
        auto result = SeqtrakImport::commit(*engine_, guard_, *import_, *s, true, storage);
        notice_ = result == SeqtrakImport::Error::None ? "IMPORTED" : "IMPORT FAILED";
        import_.reset();
      }
      return true;
    }
    if (apply_) {
      if (esc) {
        edit_->cancel();
        finish(false);
      }
      return true;
    }
    if (confirm_ || discard_) {
      if (esc) {
        confirm_ = discard_ = false;
        return true;
      }
      if (enter) {
        if (discard_) {
          close();
          return true;
        }
        confirm_ = false;
        if (edit_->confirm()) apply_ = true;
      }
      return true;
    }
    if (delta_) {
      if (esc) {
        discard_ = true;
        return true;
      }
      if (enter) {
        confirm_ = true;
        return true;
      }
      if (s && e.alt && (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT))
        adjust(*s, nav == GROOVEPUTER_RIGHT ? 1 : -1);
      return true;
    }
#endif
    if (esc) {
      close();
      return true;
    }
    if (enter && !e.alt) {
      pull();
      return true;
    }
    if (!s || revision_ != s->revision) return true;
#ifdef SEQTRAK_EDIT_SIMULATOR
    if (!e.alt && (e.key == 'i' || e.key == 'I')) {
      previewImport(*s);
      return true;
    }
    if (!e.alt && e.key >= '1' && e.key <= '3') {
      part_ = e.key - '1';
      pull();
      return true;
    }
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
    if (e.alt) return true;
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
  void draw(IGfx& gfx);

 private:
  void pull() {
    revision_ = 0;
    notice_ = nullptr;
#ifdef SEQTRAK_EDIT_SIMULATOR
    import_.reset();
    edit_.reset();
    session_.release(handle_);
    handle_ = device_.pull(session_, part_);
    edit_.emplace(session_);
    delta_ = 0;
    apply_ = confirm_ = discard_ = false;
#else
    if (deviceReader().status() != SessionState::Reading) {
      if (!deviceReader().request(0)) notice_ = "BUSY";
    }
#endif
    tick(false);
  }
#ifdef SEQTRAK_EDIT_SIMULATOR
  void previewImport(const Snapshot& s) {
    using namespace GroovePuterMaterial;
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
        SeqtrakImport::preview(*engine_, guard_, voice_, s, true, origin_, authority, *import_);
    if (result != SeqtrakImport::Error::None) {
      using Error = SeqtrakImport::Error;
      notice_ = result == Error::NoSlot             ? "NO FREE SLOT"
                : result == Error::InvalidAuthority ? "NO MATERIAL"
                : result == Error::InvalidLength    ? "UNSUPPORTED LENGTH"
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
  bool apply_{}, confirm_{}, discard_{};
  static constexpr bool calibrated_ = true;
  static constexpr int origin_ = 60;
#else
  // Raw List only until the hardware origin has been measured for S1.
  static constexpr bool calibrated_ = false;
  static constexpr int origin_ = 0;
#endif
  PhraseNotesView::RemoteFocus focus_{};
  uint32_t revision_{};
  uint8_t part_{};
  bool open_{}, list_{!calibrated_};
  const char* notice_{};
};
inline Editor& editor() {
  static Editor instance;
  return instance;
}

}  // namespace seqtrak
#endif
