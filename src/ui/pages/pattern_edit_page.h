#pragma once

#include <utility>
#include <type_traits>

#include "../ui_core.h"
#include "../pages/help_dialog.h"
#include "../ui_colors.h"
#include "../ui_utils.h"
#include "../../dsp/miniacid_engine.h"
#include "../../state/scene_revision.h"
#include "src/state/synth_pattern_edit.h"
#include "src/state/dx_pattern_edit.h"
#include "../../state/song_edit.h"
#include "../../state/undo_owner.h"
#include "../../state/undo_receipts.h"

class BankSelectionBarComponent;
class PatternSelectionBarComponent;

class PatternEditPage : public IPage, public IMultiHelpFramesProvider {
 public:
  PatternEditPage(IGfx& gfx, MiniAcid& mini_acid, AudioGuard audio_guard, int voice_index);
  void draw(IGfx& gfx) override;
  // STEP SETTINGS is modal: the owner page ignores Opt while it is open.
  bool stepSettingsOpen() const { return step_settings_open_; }
  // Leaving the STEPS page ends its input modes; they are not remembered.
  void resetInputModes() {
    clearSelection();
    note_entry_mode_ = false;
    chaining_mode_ = false;
    cursor_next_ = false;
    step_settings_open_ = false;
  }
  // The pair view is not an input mode: it outlives the page while the pair
  // plays. Page entry sets it from the engine.
  void syncPairViewFromEngine() {
    pair_view_ = mini_acid_.pairPlayActive(voice_index_);
    if (!pair_view_) cursor_next_ = false;
  }
  // PAIR VIEW (L): rows 3-4 show slot N+1 of the same synth. The cursor and
  // every edit follow the row; slot N+1 plays only in Song mode.
  bool pairView() const { return pair_view_; }
  int pairRowCount() const { return pair_view_ ? 4 : 2; }
  bool nextSlotAvailable() const;
  // Pair row group (0 = rows 1-2, 1 = rows 3-4) that holds the playhead. It
  // follows the sounding slot only while pair play runs in the pair view.
  int playheadPair() const;
  // Source slot of a pair row group (0 = rows 1-2, 1 = rows 3-4): N for the
  // first, N+1 for the second. The pair play phase moves only the playhead,
  // never the content, so `phase` is deliberately not used.
  static int gridSourceSlot(int rowGroup, bool pairOn, int phase, int base) {
    (void)phase;
    return (pairOn && rowGroup == 1) ? base + 1 : base;
  }
  // Slot N as the grid draws it. During pair play the engine's audible pattern
  // follows the phase (N, then N+1), so slot N is read from the scene instead.
  const SynthPattern& slotNPattern() const;
  bool cursorOnNextSlot() const { return pair_view_ && cursor_next_ && nextSlotAvailable(); }
  bool blockOtherSlotDevelopment(const UIEvent& event) const;
  int editPatternIndex() const;
  bool togglePairView();
  // PAIR PLAY loops slot N, N+1 on the bar line (Song off, STEPS only).
  bool togglePairPlay();
  // Plain L: pair view and pair play together.
  bool togglePairViewAndPlay();
  bool moveGridRow(int delta, bool extendSelection);
  bool handleEvent(UIEvent& ui_event) override;
  // NOTE ENTRY on: plain letters are pitches on the STEPS (they beat commands such as Develop).
  bool noteEntryActive() const { return note_entry_mode_; }
  // Entry, chaining and step settings own the keys even over a saved Melody.
  bool slotKeysNavigate() const {
    return !note_entry_mode_ && !chaining_mode_ && !step_settings_open_;
  }
  void tick() override;
  const std::string & getTitle() const override;
  void setContext(int context) override; // context = step index to focus
  std::unique_ptr<MultiPageHelpDialog> getHelpDialog() override;
  int getHelpFrameCount() const override;
  void drawHelpFrame(IGfx& gfx, int frameIndex, Rect bounds) const override;

  int activePatternCursor() const;
  int activePatternStep() const;
  void setPatternCursor(int cursorIndex);
  void focusPatternRow();
  void focusPatternSteps();
  bool patternRowFocused() const;
  void movePatternCursor(int delta);
  void movePatternCursorVertical(int delta);
  void startSelection();
  void updateSelection();
  void clearSelection();
  bool hasSelection() const;
  void getSelectionBounds(int& min_row, int& max_row, int& min_col, int& max_col) const;
  bool isStepSelected(int stepIndex) const;
  bool moveSelectionFrameBy(int deltaRow, int deltaCol);
  int voiceIndex() const { return voice_index_; }

  // I1 display projection only. Song transport remains the owner of the
  // physical pattern selection; the NOTES editor mirrors that selection so
  // every visual style shows the pattern that is actually sounding. STOP does
  // not rewind Song selection, so this also preserves the last played pattern
  // as the immediate edit target.
  void syncSongPatternContext() {
    if (isDx()) { syncDxSlot(); return; }
    if (!mini_acid_.songModeEnabled()) return;
    pattern_row_cursor_ = mini_acid_.current303PatternIndex(voice_index_);
    bank_index_ = mini_acid_.current303BankIndex(voice_index_);
    bank_cursor_ = bank_index_;
  }

 private:
  enum class Focus { Steps = 0, PatternRow, BankRow };
  enum class PatternMutationResult { Invalid = 0, NoChange, Committed };

  // R3 inserts a narrow persistent-mutation owner in front of the retained
  // legacy event implementation. The unowned handler keeps the old routing;
  // manual Pattern writes are intercepted by handleEventLegacy().
  bool handleEventLegacy(UIEvent& ui_event);
  bool handleEventLegacyUnowned(UIEvent& ui_event);

  bool isDx() const { return voice_index_ == 2; }
  DxTrack& dxTrack() const { return mini_acid_.sceneManager().currentScene().dx; }
  void syncDxSlot();
  void selectDxSlot(int bank, int index);
  bool generateDxSteps();
  bool undoDxSteps();
  int stepSettingsFields() const;
  void formatEditAddress(char* address, size_t size) const;
  void drawMinimalStyle(IGfx& gfx);
  void drawAmberStyle(IGfx& gfx);

  int clampCursor(int cursorIndex) const;
  int activeBankCursor() const;
  int patternIndexFromKey(char key) const;
  int bankIndexFromKey(char key) const;
  void setBankIndex(int bankIndex);
  void ensureStepFocus();
  int entryBaseNote() const;
  int noteForEntryKey(char key) const;
  void shiftEntryOctave(int delta);
  void resetNoteHoldTracking();
  void advanceNoteEntryCursor();
  void writeNoteEntryStep(int step, int note, bool continuation);
  bool handleNoteEntryKey(char key);
  // STEP SETTINGS window (Alt+E): PROB / TIMING / VEL / GHOST of the cursor
  // step or the selected area. State is page-local; every change is one
  // commitPatternMutation (one Undo step).
  void openStepSettings();
  bool handleStepSettingsKey(const UIEvent& ui_event);
  void adjustStepSetting(int field, int direction);
  // Backspace in the window: field to its default; field -1 = all fields.
  void resetStepSetting(int field);
  void drawStepSettings(IGfx& gfx) const;

  template <typename PrepareFn>
  PatternMutationResult commitDxMutation(PrepareFn&& prepare) {
    auto& track = dxTrack();
    const int slot = editPatternIndex();
    if (slot >= 16) return PatternMutationResult::Invalid;
    DxPattern after = track.patterns[slot];
    std::forward<PrepareFn>(prepare)(after);
    return GroovePuterUndo::commitDxPattern(track, slot, after, audio_guard_)
        ? PatternMutationResult::Committed : PatternMutationResult::NoChange;
  }

  template <typename PrepareFn>
  PatternMutationResult commitPatternMutation(PrepareFn&& prepare) {
    // Only generic step operations may cross into the compact MIDI bank.
    // Synth-only mutations can never reach a 303 capture with a DX index.
    if (isDx()) {
      if constexpr (std::is_invocable_v<PrepareFn, DxPattern&>)
        return commitDxMutation(std::forward<PrepareFn>(prepare));
      return PatternMutationResult::Invalid;
    }
    using GroovePuterUndo::SynthPatternUndoPayload;
    using GroovePuterUndo::UndoKind;

    SceneManager& manager = mini_acid_.sceneManager();
    SynthPatternUndoPayload before{};
    if (!GroovePuterUndo::captureSynthPatternUndoAt(
            manager, voice_index_, editPatternIndex(), before)) {
      return PatternMutationResult::Invalid;
    }

    SynthPattern after = before.before;
    std::forward<PrepareFn>(prepare)(after);
    if (GroovePuterUndo::PatternEdit::samePattern(before.before, after)) {
      return PatternMutationResult::NoChange;
    }

    // Page residency is validated before owner publication. COMMIT itself is a
    // single bounded in-memory assignment under the existing audio guard.
    if (!GroovePuterUndo::synthPatternUndoTargetAvailable(manager, before)) {
      return PatternMutationResult::Invalid;
    }

    SynthPatternUndoPayload prepared = before;
    prepared.before = after;
    const bool committed = GroovePuterUndo::undoOwner().commitPrepared(
        UndoKind::Pattern, before, [&]() {
          const auto apply = [&]() {
            GroovePuterUndo::restoreSynthPatternUndo(manager, prepared);
            (void)mini_acid_.refreshPatternRuntimeEvents(
                prepared.synthIndex, prepared.bankIndex, prepared.patternIndex);
          };
          if (audio_guard_) audio_guard_(apply);
          else apply();
        });
    return committed ? PatternMutationResult::Committed
                     : PatternMutationResult::Invalid;
  }

  // Song mode: A/B changes the bank of this voice's pattern at the current song position.
  void setSongPositionBank(int bankIndex);

  template <typename PrepareFn>
  bool commitSongMutation(PrepareFn&& prepare) {
    using GroovePuterUndo::SongUndoPayload;
    using GroovePuterUndo::UndoKind;
    SceneManager& manager = mini_acid_.sceneManager();
    SongUndoPayload before{};
    if (!GroovePuterUndo::captureCurrentSongUndo(manager, before)) return false;
    Song after = before.before;
    std::forward<PrepareFn>(prepare)(after);
    if (GroovePuterUndo::sameSong(before.before, after)) return false;
    if (!GroovePuterUndo::songUndoTargetAvailable(manager, before)) return false;
    return GroovePuterUndo::undoOwner().commitPrepared(
        UndoKind::Song, before, [&]() {
          const auto apply = [&]() {
            manager.currentScene().songs[before.songSlot] = after;
          };
          if (audio_guard_) audio_guard_(apply);
          else apply();
        });
  }

  // Audio exclusion and persistent-revision ownership are deliberately
  // separate in R3. Runtime pattern/bank selection uses this guard but must not
  // dirty the Scene or expire a valid retained Undo receipt.
  template <typename F>
  void withAudioGuard(F&& fn) {
      if (audio_guard_) audio_guard_(std::forward<F>(fn));
      else fn();
  }

  IGfx& gfx_;
  MiniAcid& mini_acid_;
  AudioGuard audio_guard_;
  int voice_index_;
  int pattern_edit_cursor_;
  int pattern_row_cursor_;
  int bank_index_;
  int bank_cursor_;
  Focus focus_;
  std::string title_;
  std::shared_ptr<PatternSelectionBarComponent> pattern_bar_;
  std::shared_ptr<BankSelectionBarComponent> bank_bar_;
  bool chaining_mode_ = false;
  bool has_selection_ = false;
  int selection_start_step_ = 0;
  bool selection_locked_ = false;
  int last_page_ = -1;

  // Optional fast step-entry layer. It is local to NOTES and leaves legacy
  // editing bindings untouched while disabled.
  bool note_entry_mode_ = false;
  char last_note_key_ = 0;
  int last_entered_note_ = -1;
  int last_entered_step_ = -1;
  unsigned long last_note_key_ms_ = 0;
  bool note_hold_active_ = false;
  // Each track has its own editor instance.
  int entry_octave_shift_ = 0;
  // Only the DX page needs a view for the shared note grid and copy buffer.
  // It is rebuilt from the selected slot on read and never owns edits.
  std::unique_ptr<SynthPattern[]> dx_view_;
  const SynthPattern& dxGrid(int offset) const;
  bool step_settings_open_ = false;
  uint8_t step_settings_field_ = 0;

  bool pair_view_ = false;
  bool cursor_next_ = false;  // cursor is on rows 3-4 (slot N+1)
};
