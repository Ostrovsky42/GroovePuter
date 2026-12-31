#include "pattern_edit_page.h"
#include "../generation_access.h"
#include "synth_sequencer_page.h"
#include "src/state/generation_shape_state.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <cstdio>
#include <string>
#include <utility>

#include "../ui_common.h"
#include "../retro_ui_theme.h"
#include "../retro_widgets.h"
#include "../amber_ui_theme.h"
#include "../amber_widgets.h"
#include "../ui_clipboard.h"
#include "src/phrase/shared_melody_bar_clipboard.h"
#include "../ui_input.h"
#include "../layout_manager.h"
#include "../help_dialog_frames.h"
#include "../components/bank_selection_bar.h"
#include "../components/pattern_selection_bar.h"
#include "../../debug_log.h"
#include "../../generation/migration/quantized_generation_commit.h"
#include "../../state/scene_revision.h"
#include "../../state/step_setting_marks.h"
#include "../../state/undo_owner.h"
#include "../../state/undo_receipts.h"
#include "../material_accept_ux.h"
#include "../material_development_ux.h"
#include "../key_normalize.h"
#include "../dx_slot_selection.h"
#include "../undo_ux.h"
#include "src/dsp/generated_melody.h"
#include "../live_control_editor_keys.h"

namespace UI {
inline void drawPatternInputLockedFooter(IGfx& gfx,
                                         const char* left,
                                         const char* right) {
  const bool staleBinding =
      (left && std::strstr(left, "B:Bank")) ||
      (right && std::strstr(right, "B:Bank"));
  if (staleBinding) {
    drawStandardFooter(gfx, "ARROWS:GRID Q-I:PAT", "C1/2:BANK Alt[]:PAGE");
    return;
  }
  drawStandardFooter(gfx, left, right);
}
}  // namespace UI

namespace {
constexpr unsigned long kFirstHoldRepeatMinMs = 250;
constexpr unsigned long kFirstHoldRepeatMaxMs = 500;
constexpr unsigned long kHoldRepeatMaxGapMs = 180;
constexpr int kEntryBaseNote = 48;      // C3: lower row at the default octave
constexpr int kEntryOctaveSpan = 12;    // upper row sits one octave above lower
// Five octave ranges: 1-2 (C1 reaches the Synth A bass corridor), 2-3, 3-4,
// 4-5 (upper row C5..A5: C#5 is W, E5 is T) and 5-6 (upper row C6..A6). They
// reach the same C1..C7 range on the internal voice and external MIDI.
constexpr int kEntryOctaveShiftMin = -2;
constexpr int kEntryOctaveShiftMax = 2;
// Pattern step range (kMin303Note..kMaxPatternNote, C1..C7). Notes outside it
// are refused instead of clipped to a different pitch.
constexpr int kEntryNoteMin = 24;
constexpr int kEntryNoteMax = 96;

// STEP SETTINGS (Alt+E) limits and steps. Timing matches the validated atlas
// range of +-23 ticks; velocity 0 would be a silent step, so it starts at 1.
constexpr int kStepSettingsFields = 4;  // PROB, TIMING, VEL, CHANCE
constexpr int kStepProbMin = 0;
constexpr int kStepProbMax = 100;
constexpr int kStepProbStep = 5;
constexpr int kStepTimingMin = -23;
constexpr int kStepTimingMax = 23;
constexpr int kStepVelocityMin = 1;
constexpr int kStepVelocityMax = 127;
constexpr int kStepVelocityStep = 5;

bool isStepSettingsChord(const UIEvent& ev) {
  if (ev.event_type != GROOVEPUTER_KEY_DOWN) return false;
  if (!ev.alt || ev.ctrl || ev.meta) return false;
  return ev.key == 'e' || ev.key == 'E' || ev.scancode == GROOVEPUTER_E;
}

int clampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

int indexInKeyRow(char key, const char* row) {
  if (!row) return -1;
  const char* found = std::strchr(row, key);
  return found ? static_cast<int>(found - row) : -1;
}

// 0.9.9-B2: Pattern Editor G prepares the legacy material into a
// scratch Pattern before the canonical UndoOwner publishes it. Keep
// this logic in lockstep with MiniAcid::randomize303Pattern(): same
// compiled genre parameters, Reggae voice split and mode generator.
void preparePatternEditorGeneration(MiniAcid& engine,
                                    int voiceIndex,
                                    SynthPattern& pattern) {
  const int idx = voiceIndex <= 0 ? 0 : 1;
  const GenerativeParams& genreParams =
      engine.genreManager().getCompiledGenerativeParams();
  auto behavior = engine.genreManager().getBehavior();
  if (engine.genreManager().generativeMode() == GenerativeMode::Reggae) {
    if (idx == 0) {
      behavior.stepMask = 0x1111;
      behavior.motifLength = 2;
      behavior.avoidClusters = true;
      behavior.forceOctaveJump = false;
    } else {
      behavior.stepMask = 0xAAAA;
      behavior.motifLength = 4;
      behavior.avoidClusters = false;
      behavior.forceOctaveJump = false;
    }
  }
  engine.modeManager().generatePattern(
      pattern, engine.bpm(), genreParams, behavior, idx);
}
}  // namespace

// Keep the established editor implementation intact under a private unowned
// entry point. R3 adds a narrow wrapper below that intercepts only persistent
// Pattern writes; navigation, R2 reset/Undo, copy and unrelated behavior stay in
// the retained implementation.
#define drawStandardFooter drawPatternInputLockedFooter
#define handleEvent handleEventLegacyUnowned
#include "pattern_edit_page_legacy.h"
#undef handleEvent
#undef drawStandardFooter

void PatternEditPage::syncDxSlot() {
  const int slot = dxTrack().selected;
  bank_cursor_ = bank_index_ = songPatternBank(slot);
  setPatternCursor(songPatternIndexInBank(slot));
}

void PatternEditPage::selectDxSlot(int bank, int index) {
  auto& track = dxTrack();
  const int slot = songPatternFromBank(bank, index);
  if (slot < 0 || slot >= 16) return;
  if (slot != track.selected) {
    withAudioGuard([&] { GroovePuterUi::selectDxSlot(mini_acid_, slot); });
    cursor_next_ = false;
    GroovePuterState::markSceneMutated();
    resetNoteHoldTracking();
  }
  syncDxSlot();
  focus_ = Focus::Steps;
}

bool PatternEditPage::undoDxSteps() {
  using namespace GroovePuterUndo;
  const bool redo = undoOwner().nextIsRedo();
  const auto result = toggleDxPatternUndo(dxTrack(), editPatternIndex(), audio_guard_);
  UI::showToast(result == UndoResult::Restored ? (redo ? "REDO: DX" : "UNDO: DX")
                : GroovePuterUndoUx::fallbackToast(undoOwner().hasUndo()), 800);
  return true;
}

// Generate the lead role into scratch. Only the compact DX grid is committed.
bool PatternEditPage::generateDxSteps() {
  if (UI::rejectLegacyGeneration()) return true;
  const auto& scene = mini_acid_.sceneManager().currentScene();
  const auto slot = editPatternIndex();
  if (slot >= 16) return true;
  for (const auto& step : scene.dx.patterns[slot].steps) {
    if (step.note) {
      UI::showToast("DX: PICK EMPTY SLOT", 900);
      return true;
    }
  }
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> scratch(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!scratch) {
    UI::showToast(GeneratedMelody::statusText(GeneratedMelody::Status::OutOfMemory), 1400);
    return true;
  }
  static uint32_t salt = 0;
  const auto status = GeneratedMelody::generate(mini_acid_, 1, 1, ++salt, *scratch);
  if (status != GeneratedMelody::Status::Ready) {
    UI::showToast(GeneratedMelody::statusText(status), 1400);
    return true;
  }
  constexpr int ticks = PhraseRuntime::kTicksPerBar / SEQ_STEPS;
  constexpr int subticks = PhraseRuntime::kSubticksPerTick;
  DxPattern generated{};
  bool hasNotes = false;
  for (uint16_t i = 0; i < scratch->count; ++i) {
    const auto& event = scratch->events[i];
    if (!event.note || event.note > 127 || event.startTick >= PhraseRuntime::kTicksPerBar) continue;
    // Snap to the nearest sixteenth, keeping a half-step swing on its beat.
    // The first onset wins if several events land in one monophonic cell.
    const int cell = ((event.startTick + (ticks - 1) / 2) / ticks) % SEQ_STEPS;
    auto& step = generated.steps[cell];
    if (step.note) continue;
    step.note = event.note;
    step.velocity = std::clamp<int>(event.velocity, 1, 127);
    step.gate = std::clamp<int>((event.durationSubticks + subticks / 2) / subticks, 1, 24);
    hasNotes = true;
  }
  if (!hasNotes) {
    UI::showToast("NO NOTES, TRY AGAIN", 1100);
    return true;
  }
  if (GroovePuterUndo::commitDxPattern(dxTrack(), slot, generated, audio_guard_))
    UI::showToast("DX GENERATED", 800);
  return true;
}

bool PatternEditPage::nextSlotAvailable() const {
  if (isDx()) return dxTrack().selected < 16 && dxTrack().selected % 8 != 7;
  return mini_acid_.current303PatternIndex(voice_index_) + 1 <
         Bank<SynthPattern>::kPatterns;
}

int PatternEditPage::playheadPair() const {
  if (!pair_view_ || !nextSlotAvailable()) return 0;
  return mini_acid_.pairPlayPhase(voice_index_) == 1 ? 1 : 0;
}

const SynthPattern& PatternEditPage::dxGrid(int offset) const {
  const auto& track = dxTrack();
  auto& view = dx_view_[offset];
  const int slot = track.selected + offset;
  for (int i = 0; i < SEQ_STEPS; ++i) {
    const DxStep step = slot < 16 ? track.patterns[slot].steps[i] : DxStep{};
    view.steps[i].note = step.note ? static_cast<int8_t>(step.note) : -1;
    view.steps[i].velocity = step.velocity;
  }
  return view;
}

const SynthPattern& PatternEditPage::slotNPattern() const {
  if (isDx()) return dxGrid(0);
  if (pair_view_ && mini_acid_.pairPlayActive(voice_index_)) {
    return mini_acid_.sceneManager().getSynthPattern(
        voice_index_,
        gridSourceSlot(0, true, mini_acid_.pairPlayPhase(voice_index_),
                       mini_acid_.current303PatternIndex(voice_index_)));
  }
  return mini_acid_.synthPatternForDisplay(voice_index_);
}

// The pattern slot that edits, copy and the cursor act on: N, or N+1 while the
// cursor is on rows 3-4 of the pair view.
int PatternEditPage::editPatternIndex() const {
  if (isDx()) return dxTrack().selected + (cursorOnNextSlot() ? 1 : 0);
  const int current = mini_acid_.current303PatternIndex(voice_index_);
  return cursorOnNextSlot() ? current + 1 : current;
}

void PatternEditPage::formatEditAddress(char* address, size_t size) const {
  const int slot = editPatternIndex();
  if (isDx()) {
    std::snprintf(address, size, "DX %c%d", 'A' + slot / 8, 1 + slot % 8);
  } else {
    formatPatternAddressParts(address, size, mini_acid_.currentPageIndex(),
                              mini_acid_.current303BankIndex(voice_index_), slot);
  }
}

// NEXT and GO are voice-local and bound to the selected slot, even while
// pair playback alternates. The second row group has its own edit target.
bool PatternEditPage::blockOtherSlotDevelopment(const UIEvent& event) const {
  if (!cursorOnNextSlot()) return false;
  namespace Develop = GroovePuterMaterialDevelopmentUx;
  if ((!note_entry_mode_ && Develop::isDevelopEvent(event)) ||
      Develop::isVaryEvent(event) || Develop::isGoEvent(event, mini_acid_, voice_index_)) {
    UI::showToast("SELECT SLOT FIRST", 1200);
    return true;
  }
  return false;
}

bool PatternEditPage::togglePairView() {
  pair_view_ = !pair_view_;
  cursor_next_ = false;
  focus_ = Focus::Steps;
  if (has_selection_) clearSelection();
  resetNoteHoldTracking();
  UI::showToast(pair_view_ ? "PAIR VIEW: ON" : "PAIR VIEW: OFF", 900);
  return true;
}

bool PatternEditPage::togglePairPlay() {
  MiniAcid::PairPlayResult result = MiniAcid::PairPlayResult::Stopped;
  const auto toggle = [&]() { result = mini_acid_.togglePairPlay(voice_index_); };
  if (audio_guard_) audio_guard_(toggle);
  else toggle();
  switch (result) {
    case MiniAcid::PairPlayResult::Started: {
      char toast[40];
      const int n = mini_acid_.pairPlayBaseSlot(voice_index_) + 1;
      std::snprintf(toast, sizeof(toast), "PAIR PLAY %d+%d", n, n + 1);
      UI::showToast(toast, 900);
      break;
    }
    case MiniAcid::PairPlayResult::Stopped:
      UI::showToast("PAIR PLAY: OFF", 900);
      break;
    case MiniAcid::PairPlayResult::SongOn:
      UI::showToast("PAIR PLAY: SONG OFF FIRST", 1200);
      break;
    case MiniAcid::PairPlayResult::NotSteps:
      UI::showToast("PAIR PLAY: STEPS ONLY", 1200);
      break;
    case MiniAcid::PairPlayResult::SaveFirst:
      UI::showToast("PAIR PLAY: SAVE FIRST", 1200);
      break;
    case MiniAcid::PairPlayResult::GoQueued:
      UI::showToast("PAIR PLAY: GO QUEUED", 1200);
      break;
    case MiniAcid::PairPlayResult::NoNextSlot:
      UI::showToast("PAIR PLAY: NO NEXT SLOT", 1200);
      break;
    case MiniAcid::PairPlayResult::RefreshFailed:
      UI::showToast("PAIR PLAY: REFRESH FAILED", 1200);
      break;
  }
  return true;
}

// Plain L: off -> view on, then play (a refusal keeps the view and its toast
// is the last one shown). On -> view off, then stop play if it runs.
bool PatternEditPage::togglePairViewAndPlay() {
  if (pair_view_) {
    togglePairView();
    if (mini_acid_.pairPlayActive(voice_index_)) togglePairPlay();
    return true;
  }
  togglePairView();
  return togglePairPlay();
}

// Up/Down over the visible rows. Rows 3-4 are slot N+1 and do not exist for
// slot 8. Crossing from one slot to the other ends a selection; extending a
// selection never crosses, so a selection always belongs to one slot.
bool PatternEditPage::moveGridRow(int delta, bool extendSelection) {
  const int step = activePatternStep();
  const int slotRow = step / kPatternStepColumns;
  const int col = step % kPatternStepColumns;
  const bool onNext = cursorOnNextSlot();
  const int rows = pair_view_ && nextSlotAvailable() ? 2 * kPatternStepRows
                                                     : kPatternStepRows;
  int row = (onNext ? kPatternStepRows : 0) + slotRow + delta;
  row = std::max(0, std::min(rows - 1, row));
  const bool toNext = row >= kPatternStepRows;
  if (toNext != onNext) {
    if (extendSelection) return true;
    if (has_selection_) clearSelection();
  }
  cursor_next_ = toNext;
  pattern_edit_cursor_ =
      (row % kPatternStepRows) * kPatternStepColumns + col;
  return true;
}

bool PatternEditPage::handleEventLegacy(UIEvent& ui_event) {
  // B2 generation receipts use the same bounded Synth Pattern before-
  // image as R3 manual edits, but a distinct Generation kind. Handle
  // only that exact payload here so a full B1 generation receipt is
  // not misread as a Pattern Editor receipt.
  if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
      ui_event.app_event_type == GROOVEPUTER_APP_EVENT_UNDO) {
    if (isDx()) return undoDxSteps();
    using GroovePuterUndo::SynthPatternUndoPayload;
    using GroovePuterUndo::UndoKind;
    using GroovePuterUndo::UndoResult;
    auto& owner = GroovePuterUndo::undoOwner();
    // Plain G uses the B1 quantized-generation receipt. Handle that exact
    // larger payload first; the legacy/fallback G path below uses the compact
    // SynthPattern receipt. Size discrimination prevents cross-decoding.
    if (owner.kind() == UndoKind::Generation &&
        owner.payloadSize() == GroovePuterRhythm::quantizedGenerationUndoPayloadSize()) {
      const bool redo = owner.nextIsRedo();
      UndoResult result = UndoResult::NothingToUndo;
      withAudioGuard([&]() {
        result = GroovePuterRhythm::toggleLastQuantizedGeneration(mini_acid_);
      });
      switch (result) {
        case UndoResult::Restored:
          UI::showToast(redo ? "REDO: GENERATION" : "UNDO: GENERATION", 900);
          return true;
        case UndoResult::NothingToUndo:
          UI::showToast("NOTHING TO UNDO", 800);
          return true;
        case UndoResult::ContextUnavailable:
          UI::showToast(redo ? "REDO: STOP OR WAIT" : "UNDO: STOP OR WAIT", 1000);
          return true;
        case UndoResult::TargetUnavailable:
          return false;
        case UndoResult::Expired:
          UI::showToast("UNDO EXPIRED", 900);
          return true;
        case UndoResult::KindMismatch:
        default:
          return false;
      }
    }
    if (owner.kind() == UndoKind::Generation &&
        owner.payloadSize() == sizeof(SynthPatternUndoPayload)) {
      const bool redo = owner.nextIsRedo();
      const uint32_t committedRevision = owner.committedRevision();
      const auto* pending =
          GroovePuterRhythm::QuantizedGenerationDetail::
              pendingAudibleActivation(mini_acid_);
      const bool matchingPending = pending != nullptr &&
          pending->committedRevision == committedRevision;
      if (mini_acid_.isPlaying() && (redo || !matchingPending)) {
        UI::showToast(redo ? "REDO: STOP OR WAIT" : "UNDO: STOP OR WAIT", 1000);
        return true;
      }
      const UndoResult result =
          owner.togglePrepared<SynthPatternUndoPayload>(
              UndoKind::Generation,
              [&](const SynthPatternUndoPayload& receipt) {
                return GroovePuterUndo::synthPatternUndoTargetAvailable(
                    mini_acid_.sceneManager(), receipt);
              },
              [&](SynthPatternUndoPayload& receipt) {
                const auto exchange = [&]() {
                  GroovePuterUndo::exchangeSynthPatternUndo(
                      mini_acid_.sceneManager(), receipt);
                  (void)mini_acid_.refreshPatternRuntimeEvents(
                      receipt.synthIndex, receipt.bankIndex, receipt.patternIndex);
                };
                if (audio_guard_) audio_guard_(exchange);
                else exchange();
              });
      if (result == UndoResult::Restored && mini_acid_.isPlaying() && !redo) {
        GroovePuterRhythm::QuantizedGenerationDetail::
            cancelPendingGenerationActivationForRevision(
                mini_acid_, committedRevision);
      }
      switch (result) {
        case UndoResult::Restored:
          UI::showToast(redo ? "REDO: GENERATION" : "UNDO: GENERATION", 900);
          return true;
        case UndoResult::NothingToUndo:
          UI::showToast("NOTHING TO UNDO", 800);
          return true;
        case UndoResult::ContextUnavailable:
        case UndoResult::TargetUnavailable:
          return false;
        case UndoResult::Expired:
          UI::showToast("UNDO EXPIRED", 900);
          return true;
        case UndoResult::KindMismatch:
        default:
          return false;
      }
    }
  }
  using GroovePuterUndo::PatternEdit::adjustFxParam;
  using GroovePuterUndo::PatternEdit::adjustNote;
  using GroovePuterUndo::PatternEdit::adjustOctave;
  using GroovePuterUndo::PatternEdit::clearStep;
  using GroovePuterUndo::PatternEdit::cycleFx;
  using GroovePuterUndo::PatternEdit::rotate;
  using GroovePuterUndo::PatternEdit::setAccent;
  using GroovePuterUndo::PatternEdit::setSlide;

  // Paste is a persistent Pattern edit. Build the complete destination on the
  // prepared copy, then publish one receipt and perform one bounded COMMIT.
  if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
      ui_event.app_event_type == GROOVEPUTER_APP_EVENT_PASTE) {
    if (!SharedMelodyBarClipboard::holdsSteps()) {
      char msg[36];
      if (SharedMelodyBarClipboard::hasBar()) {
        std::snprintf(msg, sizeof(msg), "MEL > STEPS %d: ALT+R", editPatternIndex() + 1);
        UI::showToast(msg, 1400);
      } else {
        UI::showToast("CLIPBOARD EMPTY", 900);
      }
      return true;
    }
    const auto& clip = g_pattern_step_clipboard;
    const bool area = clip.has_data &&
        SharedMelodyBarClipboard::kind() == SharedMelodyBarClipboard::Kind::Steps;
    if (!area && !g_pattern_clipboard.has_pattern) {
      UI::showToast("CLIPBOARD EMPTY", 900);
      return true;
    }
    const int rows = area ? clip.rows : kPatternStepRows;
    const int cols = area ? clip.cols : kPatternStepColumns;
    int startRow = 0, startCol = 0;
    int endRow = kPatternStepRows - 1, endCol = kPatternStepColumns - 1;
    if (has_selection_) {
      getSelectionBounds(startRow, endRow, startCol, endCol);
    } else if (rows != kPatternStepRows || cols != kPatternStepColumns) {
      // A whole slot always lands at step 1 when the frame was dismissed.
      startRow = activePatternStep() / kPatternStepColumns;
      startCol = activePatternStep() % kPatternStepColumns;
    }
    if (startRow + rows > endRow + 1 || startCol + cols > endCol + 1) {
      UI::showToast("STEPS: BLOCK DOES NOT FIT", 1100);
      return true;
    }
    const auto result = commitPatternMutation([&](auto& dst) {
      auto put = [&](int index, const SynthStep& source, uint8_t gate) {
        if constexpr (std::is_same_v<std::decay_t<decltype(dst)>, DxPattern>) {
          dst.steps[index] = {static_cast<uint8_t>(std::max<int>(0, source.note)),
                              static_cast<uint8_t>(std::clamp<int>(source.velocity, 1, 127)),
                              gate};
        } else {
          dst.steps[index] = source;
        }
      };
      if (area) {
        int idx = 0;
        for (int r = 0; r < clip.rows; ++r) {
          for (int c = 0; c < clip.cols; ++c) {
            put((startRow + r) * kPatternStepColumns + startCol + c,
                clip.steps[idx], clip.gates[idx]);
            ++idx;
          }
        }
      } else {
        const SynthPattern& src = g_pattern_clipboard.pattern;
        for (int i = 0; i < SEQ_STEPS; ++i) put(i, src.steps[i], DxStep{}.gate);
      }
    });
    if (result == PatternMutationResult::Invalid) {
      UI::showToast("STEPS: PASTE FAILED", 1100);
      return true;
    }
    char address[8], message[40];
    formatEditAddress(address, sizeof(address));
    std::snprintf(message, sizeof(message), "STEPS %s S%02d %s", address,
                  startRow * kPatternStepColumns + startCol + 1,
                  result == PatternMutationResult::Committed ? "PASTED" : "UNCHANGED");
    UI::showToast(message, 800);
    if (has_selection_) clearSelection();
    return true;
  }

  if (ui_event.event_type != GROOVEPUTER_KEY_DOWN) {
    return handleEventLegacyUnowned(ui_event);
  }

  const int nav = UIInput::navCode(ui_event);
  char key = ui_event.key;
  if (key == 0 && ui_event.scancode >= GROOVEPUTER_F1 &&
      ui_event.scancode <= GROOVEPUTER_F8) {
    key = static_cast<char>('1' + (ui_event.scancode - GROOVEPUTER_F1));
  }
  const char lowerKey = key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(key)))
      : 0;
  const bool isBackspace = key == '\b' || key == 0x7F;

  // R2 owns Reset Pattern and the existing application Undo implementation.
  // Ctrl+Backspace clears the whole pattern in one undo step, before any
  // selection is considered. Alt+Backspace is DISCARD and is consumed in
  // handleEvent() before this point.
  if (ui_event.ctrl && isBackspace) {
    if (isDx()) {
      commitDxMutation([](DxPattern& pattern) { pattern = {}; });
      clearSelection();
      UI::showToast("PATTERN CLEARED  CTRL+Z UNDO", 900);
      return true;
    }
    if (cursorOnNextSlot()) {
      UI::showToast("CLEAR: ROWS 1-2 ONLY", 900);
      return true;
    }
    return handleEventLegacyUnowned(ui_event);
  }

  auto prepareSelectionOrCursor = [&](auto&& edit) {
    if (patternRowFocused()) focusPatternSteps();
    else ensureStepFocus();

    if (has_selection_) {
      int min_row, max_row, min_col, max_col;
      getSelectionBounds(min_row, max_row, min_col, max_col);
      return commitPatternMutation([&](auto& pattern) {
        for (int r = min_row; r <= max_row; ++r) {
          for (int c = min_col; c <= max_col; ++c) {
            // A selection changes notes only: rests and ties keep their content, and
            // a note is never pushed out of range into a rest (editSelectedNote).
            GroovePuterUndo::PatternEdit::editSelectedNote(
                pattern, r * kPatternStepColumns + c, edit);
          }
        }
      });
    }

    const int step = activePatternStep();
    return commitPatternMutation(
        [&](auto& pattern) { edit(pattern, step); });
  };

  // Alt+L/R is the existing rotate command. Ctrl+J/K gives the same
  // operation a consistent binding on both STEPS and the drum grid.
  int rotation = GroovePuterLiveControl::rotateChord(ui_event);
  if (!rotation && ui_event.alt &&
      (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT))
    rotation = nav == GROOVEPUTER_RIGHT ? 1 : -1;
  if (rotation) {
    // Existing manual edits publish immediately through the bounded Pattern
    // owner. Refuse when another material publication owns the next boundary.
    if (mini_acid_.songModeEnabled()) {
      UI::showToast("ROTATE: SONG OFF FIRST", 1000);
      return true;
    }
    if (!isDx() && (mini_acid_.isPageLoading() ||
        GroovePuterRhythm::hasPendingQuantizedGeneration(mini_acid_) ||
        mini_acid_.hasPendingMaterial(voice_index_) ||
        mini_acid_.isGoQueued(voice_index_))) {
      UI::showToast("ROTATE: NEXT/GEN BUSY", 1000);
      return true;
    }
    // Even a clean but retained Working Pattern would shadow the newly
    // rotated accepted slot in the grid; accept/discard it first.
    if (!isDx() && (mini_acid_.currentWorking303Pattern(voice_index_) ||
        mini_acid_.hasUnsavedWorkingMelody(voice_index_))) {
      UI::showToast("ROTATE: SAVE FIRST", 1000);
      return true;
    }
    if (!isDx() && mini_acid_.isMelodySlot(voice_index_,
                               mini_acid_.current303BankIndex(voice_index_),
                               editPatternIndex())) {
      UI::showToast("ROTATE: STEPS ONLY", 1000);
      return true;
    }
    const PatternMutationResult result = commitPatternMutation(
        [&](auto& pattern) { rotate(pattern, rotation); });
    if (result == PatternMutationResult::Committed) {
      if (has_selection_) clearSelection();
      resetNoteHoldTracking();
      UI::showToast(rotation < 0 ? "ROTATE -1 CTRL+Z" : "ROTATE +1 CTRL+Z", 900);
    } else {
      UI::showToast(result == PatternMutationResult::NoChange
                        ? "ROTATE: NO CHANGE" : "ROTATE FAILED", 900);
    }
    return true;
  }

  // Meta arrows preserve the legacy note/octave semantics, but prepare the
  // whole selected edit before publishing Undo/revision state.
  if (ui_event.meta) {
    switch (nav) {
      case GROOVEPUTER_UP:
        prepareSelectionOrCursor(
            [&](auto& pattern, int step) { adjustNote(pattern, step, 1); });
        return true;
      case GROOVEPUTER_DOWN:
        prepareSelectionOrCursor(
            [&](auto& pattern, int step) { adjustNote(pattern, step, -1); });
        return true;
      case GROOVEPUTER_LEFT:
        prepareSelectionOrCursor(
            [&](auto& pattern, int step) { adjustOctave(pattern, step, -1); });
        return true;
      case GROOVEPUTER_RIGHT:
        prepareSelectionOrCursor(
            [&](auto& pattern, int step) { adjustOctave(pattern, step, 1); });
        return true;
      default:
        break;
    }
  }

  const bool keyA = lowerKey == 'a' || ui_event.scancode == GROOVEPUTER_A;
  const bool keyS = lowerKey == 's' || ui_event.scancode == GROOVEPUTER_S;
  const bool keyZ = lowerKey == 'z' || ui_event.scancode == GROOVEPUTER_Z;
  const bool keyX = lowerKey == 'x' || ui_event.scancode == GROOVEPUTER_X;
  const bool keyG = lowerKey == 'g' || ui_event.scancode == GROOVEPUTER_G;
  const bool keyF = lowerKey == 'f' || ui_event.scancode == GROOVEPUTER_F;
  const bool keyV = lowerKey == 'v' || ui_event.scancode == GROOVEPUTER_V;

  // The retained Ctrl+V handler recursively calls the retained handler after
  // macro-renaming. Intercept it here so Paste cannot bypass R3 ownership.
  if (keyV && ui_event.ctrl) {
    UIEvent appEvent = ui_event;
    appEvent.event_type = GROOVEPUTER_APPLICATION_EVENT;
    appEvent.app_event_type = GROOVEPUTER_APP_EVENT_PASTE;
    return handleEventLegacy(appEvent);
  }

  if (isDx() && ((keyS && (ui_event.alt || ui_event.ctrl)) ||
                 (keyA && ui_event.alt) || keyF || keyG)) {
    // There is no 303 slide, accent, retrigger or alternate generator on DX.
    return true;
  }

  if (keyS) {
    if (ui_event.alt || ui_event.ctrl) {
      if (patternRowFocused()) focusPatternSteps();
      else ensureStepFocus();
      if (has_selection_) {
        int min_row, max_row, min_col, max_col;
        getSelectionBounds(min_row, max_row, min_col, max_col);
        commitPatternMutation([&](SynthPattern& pattern) {
          const bool target = !pattern.steps[min_row * kPatternStepColumns + min_col].slide;
          for (int r = min_row; r <= max_row; ++r) {
            for (int c = min_col; c <= max_col; ++c) {
              setSlide(pattern, r * kPatternStepColumns + c, target);
            }
          }
        });
      } else {
        const int step = activePatternStep();
        commitPatternMutation([&](SynthPattern& pattern) {
          GroovePuterUndo::PatternEdit::toggleSlide(pattern, step);
        });
      }
    } else {
      prepareSelectionOrCursor(
          [&](auto& pattern, int step) { adjustOctave(pattern, step, 1); });
    }
    return true;
  }

  if (keyA) {
    if (ui_event.ctrl && !ui_event.alt) {
      // Ctrl+A: select the whole pattern (Alt+A toggles accent).
      if (patternRowFocused()) focusPatternSteps();
      else ensureStepFocus();
      selection_start_step_ = 0;
      pattern_edit_cursor_ = SEQ_STEPS - 1;
      has_selection_ = true;
      selection_locked_ = false;
      UI::showToast("", 0);  // Keep the selection address and copy hint visible.
      return true;
    }
    if (ui_event.alt) {
      if (patternRowFocused()) focusPatternSteps();
      else ensureStepFocus();
      if (has_selection_) {
        int min_row, max_row, min_col, max_col;
        getSelectionBounds(min_row, max_row, min_col, max_col);
        commitPatternMutation([&](SynthPattern& pattern) {
          const bool target = !pattern.steps[min_row * kPatternStepColumns + min_col].accent;
          for (int r = min_row; r <= max_row; ++r) {
            for (int c = min_col; c <= max_col; ++c) {
              setAccent(pattern, r * kPatternStepColumns + c, target);
            }
          }
        });
      } else {
        const int step = activePatternStep();
        commitPatternMutation([&](SynthPattern& pattern) {
          GroovePuterUndo::PatternEdit::toggleAccent(pattern, step);
        });
      }
    } else {
      prepareSelectionOrCursor(
          [&](auto& pattern, int step) { adjustNote(pattern, step, 1); });
    }
    return true;
  }

  if (keyZ) {
    prepareSelectionOrCursor(
        [&](auto& pattern, int step) { adjustNote(pattern, step, -1); });
    return true;
  }

  // X and F are plain keys here: Ctrl+X/Ctrl+F must not run the octave/retrig edit.
  if (keyX && !ui_event.ctrl) {
    prepareSelectionOrCursor(
        [&](auto& pattern, int step) { adjustOctave(pattern, step, -1); });
    return true;
  }

  // C keeps B2's legacy/fallback musical generator but joins the one
  // bounded activation contract. STOP commits and is audible immediately.
  // PLAY arms the old Pattern as audible truth, commits the new Pattern now,
  // then releases that overlay only at BAR_START.
  if (keyG) {
    if (UI::rejectLegacyGeneration()) return true;
    if (cursorOnNextSlot()) {
      UI::showToast("G: ROWS 1-2 ONLY", 900);
      return true;
    }
    using GroovePuterUndo::SynthPatternUndoPayload;
    using GroovePuterUndo::UndoKind;

    SceneManager& manager = mini_acid_.sceneManager();
    SynthPatternUndoPayload before{};
    if (!GroovePuterUndo::captureCurrentSynthPatternUndo(
            manager, voice_index_, before)) {
      return true;
    }

    SynthPattern after = before.before;
    preparePatternEditorGeneration(mini_acid_, voice_index_, after);
    if (GroovePuterUndo::PatternEdit::samePattern(before.before, after)) {
      return true;
    }
    if (!GroovePuterUndo::synthPatternUndoTargetAvailable(manager, before)) {
      return true;
    }

    SynthPatternUndoPayload prepared = before;
    prepared.before = after;
    int activationSlot = -1;
    if (mini_acid_.isPlaying()) {
      const auto target = GroovePuterRhythm::QuantizedGenerationDetail::
          captureGenerationActivationTarget(manager);
      activationSlot = GroovePuterRhythm::QuantizedGenerationDetail::
          armCompactSynthActivation(
              mini_acid_, target, voice_index_, before.before);
      if (activationSlot < 0) {
        UI::showToast("GEN BUSY", 800);
        return true;
      }
    }

    const bool committed = GroovePuterUndo::undoOwner().commitPrepared(
        UndoKind::Generation, before, [&]() {
          withAudioGuard([&]() {
            GroovePuterUndo::restoreSynthPatternUndo(manager, prepared);
            (void)mini_acid_.refreshPatternRuntimeEvents(
                prepared.synthIndex, prepared.bankIndex, prepared.patternIndex);
          });
        });
    if (!committed) {
      if (activationSlot >= 0) {
        GroovePuterRhythm::QuantizedGenerationDetail::abortArmedActivation(
            activationSlot,
            GroovePuterRhythm::QuantizedGenerationStatus::Busy);
      }
      return true;
    }

    if (activationSlot >= 0) {
      GroovePuterRhythm::QuantizedGenerationDetail::completeArmedActivation(
          activationSlot,
          GroovePuterUndo::undoOwner().committedRevision());
      UI::showToast("GEN -> NEXT BAR", 1000);
    }
    return true;
  }

  if (keyF && !ui_event.ctrl) {
    ensureStepFocus();
    const int step = activePatternStep();
    uint8_t retrigCount = 0;
    const PatternMutationResult result = commitPatternMutation(
        [&](SynthPattern& pattern) {
          cycleFx(pattern, step);
          retrigCount =
              GroovePuterUndo::PatternEdit::effectiveRetrigCount(
                  pattern.steps[step]);
        });
    if (result == PatternMutationResult::Invalid) {
      UI::showToast("RETRIG FAILED", 800);
    } else if (retrigCount == 0) {
      UI::showToast("RETRIG OFF", 800);
    } else {
      char label[16];
      std::snprintf(label, sizeof(label), "RETRIG R%u",
                    static_cast<unsigned>(retrigCount));
      UI::showToast(label, 800);
    }
    return true;
  }

  if (isBackspace && has_selection_) {
    int min_row, max_row, min_col, max_col;
    getSelectionBounds(min_row, max_row, min_col, max_col);
    commitPatternMutation([&](auto& pattern) {
      for (int r = min_row; r <= max_row; ++r) {
        for (int c = min_col; c <= max_col; ++c) {
          clearStep(pattern, r * kPatternStepColumns + c);
        }
      }
    });
    clearSelection();
    UI::showToast("SELECTION CLEARED");
    return true;
  }

  if (isBackspace) {
    if (patternRowFocused()) focusPatternSteps();
    else ensureStepFocus();
    const int step = activePatternStep();
    commitPatternMutation(
        [&](auto& pattern) { clearStep(pattern, step); });
    return true;
  }

  return handleEventLegacyUnowned(ui_event);
}

int PatternEditPage::entryBaseNote() const {
  return kEntryBaseNote + kEntryOctaveSpan * entry_octave_shift_;
}

int PatternEditPage::noteForEntryKey(char key) const {
  const char lower = static_cast<char>(
      std::tolower(static_cast<unsigned char>(key)));
  const int lowerIndex = indexInKeyRow(lower, "asdfghjkl");
  if (lowerIndex >= 0) return entryBaseNote() + lowerIndex;
  const int upperIndex = indexInKeyRow(lower, "qwertyuiop");
  if (upperIndex >= 0) return entryBaseNote() + kEntryOctaveSpan + upperIndex;
  return -1;
}

void PatternEditPage::shiftEntryOctave(int delta) {
  const int shift = entry_octave_shift_ + delta;
  if (shift < kEntryOctaveShiftMin || shift > kEntryOctaveShiftMax) {
    UI::showToast(delta < 0 ? "ENTRY: LOWEST OCTAVE" : "ENTRY: HIGHEST OCTAVE",
                  700);
    return;
  }
  entry_octave_shift_ = shift;
  // The lower row's octave and the upper row's (one octave higher).
  const int low = entryBaseNote() / 12 - 1;
  char msg[24];
  std::snprintf(msg, sizeof(msg), "ENTRY OCT %d-%d", low, low + 1);
  UI::showToast(msg, 700);
}

void PatternEditPage::resetNoteHoldTracking() {
  last_note_key_ = 0;
  last_entered_step_ = -1;
  last_note_key_ms_ = 0;
  note_hold_active_ = false;
}

void PatternEditPage::advanceNoteEntryCursor() {
  focus_ = Focus::Steps;
  pattern_edit_cursor_ = (activePatternStep() + 1) % SEQ_STEPS;
}

void PatternEditPage::writeNoteEntryStep(int step, int note, bool continuation) {
  if (step < 0 || step >= SEQ_STEPS || note < 0 || note > 127) return;
  commitPatternMutation([&](auto& pattern) {
    pattern.steps[step].note = static_cast<int8_t>(note);
    if constexpr (std::is_same_v<std::decay_t<decltype(pattern)>, SynthPattern>) {
      if (continuation && last_entered_step_ >= 0 &&
          last_entered_step_ < SEQ_STEPS && last_entered_step_ != step) {
        pattern.steps[last_entered_step_].slide = true;
      }
      if (continuation) pattern.steps[step].slide = false;
    }
  });
}

bool PatternEditPage::handleNoteEntryKey(char key) {
  const int note = noteForEntryKey(key);
  if (note < 0) return false;
  if (note < kEntryNoteMin || note > kEntryNoteMax) {
    UI::showToast("NOTE OUT OF RANGE", 800);
    return true;
  }

  focus_ = Focus::Steps;
  if (has_selection_) {
    // NOTE ENTRY over a selection fills every selected step with this note.
    // One undoable edit; the selection stays so another note can follow.
    int min_row, max_row, min_col, max_col;
    getSelectionBounds(min_row, max_row, min_col, max_col);
    commitPatternMutation([&](auto& pattern) {
      for (int r = min_row; r <= max_row; ++r) {
        for (int c = min_col; c <= max_col; ++c) {
          auto& step = pattern.steps[r * kPatternStepColumns + c];
          step.note = static_cast<int8_t>(note);
          if constexpr (std::is_same_v<std::decay_t<decltype(step)>, SynthStep>)
            step.slide = false;
        }
      }
    });
    char msg[24];
    std::snprintf(msg, sizeof(msg), "FILLED %d STEPS",
                  (max_row - min_row + 1) * (max_col - min_col + 1));
    UI::showToast(msg, 800);
    return true;
  }

  const unsigned long now = millis();
  const char lower = static_cast<char>(
      std::tolower(static_cast<unsigned char>(key)));
  const unsigned long gap =
      last_note_key_ms_ == 0 ? 0 : now - last_note_key_ms_;

  bool continuation = false;
  if (lower == last_note_key_ && last_entered_note_ == note) {
    if (note_hold_active_ && gap <= kHoldRepeatMaxGapMs) {
      continuation = true;
    } else if (!note_hold_active_ &&
               gap >= kFirstHoldRepeatMinMs &&
               gap <= kFirstHoldRepeatMaxMs) {
      note_hold_active_ = true;
      continuation = true;
    }
  }

  const int cursorStep = activePatternStep();
  int writeStep = cursorStep;

  if (continuation) {
    if (last_entered_step_ < 0 || last_entered_step_ >= SEQ_STEPS - 1) {
      last_note_key_ms_ = now;
      return true;
    }
    writeStep = last_entered_step_ + 1;
  } else {
    note_hold_active_ = false;
  }

  writeNoteEntryStep(writeStep, note, continuation);
  last_note_key_ = lower;
  last_entered_note_ = note;
  last_entered_step_ = writeStep;
  last_note_key_ms_ = now;
  return true;
}

int PatternEditPage::stepSettingsFields() const {
  return isDx() ? 2 : kStepSettingsFields;
}

void PatternEditPage::openStepSettings() {
  if (!isDx() && mini_acid_.songVoiceDisplayState(voice_index_) !=
      MiniAcid::SongVoiceDisplayState::Pattern) {
    UI::showToast("STEP SETTINGS: STEPS ONLY", 1000);
    return;
  }
  if (patternRowFocused()) focusPatternSteps();
  else ensureStepFocus();
  step_settings_open_ = true;
  step_settings_field_ = 0;
  resetNoteHoldTracking();
}

void PatternEditPage::adjustStepSetting(int field, int direction) {
  if (field < 0 || field >= stepSettingsFields()) return;
  int first = activePatternStep();
  int min_row = 0, max_row = 0, min_col = 0, max_col = 0;
  const bool area = has_selection_;
  if (area) {
    getSelectionBounds(min_row, max_row, min_col, max_col);
    first = min_row * kPatternStepColumns + min_col;
  }
  if (isDx()) {
    commitDxMutation([&](DxPattern& pattern) {
      const DxStep anchor = pattern.steps[first];
      for (int i = 0; i < SEQ_STEPS; ++i) {
        if (area ? !isStepSelected(i) : i != first) continue;
        if (field == 0) {
          pattern.steps[i].velocity = GroovePuterUndo::StepSettingMarks::stepOnGrid(
              anchor.velocity, direction, kStepVelocityStep, kStepVelocityMin, kStepVelocityMax);
        } else {
          pattern.steps[i].gate = clampInt(anchor.gate + direction, 1, 24);
        }
      }
    });
    return;
  }
  const PatternMutationResult result = commitPatternMutation(
      [&](SynthPattern& pattern) {
        // The first step of the area decides the new value, so an area ends
        // up uniform (same rule as Alt+A / Alt+S).
        const SynthStep anchor = pattern.steps[first];
        for (int r = area ? min_row : first / kPatternStepColumns;
             r <= (area ? max_row : first / kPatternStepColumns); ++r) {
          for (int c = area ? min_col : first % kPatternStepColumns;
               c <= (area ? max_col : first % kPatternStepColumns); ++c) {
            SynthStep& st = pattern.steps[r * kPatternStepColumns + c];
            switch (field) {
              case 0:
                st.probability = static_cast<uint8_t>(
                    GroovePuterUndo::StepSettingMarks::stepOnGrid(
                        anchor.probability, direction, kStepProbStep,
                        kStepProbMin, kStepProbMax));
                break;
              case 1:
                st.timing = static_cast<int8_t>(clampInt(
                    anchor.timing + direction, kStepTimingMin,
                    kStepTimingMax));
                break;
              case 2:
                st.velocity = static_cast<uint8_t>(
                    GroovePuterUndo::StepSettingMarks::stepOnGrid(
                        anchor.velocity, direction, kStepVelocityStep,
                        kStepVelocityMin, kStepVelocityMax));
                break;
              default:
                st.ghost = !anchor.ghost;
                break;
            }
          }
        }
      });
  if (result == PatternMutationResult::Invalid) {
    UI::showToast("STEP EDIT FAILED", 800);
  }
}

void PatternEditPage::resetStepSetting(int field) {
  if (field < -1 || field >= stepSettingsFields()) return;
  if (isDx()) {
    commitDxMutation([&](DxPattern& pattern) {
      for (int i = 0; i < SEQ_STEPS; ++i) {
        if (has_selection_ ? !isStepSelected(i) : i != activePatternStep()) continue;
        if (field == 0 || field < 0) pattern.steps[i].velocity = DxStep{}.velocity;
        if (field == 1 || field < 0) pattern.steps[i].gate = DxStep{}.gate;
      }
    });
    return;
  }
  int first = activePatternStep();
  int min_row = first / kPatternStepColumns, max_row = min_row;
  int min_col = first % kPatternStepColumns, max_col = min_col;
  if (has_selection_) getSelectionBounds(min_row, max_row, min_col, max_col);
  const PatternMutationResult result = commitPatternMutation(
      [&](SynthPattern& pattern) {
        for (int r = min_row; r <= max_row; ++r) {
          for (int c = min_col; c <= max_col; ++c) {
            SynthStep& st = pattern.steps[r * kPatternStepColumns + c];
            if (field == 0 || field < 0)
              st.probability = GroovePuterUndo::StepSettingMarks::kDefaultProbability;
            if (field == 1 || field < 0)
              st.timing = GroovePuterUndo::StepSettingMarks::kDefaultTiming;
            if (field == 2 || field < 0)
              st.velocity = GroovePuterUndo::StepSettingMarks::kDefaultVelocity;
            if (field == 3 || field < 0) st.ghost = false;
          }
        }
      });
  if (result == PatternMutationResult::Invalid) {
    UI::showToast("STEP EDIT FAILED", 800);
  }
}

bool PatternEditPage::handleStepSettingsKey(const UIEvent& ui_event) {
  const bool esc = ui_event.key == 0x1B ||
                   ui_event.scancode == GROOVEPUTER_ESCAPE;
  const bool enter = ui_event.key == '\n' || ui_event.key == '\r';
  if (esc || enter) {
    step_settings_open_ = false;
    return true;
  }
  if (ui_event.key == '\b' || ui_event.key == 0x7F) {
    // Backspace resets the field to its default, Ctrl+Backspace all fields.
    resetStepSetting(ui_event.ctrl ? -1 : step_settings_field_);
    return true;
  }
  const int nav = UIInput::navCode(ui_event);
  if (nav == GROOVEPUTER_UP) {
    step_settings_field_ = static_cast<uint8_t>(
        (step_settings_field_ + stepSettingsFields() - 1) % stepSettingsFields());
  } else if (nav == GROOVEPUTER_DOWN) {
    step_settings_field_ = static_cast<uint8_t>(
        (step_settings_field_ + 1) % stepSettingsFields());
  } else if (nav == GROOVEPUTER_LEFT || ui_event.key == '-') {
    adjustStepSetting(step_settings_field_, -1);
  } else if (nav == GROOVEPUTER_RIGHT || ui_event.key == '=' ||
             ui_event.key == '+') {
    adjustStepSetting(step_settings_field_, 1);
  }
  // Modal: every other key is swallowed so a stray press cannot edit the grid.
  return true;
}

bool PatternEditPage::handleEvent(UIEvent& ui_event) {
  if (isDx()) {
    if (dxTrack().selected >= 16 || mini_acid_.isPageLoading()) return false;
    syncDxSlot();
    if (GroovePuterUndoUx::isUndoShortcut(ui_event)) return undoDxSteps();
  }
  // STEP SETTINGS is modal for keys. Application events (Ctrl+Z Undo, Paste)
  // are not keys and still reach their handlers below.
  if (ui_event.event_type == GROOVEPUTER_KEY_DOWN) {
    if (step_settings_open_) return handleStepSettingsKey(ui_event);
    if (isStepSettingsChord(ui_event)) {
      openStepSettings();
      return true;
    }
  }
  if (isDx() && GroovePuterMaterialDevelopmentUx::isDiscardEvent(ui_event)) {
    // DX edits go straight to the project. Discard must not become Delete.
    UI::showToast("DX: CTRL+Z UNDO", 900);
    return true;
  }
  if (!isDx()) {
    // Resolve modified commands before their unmodified base key. This keeps
    // Alt/Ctrl/Meta+Enter from falling through to GO while NEXT is available.
    if (GroovePuterMaterialAcceptUx::isAcceptEvent(ui_event)) {
      return GroovePuterMaterialAcceptUx::handleAccept(mini_acid_, voice_index_);
    }
    if (GroovePuterMaterialDevelopmentUx::isDiscardEvent(ui_event)) {
      return GroovePuterMaterialDevelopmentUx::handleDiscard(mini_acid_, voice_index_);
    }
    if (GroovePuterMaterialDevelopmentUx::isCancelEvent(ui_event, mini_acid_, voice_index_)) {
      return GroovePuterMaterialDevelopmentUx::handleCancel(mini_acid_, voice_index_);
    }
    if (blockOtherSlotDevelopment(ui_event)) return true;
    if (GroovePuterMaterialDevelopmentUx::isGoEvent(ui_event, mini_acid_, voice_index_)) {
      return GroovePuterMaterialDevelopmentUx::handleGo(mini_acid_, voice_index_);
    }

    if (GroovePuterMaterialDevelopmentUx::isDevelopEvent(ui_event) && !note_entry_mode_) {
      return GroovePuterMaterialDevelopmentUx::handleDevelop(
          mini_acid_, voice_index_, GroovePuterDevelopment::TransformationKind::Revoice);
    }
    if (GroovePuterMaterialDevelopmentUx::isVaryEvent(ui_event)) {
      return GroovePuterMaterialDevelopmentUx::handleDevelop(
          mini_acid_, voice_index_, GroovePuterDevelopment::TransformationKind::Connect);
    }
  }
  if (ui_event.event_type != GROOVEPUTER_KEY_DOWN) return handleEventLegacy(ui_event);

  char key = ui_event.key;
  if (key == 0 && ui_event.scancode >= GROOVEPUTER_F1 &&
      ui_event.scancode <= GROOVEPUTER_F8) {
    key = static_cast<char>('1' + (ui_event.scancode - GROOVEPUTER_F1));
  }
  // These letters also arrive as scancode-only UI events. NOTE ENTRY must
  // consume them as pitches before the command/legacy generation paths.
  if (key == 0 && (ui_event.scancode == GROOVEPUTER_G ||
                   ui_event.scancode == GROOVEPUTER_P ||
                   ui_event.scancode == GROOVEPUTER_L)) {
    key = ui_event.scancode == GROOVEPUTER_G ? 'g'
        : ui_event.scancode == GROOVEPUTER_P ? 'p' : 'l';
  }
  const char lowerKey = key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(key)))
      : 0;
  const int nav = UIInput::navCode(ui_event);
  const bool keyG =
      lowerKey == 'g' || ui_event.scancode == GROOVEPUTER_G;
  const bool gridArrow =
      nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT ||
      nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN;

  // N toggles an optional direct-note layer. Disabled means the complete legacy
  // key map remains unchanged.
  if (!ui_event.ctrl && !ui_event.meta && !ui_event.alt && lowerKey == 'n') {
    note_entry_mode_ = !note_entry_mode_;
    focus_ = Focus::Steps;
    if (has_selection_) clearSelection();
    resetNoteHoldTracking();
    UI::showToast(note_entry_mode_ ? "NOTE ENTRY: ON" : "NOTE ENTRY: OFF", 900);
    return true;
  }

  // Cardputer ADV reserves four punctuation-key positions as physical arrows.
  // Fn may additionally set meta=true, but HID navigation is authoritative in
  // either case. NOTE ENTRY owns the arrow scancode before legacy/meta routing.
  if (note_entry_mode_ && gridArrow && !ui_event.alt && !ui_event.ctrl) {
    focus_ = Focus::Steps;
    if (has_selection_) clearSelection();
    resetNoteHoldTracking();

    if (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN) {
      return moveGridRow(nav == GROOVEPUTER_UP ? -1 : 1, false);
    }
    const int step = activePatternStep();
    int row = step / kPatternStepColumns;
    int col = step % kPatternStepColumns;
    col = nav == GROOVEPUTER_LEFT
        ? (col + kPatternStepColumns - 1) % kPatternStepColumns
        : (col + 1) % kPatternStepColumns;
    pattern_edit_cursor_ = row * kPatternStepColumns + col;
    return true;
  }

  if (note_entry_mode_ && !ui_event.ctrl && !ui_event.meta && !ui_event.alt) {
    const bool isBackspace = key == '\b' || key == 0x7F;
    if (isBackspace && has_selection_) {
      // A selection is cleared as a whole, matching Backspace outside NOTE ENTRY.
      int min_row, max_row, min_col, max_col;
      getSelectionBounds(min_row, max_row, min_col, max_col);
      commitPatternMutation([&](auto& pattern) {
        for (int r = min_row; r <= max_row; ++r) {
          for (int c = min_col; c <= max_col; ++c) {
            GroovePuterUndo::PatternEdit::clearStep(pattern, r * kPatternStepColumns + c);
          }
        }
      });
      clearSelection();
      UI::showToast("SELECTION CLEARED");
      resetNoteHoldTracking();
      return true;
    }
    if (isBackspace) {
      const int step = activePatternStep();
      commitPatternMutation([&](auto& pattern) {
        GroovePuterUndo::PatternEdit::clearStep(pattern, step);
      });
      resetNoteHoldTracking();
      return true;
    }

    if (key == '\n' || key == '\r') {
      advanceNoteEntryCursor();
      resetNoteHoldTracking();
      return true;
    }

    // Cardputer reserves ;/: as the physical Up-arrow position. C is the
    // reachable NOTE ENTRY command for copying the last entered pitch to the
    // current step; Ctrl+C remains the normal clipboard command outside this
    // unmodified local branch.
    if (lowerKey == 'c') {
      if (last_entered_note_ >= 0) {
        const int step = activePatternStep();
        writeNoteEntryStep(step, last_entered_note_, false);
        last_entered_step_ = step;
        last_note_key_ = 0;
        last_note_key_ms_ = millis();
        note_hold_active_ = false;
        return true;
      }
      UI::showToast("NO LAST NOTE", 700);
      return true;
    }

    // -/= move the entry row one octave, as they do for PERFORM. Only inside
    // NOTE ENTRY: outside it these keys keep their own meaning.
    if (key == '-' || key == '=') {
      shiftEntryOctave(key == '-' ? -1 : 1);
      resetNoteHoldTracking();
      return true;
    }

    if (handleNoteEntryKey(key)) return true;

    // Any other local command ends hold inference so a later press cannot be
    // mistaken for a held-key repeat. The last entered pitch is intentionally
    // retained so C can still recall it after navigation.
    resetNoteHoldTracking();
  }

  if (isDx()) {
    if (ui_event.ctrl && !ui_event.alt && !ui_event.meta &&
        (lowerKey == 'c' || ui_event.scancode == GROOVEPUTER_C)) {
      UIEvent copy = ui_event;
      copy.event_type = GROOVEPUTER_APPLICATION_EVENT;
      copy.app_event_type = GROOVEPUTER_APP_EVENT_COPY;
      return handleEventLegacyUnowned(copy);
    }
    if (!ui_event.ctrl && !ui_event.alt && !ui_event.meta) {
      if (keyG) return generateDxSteps();
      if (lowerKey == 'b' || ui_event.scancode == GROOVEPUTER_B) {
        setBankIndex((activeBankCursor() + 1) % kBankCount);
        return true;
      }
      if (UIInput::isConfirm(ui_event)) {
        commitDxMutation([&](DxPattern& pattern) {
          auto& step = pattern.steps[activePatternStep()];
          step.note = step.note ? 0 : 60;
        });
        return true;
      }
    }
  }

  // L: pair view AND pair play as one toggle (outside NOTE ENTRY, where L is
  // a pitch). Ctrl+L does nothing here.
  if (!note_entry_mode_ && lowerKey == 'l' &&
      !ui_event.ctrl && !ui_event.meta && !ui_event.alt) {
    return ui_event.repeat || togglePairViewAndPlay();
  }
  if (!note_entry_mode_ && lowerKey == 'l' && ui_event.ctrl) {
    return true;
  }

  if (!note_entry_mode_ && lowerKey == 'p' &&
      !ui_event.ctrl && !ui_event.meta && !ui_event.alt) {
    const auto level = GroovePuterState::cycleGenerationLevel();
    UI::showToast(GroovePuterState::generationStyleName(level), 1200);
    return true;
  }

  // Outside NOTE ENTRY, plain G rerolls only this physical synth voice through
  // the active Genre/recipe/P-level/harmony context. Drums and the other synth
  // remain owned by their current patterns. Modified editor commands remain in
  // the retained legacy handler.
  if (!note_entry_mode_ && keyG &&
      !ui_event.ctrl && !ui_event.meta && !ui_event.alt) {
    if (UI::rejectLegacyGeneration()) return true;
    if (cursorOnNextSlot()) {
      UI::showToast("G: ROWS 1-2 ONLY", 900);
      return true;
    }
    // GEN panel TARGET MELODY: the phrase goes into this synth's Melody.
    if (GroovePuterState::generationTarget() ==
        GroovePuterState::GenerationTarget::Melody) {
      return SynthSequencerPage::generateMelodyFor(mini_acid_, audio_guard_,
                                                   voice_index_);
    }
    using GroovePuterRhythm::QuantizedGenerationResult;
    QuantizedGenerationResult result = QuantizedGenerationResult::Failed;
    const auto generate = [&]() {
      result = GroovePuterRhythm::regenerateSynthWithQuantizedCommit(
          mini_acid_, voice_index_);
    };
    if (mini_acid_.isPlaying()) {
      generate();
    } else {
      withAudioGuard(generate);
    }
    // B1 commitPrepared() is the sole persistent revision owner. Do not
    // advance Scene revision again here for CommittedNow.

    const char* label = "GEN FAILED";
    if (result == QuantizedGenerationResult::CommittedNow)
      label = "GENERATED";
    else if (result == QuantizedGenerationResult::PendingNextBar)
      label = "GEN -> NEXT BAR";
    else if (result == QuantizedGenerationResult::AttemptUnavailable)
      label = "GEN ATTEMPT FULL";
    else if (result == QuantizedGenerationResult::Busy)
      label = "GEN BUSY: WAIT";

    if (result == QuantizedGenerationResult::Failed) {
      const Scene& scene = mini_acid_.sceneManager().currentScene();
      LOG_WARN_UI("Synth G refused: voice=%d status=%u genre=%u recipe=%u rhythm=%u/%u level=%u page=%d",
                  voice_index_,
                  static_cast<unsigned>(GroovePuterRhythm::quantizedGenerationStatus()),
                  static_cast<unsigned>(scene.genre.generativeMode),
                  static_cast<unsigned>(scene.genre.recipe),
                  static_cast<unsigned>(scene.genre.rhythmSelectionMode),
                  static_cast<unsigned>(scene.genre.rhythmArchetypeId),
                  static_cast<unsigned>(GroovePuterState::currentGenerationLevel()),
                  mini_acid_.currentPageIndex());
    }
    UI::showToast(label, 1200);
    return true;
  }

  // On Cardputer the physical punctuation/arrow keys can carry meta=true
  // through Fn. Resolve Alt+vertical-arrow here before the retained meta-note
  // branch so Alt+Fn+Up/Down cannot accidentally edit pitch. Plain Alt+Up/Down
  // uses this same owner as well, leaving one authoritative Retrig-count path.
  if (!note_entry_mode_ && ui_event.alt &&
      (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN)) {
    if (isDx()) return true;
    ensureStepFocus();
    const int step = activePatternStep();
    const int delta = nav == GROOVEPUTER_UP ? 1 : -1;
    bool retrigActive = false;
    uint8_t retrigCount = 0;
    const PatternMutationResult result = commitPatternMutation(
        [&](SynthPattern& pattern) {
          retrigActive =
              GroovePuterUndo::PatternEdit::effectiveRetrigCount(
                  pattern.steps[step]) != 0;
          if (retrigActive) {
            GroovePuterUndo::PatternEdit::adjustFxParam(
                pattern, step, delta);
          }
          retrigCount =
              GroovePuterUndo::PatternEdit::effectiveRetrigCount(
                  pattern.steps[step]);
        });
    if (result == PatternMutationResult::Invalid) {
      UI::showToast("RETRIG FAILED", 800);
    } else if (!retrigActive) {
      UI::showToast("RETRIG OFF", 800);
    } else {
      char label[16];
      std::snprintf(label, sizeof(label), "RETRIG R%u",
                    static_cast<unsigned>(retrigCount));
      UI::showToast(label, 800);
    }
    return true;
  }

  // Global navigation, pattern rotation and meta note editing keep their
  // existing behavior. Only unmodified/selection arrows are grid-owned.
  if (UIInput::isGlobalNav(ui_event)) {
    return handleEventLegacy(ui_event);
  }

  if (gridArrow && !ui_event.alt && !ui_event.meta) {
    const bool extendSelection = ui_event.ctrl;
    if (extendSelection && selection_locked_) selection_locked_ = false;

    focus_ = Focus::Steps;
    if (selection_locked_ && has_selection_ && !extendSelection) {
      switch (nav) {
        case GROOVEPUTER_LEFT:  moveSelectionFrameBy(0, -1); break;
        case GROOVEPUTER_RIGHT: moveSelectionFrameBy(0, 1); break;
        case GROOVEPUTER_UP:    moveSelectionFrameBy(-1, 0); break;
        case GROOVEPUTER_DOWN:  moveSelectionFrameBy(1, 0); break;
        default: break;
      }
      return true;
    }

    if (extendSelection) updateSelection();

    if (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN) {
      return moveGridRow(nav == GROOVEPUTER_UP ? -1 : 1, extendSelection);
    }
    const int step = activePatternStep();
    int row = step / kPatternStepColumns;
    int col = step % kPatternStepColumns;
    col = nav == GROOVEPUTER_LEFT
        ? (col + kPatternStepColumns - 1) % kPatternStepColumns
        : (col + 1) % kPatternStepColumns;
    pattern_edit_cursor_ = row * kPatternStepColumns + col;
    return true;
  }

  // Q-I is the only keyboard path for slots 1-8 outside NOTE ENTRY. Selection
  // is runtime-only; optional chaining is a separate persistent Song edit.
  if (!note_entry_mode_ && !ui_event.ctrl && !ui_event.meta && !ui_event.alt) {
    int patternIdx = patternIndexFromKey(lowerKey);
    if (patternIdx < 0) {
      patternIdx = scancodeToPatternIndex(ui_event.scancode);
    }
    if (patternIdx >= 0) {
      if (isDx()) { selectDxSlot(bank_index_, patternIdx); return true; }
      if (mini_acid_.songModeEnabled()) return true;
      if (mini_acid_.hasUnsavedWorkingMelody(voice_index_) &&
          patternIdx != mini_acid_.display303LocalPatternIndex(voice_index_)) {
        UI::showToast("ALT+ENTER SAVE", 1200);
        return true;
      }
      cursor_next_ = false;
      setPatternCursor(patternIdx);
      withAudioGuard([&]() {
        mini_acid_.tryManual303TargetSwitch(voice_index_, patternIdx);
      });
      if (chaining_mode_) {
        const SongTrack track = voice_index_ == 0
            ? SongTrack::SynthA
            : SongTrack::SynthB;
        commitSongMutation([&](Song& song) {
          for (int row = 0; row < Song::kMaxPositions; ++row) {
            if (GroovePuterUndo::SongEdit::patternAt(song, row, track) == -1) {
              GroovePuterUndo::SongEdit::setPattern(song, row, track, patternIdx);
              break;
            }
          }
        });
      }
      focus_ = Focus::Steps;
      return true;
    }
  }

  // Bank selection has one unambiguous binding. Plain numbers remain global
  // track mutes; plain B falls through to the legacy handler which toggles banks.
  if (ui_event.ctrl && !ui_event.alt && !ui_event.meta &&
      (key == '1' || key == '2')) {
    const int bankIdx = bankIndexFromKey(key);
    bank_cursor_ = bankIdx;
    setBankIndex(bankIdx);
    focus_ = Focus::Steps;
    UI::showToast(bankIdx == 0 ? "Bank A (Ctrl+1)" : "Bank B (Ctrl+2)", 800);
    return true;
  }

  return handleEventLegacy(ui_event);
}

void PatternEditPage::setSongPositionBank(int bankIndex) {
  const int row = mini_acid_.currentSongPosition();
  if (row < 0) return;
  const SongTrack track = voice_index_ == 0 ? SongTrack::SynthA : SongTrack::SynthB;
  const bool changed = commitSongMutation([&](Song& song) {
    const int reference = GroovePuterUndo::SongEdit::patternAt(song, row, track);
    if (reference < 0) return;
    const int page = songPatternPage(reference);
    const int slot = songPatternIndexInBank(reference);
    GroovePuterUndo::SongEdit::setPattern(
        song, row, track, songPatternFromPageBankIndex(page, bankIndex, slot));
  });
  if (!changed) {
    UI::showToast("NO PATTERN AT THIS POSITION", 900);
    return;
  }
  bank_index_ = bankIndex;
  bank_cursor_ = bankIndex;
  UI::showToast(bankIndex == 0 ? "SONG POSITION: BANK A" : "SONG POSITION: BANK B", 900);
}
