#pragma once

#include <string>

#include "../ui_core.h"
#include "../ui_view_continuity.h"
#include "../phrase_notes_cursor.h"
#include "../melody_range.h"
#include "../components/melody_roll_pitch_map.h"
#include "../phrase_selection_state.h"
#include "src/phrase/runtime_phrase_timing.h"
#include "../pages/help_dialog.h"
#include "../ui_colors.h"
#include "../ui_utils.h"

class PatternEditPage;
class TB303ParamsPage;
class SynthMidiPage;

class SynthSequencerPage : public MultiPage, public IMultiHelpFramesProvider {
 public:
  SynthSequencerPage(IGfx& gfx, MiniAcid& mini_acid, AudioGuard audio_guard, int voice_index);

  ~SynthSequencerPage() override;
  bool melodyRollVisible() const;

  // G into a Melody (Alt+G here; plain G on STEPS and GENRE when the GEN
  // panel says MELODY): a LENGTH-bar phrase for `voice`, switching it to its
  // Melody first if it is on steps. Shows the result as a toast.
  // GRAB and other whole-Melody sources: the voice switches to MELODY if
  // needed (as G does) and the Melody is replaced in one Undo step.
  static bool replaceMelodyFor(MiniAcid& mini_acid, const AudioGuard& audio_guard,
                               int voice,
                               const PhraseRuntime::RuntimeSynthEventBuffer& melody);
  // GRAB into a new slot: the first slot free by the generator's rule
  // (SlotReuse: empty, no Song/Phrase/current/Working/NEXT/Undo/Melody holder)
  // becomes a saved Melody slot, by the same steps a user takes by hand:
  // STEPS, move to the slot (as Q..I), new Melody (Alt+N), notes, Alt+Enter.
  enum class GrabSlotResult : uint8_t {
    Saved = 0,
    Unsaved,       // the voice has unsaved edits: never moved away from
    NoFreeSlot,
    MoveFailed,
    MelodyFailed,
    AcceptFailed,  // the notes are the Working Melody; Alt+Enter can retry
  };
  // Page-local slot for a GRAB preview, or -1 if every slot is in use.
  static int freeGrabSlot(const MiniAcid& mini_acid);
  static GrabSlotResult grabIntoFreeSlot(
      MiniAcid& mini_acid, const AudioGuard& audio_guard, int voice,
      const PhraseRuntime::RuntimeSynthEventBuffer& melody,
      int& bankOut, int& patternOut);
  // LOOPER > MELODY and other whole-Melody sources that must undo in ONE step:
  // replaces the voice's Working Melody (switching it to MELODY if on STEPS)
  // with a single Undo receipt, so Ctrl+Z returns to where the user came from.
  enum class ReplaceOneUndoResult : uint8_t { Done = 0, Rejected, NoMemory };
  static ReplaceOneUndoResult replaceMelodyOneUndo(
      MiniAcid& mini_acid, const AudioGuard& audio_guard, int voice,
      const PhraseRuntime::RuntimeSynthEventBuffer& melody);
  static bool voiceHasUnsavedEdits(const MiniAcid& mini_acid, int voice);
  static bool generateMelodyFor(MiniAcid& mini_acid, const AudioGuard& audio_guard,
                                int voice);

  void draw(IGfx& gfx) override;
  void onEnter(int context) override;
  PatternEditPage* patternPage() const { return pattern_page_.get(); }
  void onExit() override;
  bool handleEvent(UIEvent& ui_event) override;
  const std::string& getTitle() const override;
  void setContext(int context) override;
  void setVisualStyle(VisualStyle style) override;
  void tick() override;
  // Alt+Up/Down scrolls the Melody piano roll's pitch window: held, it repeats.
  bool repeatsAltVertical() const override;
  bool ownsBracketKeys() const override { return note_settings_open_; }
  bool timingTargetInChord(int target) const;
  const char* helpAnchor() const override;

  std::unique_ptr<MultiPageHelpDialog> getHelpDialog() override;
  int getHelpFrameCount() const override;
  void drawHelpFrame(IGfx& gfx, int frameIndex, Rect bounds) const override;

 private:
  enum class SynthTab : uint8_t {
    Notes = 0,
    Knobs,
    More,
    Midi,
  };

  void captureViewContinuity(UI::UiViewContinuityState& state) const override {
    if (isDx()) {
      state.dxTab = static_cast<uint8_t>(synth_tab_);
      return;
    }
    if (voice_index_ < 0 || voice_index_ >= 2) return;
    state.synthTab[voice_index_] = static_cast<uint8_t>(synth_tab_);
    state.phraseCursorCell[voice_index_] = phrase_cursor_.cell;
    state.phraseGrid[voice_index_] = static_cast<uint8_t>(phrase_cursor_.grid);
  }

  void restoreViewContinuity(const UI::UiViewContinuityState& state) override {
    if (isDx()) {
      const auto tab = static_cast<SynthTab>(state.dxTab);
      setSynthTab(tab == SynthTab::More ? SynthTab::Knobs : tab);
      return;
    }
    if (voice_index_ < 0 || voice_index_ >= 2) return;
    uint8_t value = state.synthTab[voice_index_];
    if (value > static_cast<uint8_t>(SynthTab::Midi)) value = 0;
    setSynthTab(static_cast<SynthTab>(value));
    phrase_cursor_.cell = state.phraseCursorCell[voice_index_];
    uint8_t grid = state.phraseGrid[voice_index_];
    if (grid > static_cast<uint8_t>(RuntimePhraseEdit::Grid::ThirtySecond)) {
      grid = static_cast<uint8_t>(RuntimePhraseEdit::Grid::Sixteenth);
    }
    phrase_cursor_.grid = static_cast<RuntimePhraseEdit::Grid>(grid);
  }

  bool isDx() const { return voice_index_ == 2; }
  bool usesMelody() const;
  const PhraseRuntime::RuntimeSynthEventBuffer* readableMelody() const;
  const PhraseRuntime::RuntimeSynthEventBuffer& editorPhrase() const;
  int editorSlot() const;
  bool handleNotesKey(UIEvent& event, bool phraseNotes);
  bool handleDxEvent(UIEvent& event);
  bool selectDxSource(bool empty);
  void resetDxSelection();
  void setSynthTab(SynthTab tab);
  void drawTabIndicator(IGfx& gfx) const;
  bool handleSynthNavigation(UIEvent& event);

  // P3-U1 source-aware NOTES controller. Pattern remains the retained child
  // page; PHRASE gets an independent presentation/controller branch without a
  // second source flag. MiniAcid::SequencedSource is the sole source owner.
  void drawPhraseNotes(IGfx& gfx);
  void drawPhraseRoll(IGfx& gfx);
  void drawPhraseList(IGfx& gfx);
  bool handlePhraseNotesEvent(UIEvent& ui_event);
  bool insertAtCursor(int pitch, uint8_t velocity);
  // External keyboard step entry (MELODY notes tab): velocity > 0 adds the played pitch at the
  // cursor and auditions it, velocity 0 releases the audition. False when not applicable, so
  // PERFORM plays the note instead.
  bool handleExternalNote(uint8_t note, uint8_t velocity);
  bool handleExternalNudge(int direction);
  bool handleExternalMod();
  bool clearMelody();
  int16_t external_audition_note_ = -1;
  // Melody event the editor works on inside a chord (C cycles it); -1 when the
  // cursor cell holds no chord. Valid only while it starts in the cursor cell.
  int16_t chord_focus_event_ = -1;
  // Last note recorded from an external keyboard: a key within
  // PhraseChordFocus::kChordWindowMs joins its chord instead of moving on.
  uint32_t last_recorded_ms_ = 0;
  int16_t last_recorded_note_ = -1;
  uint16_t last_recorded_start_ = 0;
  bool joinRecordedChord(uint8_t note, uint8_t velocity);
  void rememberRecordedNote(uint8_t note);
  // A recorded key held past kHoldThresholdMs grows its note one grid cell per
  // cell of time at the current tempo until released (extendHeldNote in tick).
  static constexpr uint32_t kHoldThresholdMs = 300;
  bool hold_active_ = false;
  uint32_t hold_press_ms_ = 0;
  uint16_t hold_grown_cells_ = 0;
  void extendHeldNote();
  int chordFocusInCell() const;
  bool cycleChordFocus();
  bool addChordTone();
  bool arpeggiateChord();
  enum class PitchStep : uint8_t { Key, Semitone, Octave };
  bool shiftPitch(int direction, PitchStep stepKind);
  int editTargetNote() const;
  bool toggleAccent();
  bool toggleSlide();
  bool melodyBarSelected() const;
  int countEventsInFocusBar() const;
  int firstEventInFocusBar() const;
  void openNoteSettings();
  bool handleNoteSettingsKey(const UIEvent& ui_event);
  void adjustNoteSetting(int field, int direction);
  void resetNoteSetting(int field);
  void adjustNoteTiming(int field, int direction, int ticks);
  void resetNoteTiming(int field);
  void finishNoteTiming(const PhraseRuntime::RuntimeSynthEventBuffer& phrase,
                        PhraseRuntime::RuntimeSynthEventBuffer& after, uint16_t newIndex,
                        RuntimePhraseTiming::Result result, bool chord);
  void drawNoteSettings(IGfx& gfx, int top) const;
  bool noteSettingsOpen() const { return note_settings_open_; }
  bool generateMelodyPhrase();
  bool cycleMelodyGrid();
  // Successive Alt+G presses give different phrases (deterministic per count).
  bool changeProjectKey(bool tonic);
  bool handleMelodySlotKey(UIEvent& ui_event);
  bool handleMelodyBarKey(UIEvent& ui_event);
  // D on MELODY: next variant of the focused bar, in place, one undo step.
  bool varyMelodyBar();
  bool handleAnswer(const UIEvent& e);
  void drawAnswer(IGfx& gfx);
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> vary_original_;
  std::string vary_project_;
  int16_t vary_slot_ = -1;
  uint8_t vary_generation_ = 0;
  int vary_bar_ = -1;
  uint8_t vary_stage_ = 0;
  uint8_t vary_previous_stage_ = 0;
  bool handleMelodyRange(UIEvent& event);
  void freezeMelodyRange(bool move);
  bool applyMelodyRange(MelodyRange::Action action, int dt, int dp, bool byKey = false);
  std::unique_ptr<MelodyRange::Session> range_;
  bool bar_preview_ = false;
  bool melody_bar_selected_ = false;
  bool note_settings_open_ = false;
  uint8_t note_settings_field_ = 0;
  bool newEmptyMelody();
  bool selectStepsSlot(int bank, int pattern);
  bool toggleSource();
  bool switchToMelodySlot(int bank, int pattern);
  bool jumpPhraseBar(int direction);

  MiniAcid& mini_acid_;
  AudioGuard audio_guard_;
  int voice_index_ = 0;
  SynthTab synth_tab_ = SynthTab::Notes;
  PhraseNotesCursor::State phrase_cursor_{};
  uint8_t first_note_pitch_;  // Empty roll preview only. Enter creates the event.
  // The selected sound, shared by both views of the melody. The cursor above
  // keeps the grid and the insert position; this keeps which sound is being
  // edited, so switching view cannot change it.
  PhraseSelectionState::State phrase_selection_{};
  enum class PhraseView : uint8_t { Roll = 0, List };
  PhraseView phrase_view_ = PhraseView::Roll;
  // First visible row of the list. Its own scrolling, as the list and the roll
  // share operations but not presentation.
  uint16_t phrase_list_top_ = 0;
  // Browsing offset for the pitch window only. It is view state, never
  // musical state, and it is not persisted, so looking around can never be
  // mistaken for an edit or survive as one. Alt+Up/Down scroll it freely
  // (0.9.17: it used to snap back within 10 rows of the selected sound); it
  // returns to the selected sound when that sound changes (another pick, a
  // pitch edit).
  MelodyRollPitchMap::View roll_view_{};
  uint8_t roll_zoom_bars_ = 1;
  std::shared_ptr<PatternEditPage> pattern_page_;
  std::shared_ptr<TB303ParamsPage> params_page_;
  std::shared_ptr<SynthMidiPage> midi_page_;
  std::string fallback_title_;
  std::string phrase_title_;
};
