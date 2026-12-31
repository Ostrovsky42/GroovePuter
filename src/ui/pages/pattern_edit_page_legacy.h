#include "pattern_edit_page.h"
#include "../components/step_timing_mark.h"
#include "../components/track_selector.h"
#include "../arrangement_style.h"

#include <cctype>
#include <string>
#include <utility>
#include "../ui_common.h"
#include "../melody_playhead.h"

#include "../retro_ui_theme.h"
#include "../ui_theme.h"
#include "../retro_widgets.h"
#include "../amber_ui_theme.h"
#include "../amber_widgets.h"
#include "../ui_clipboard.h"
#include "../ui_input.h"
#include "../layout_manager.h"
#include "../help_dialog_frames.h"
#include "../components/bank_selection_bar.h"
#include "../components/pattern_selection_bar.h"
#include "../../debug_log.h"
#include "../key_normalize.h"
#include "../../pattern/pattern_address.h"

#ifdef USE_RETRO_THEME
using namespace RetroTheme;
using namespace RetroWidgets;
#endif

namespace {
constexpr int kPatternStepColumns = 8;
constexpr int kPatternStepRows =
    (SEQ_STEPS + kPatternStepColumns - 1) / kPatternStepColumns;
static_assert(SEQ_STEPS > 0 && SEQ_STEPS <= 32,
              "Pattern editor supports up to 32 visible steps");
static_assert((SEQ_STEPS % kPatternStepColumns) == 0,
              "Pattern step count must fill complete eight-step rows");

inline IGfxColor voiceColor(int voiceIndex) {
  return UI::themePalette().voice(voiceIndex);
}

inline IGfxColor retroVoiceColor(int voiceIndex) {
  return (voiceIndex == 0) ? IGfxColor(NEON_CYAN) : IGfxColor(NEON_MAGENTA);
}

inline IGfxColor amberVoiceColor(int voiceIndex) {
  return (voiceIndex == 0) ? IGfxColor(AmberTheme::NEON_CYAN) : IGfxColor(AmberTheme::NEON_MAGENTA);
}

struct PatternStepAreaClipboard {
  bool has_data = false;
  int sourcePage = 0, sourceBank = 0, sourceSlot = 0, sourceStep = 0;
  int rows = 0;
  int cols = 0;
  SynthStep steps[SEQ_STEPS]{};
  // A/B have no gate field. Keep it alongside the shared rectangle so a
  // DX-to-DX paste preserves articulation, while A/B notes use the default.
  uint8_t gates[SEQ_STEPS]{};
};

PatternStepAreaClipboard g_pattern_step_clipboard;

inline std::string currentEngineName(MiniAcid& mini_acid, int voiceIndex) {
  std::string name = mini_acid.currentSynthEngineName(voiceIndex);
  if (name.empty()) name = "TB303";
  return name;
}

inline std::string makePatternPageTitle(MiniAcid& mini_acid, int voiceIndex, int pageIndex) {
  const std::string engine = currentEngineName(mini_acid, voiceIndex);
  char buf[48];
  std::snprintf(buf, sizeof(buf), "SYNTH %c %s P%d",
                (voiceIndex == 0 ? 'A' : 'B'),
                engine.c_str(),
                pageIndex + 1);
  return std::string(buf);
}

// Header title of the STEPS page. The title field of the header bar is 41 px
// (about 6 characters), so the pair view shows "A 1+2" instead of "303 A".
inline void formatPatternTitle(char* dst, size_t dstSize, int voiceIndex,
                               bool chaining, bool pairView, int slotNumber,
                               bool hasNext) {
  if (!dst || dstSize == 0) return;
  const char voice = voiceIndex == 0 ? 'A' : 'B';
  if (pairView) {
    if (hasNext) {
      std::snprintf(dst, dstSize, "%c %d+%d", voice, slotNumber, slotNumber + 1);
    } else {
      std::snprintf(dst, dstSize, "%c %d+-", voice, slotNumber);
    }
    return;
  }
  std::snprintf(dst, dstSize, "303 %c%s", voice, chaining ? " [CHAIN]" : "");
}

inline void formatPatternMode(char* dst, size_t dstSize,
                              int pageIndex, int bankIndex, int patternIndex,
                              const std::string& engine) {
  if (!dst || dstSize == 0) return;
  char address[8];
  formatPatternAddressParts(address, sizeof(address),
                            pageIndex, bankIndex, patternIndex);
  std::snprintf(dst, dstSize, "%s %s", address, engine.c_str());
}
} // namespace

PatternEditPage::PatternEditPage(IGfx& gfx, MiniAcid& mini_acid, AudioGuard audio_guard, int voice_index)
  : gfx_(gfx),
    mini_acid_(mini_acid),
    audio_guard_(audio_guard),
    voice_index_(voice_index),
    pattern_edit_cursor_(0),
    pattern_row_cursor_(0),
    bank_index_(0),
    bank_cursor_(0),
    focus_(Focus::Steps) {
  if (isDx()) {
    dx_view_ = std::make_unique<SynthPattern[]>(2);
    syncDxSlot();
    title_ = "SYNTH DX";
  } else {
    int idx = mini_acid_.current303PatternIndex(voice_index_);
    if (idx < 0 || idx >= Bank<SynthPattern>::kPatterns) idx = 0;
    pattern_row_cursor_ = idx;
    bank_index_ = mini_acid_.current303BankIndex(voice_index_);
    bank_cursor_ = bank_index_;
    title_ = makePatternPageTitle(mini_acid_, voice_index_, mini_acid_.currentPageIndex());
  }
  pattern_bar_ = std::make_shared<PatternSelectionBarComponent>("PATTERNS");
  bank_bar_ = std::make_shared<BankSelectionBarComponent>("BANK", "AB");
  PatternSelectionBarComponent::Callbacks pattern_callbacks;
  pattern_callbacks.onSelect = [this](int index) {
    if (isDx()) { selectDxSlot(bank_index_, index); return; }
    if (mini_acid_.songModeEnabled()) return;
    focusPatternRow();
    cursor_next_ = false;
    setPatternCursor(index);
    withAudioGuard([&]() { mini_acid_.tryManual303TargetSwitch(voice_index_, index); });
  };
  pattern_bar_->setCallbacks(std::move(pattern_callbacks));
  BankSelectionBarComponent::Callbacks bank_callbacks;
  bank_callbacks.onSelect = [this](int index) {
    focus_ = Focus::BankRow;
    bank_cursor_ = index;
    setBankIndex(index);
  };
  bank_bar_->setCallbacks(std::move(bank_callbacks));
}

int PatternEditPage::clampCursor(int cursorIndex) const {
  int cursor = cursorIndex;
  if (cursor < 0) cursor = 0;
  if (cursor >= Bank<SynthPattern>::kPatterns)
    cursor = Bank<SynthPattern>::kPatterns - 1;
  return cursor;
}

int PatternEditPage::activeBankCursor() const {
  int cursor = bank_cursor_;
  if (cursor < 0) cursor = 0;
  if (cursor >= kBankCount) cursor = kBankCount - 1;
  return cursor;
}

int PatternEditPage::patternIndexFromKey(char key) const {
  return qwertyToPatternIndex(key);
}

int PatternEditPage::bankIndexFromKey(char key) const {
  switch (key) {
    case '1': return 0;
    case '2': return 1;
    default: return -1;
  }
}

void PatternEditPage::setBankIndex(int bankIndex) {
  if (bankIndex < 0) bankIndex = 0;
  if (bankIndex >= kBankCount) bankIndex = kBankCount - 1;
  if (isDx()) { selectDxSlot(bankIndex, activePatternCursor()); return; }
  if (mini_acid_.songModeEnabled()) {
    setSongPositionBank(bankIndex);
    return;
  }
  if (bank_index_ == bankIndex) return;
  if (mini_acid_.hasUnsavedWorkingMelody(voice_index_)) {
    UI::showToast("ALT+ENTER SAVE", 1200);
    return;
  }
  bank_index_ = bankIndex;
  cursor_next_ = false;
  withAudioGuard([&]() { mini_acid_.tryManual303BankSwitch(voice_index_, bank_index_); });
}

void PatternEditPage::ensureStepFocus() {
  if (patternRowFocused() || focus_ == Focus::BankRow) focus_ = Focus::Steps;
}

int PatternEditPage::activePatternCursor() const {
  return clampCursor(pattern_row_cursor_);
}

int PatternEditPage::activePatternStep() const {
  int idx = pattern_edit_cursor_;
  if (idx < 0) idx = 0;
  if (idx >= SEQ_STEPS) idx = SEQ_STEPS - 1;
  return idx;
}

void PatternEditPage::setPatternCursor(int cursorIndex) {
  pattern_row_cursor_ = clampCursor(cursorIndex);
}

void PatternEditPage::focusPatternRow() {
  if (mini_acid_.songModeEnabled()) return;
  setPatternCursor(pattern_row_cursor_);
  focus_ = Focus::PatternRow;
}

void PatternEditPage::focusPatternSteps() {
  int row = pattern_edit_cursor_ / kPatternStepColumns;
  if (row < 0 || row >= kPatternStepRows) row = 0;
  pattern_edit_cursor_ = row * kPatternStepColumns + activePatternCursor();
  focus_ = Focus::Steps;
}

bool PatternEditPage::patternRowFocused() const {
  if (mini_acid_.songModeEnabled()) return false;
  return focus_ == Focus::PatternRow;
}

void PatternEditPage::movePatternCursor(int delta) {
  if (mini_acid_.songModeEnabled() && focus_ == Focus::PatternRow) {
    focus_ = Focus::Steps;
  }
  if (focus_ == Focus::BankRow) {
    int cursor = activeBankCursor();
    cursor = (cursor + delta) % kBankCount;
    if (cursor < 0) cursor += kBankCount;
    bank_cursor_ = cursor;
    return;
  }
  if (focus_ == Focus::PatternRow) {
    int cursor = activePatternCursor();
    cursor = (cursor + delta) % Bank<SynthPattern>::kPatterns;
    if (cursor < 0) cursor += Bank<SynthPattern>::kPatterns;
    pattern_row_cursor_ = cursor;
    return;
  }
  int idx = activePatternStep();
  int row = idx / kPatternStepColumns;
  int col = idx % kPatternStepColumns;
  col = (col + delta) % kPatternStepColumns;
  if (col < 0) col += kPatternStepColumns;
  pattern_edit_cursor_ = row * kPatternStepColumns + col;
}

void PatternEditPage::movePatternCursorVertical(int delta) {
  if (delta == 0) return;
  if (mini_acid_.songModeEnabled() && focus_ == Focus::PatternRow) {
    focus_ = Focus::Steps;
  }
  if (focus_ == Focus::BankRow) {
    if (delta > 0) {
      focus_ = mini_acid_.songModeEnabled() ? Focus::Steps : Focus::PatternRow;
    }
    return;
  }
  if (focus_ == Focus::PatternRow) {
    if (delta < 0) {
      bank_cursor_ = bank_index_;
      focus_ = Focus::BankRow;
      return;
    }
    int col = activePatternCursor();
    int targetRow = delta > 0 ? 0 : (kPatternStepRows - 1);
    pattern_edit_cursor_ = targetRow * kPatternStepColumns + col;
    focus_ = Focus::Steps;
    return;
  }
  int idx = activePatternStep();
  int row = idx / kPatternStepColumns;
  int col = idx % kPatternStepColumns;
  int newRow = row + delta;
  if (newRow < 0) {
    if (mini_acid_.songModeEnabled()) newRow = 0;
    else {
      focus_ = Focus::PatternRow;
      setPatternCursor(col);
      return;
    }
  }
  if (newRow >= kPatternStepRows) {
    if (mini_acid_.songModeEnabled()) newRow = kPatternStepRows - 1;
    else {
      focus_ = Focus::PatternRow;
      setPatternCursor(col);
      return;
    }
  }
  pattern_edit_cursor_ = newRow * kPatternStepColumns + col;
}

void PatternEditPage::startSelection() {
  has_selection_ = true;
  selection_locked_ = false;
  selection_start_step_ = activePatternStep();
}

void PatternEditPage::updateSelection() {
  if (!has_selection_) startSelection();
}

void PatternEditPage::clearSelection() {
  has_selection_ = false;
  selection_locked_ = false;
}

bool PatternEditPage::hasSelection() const {
  return has_selection_;
}

void PatternEditPage::getSelectionBounds(int& min_row, int& max_row, int& min_col, int& max_col) const {
  int a = selection_start_step_;
  if (a < 0) a = 0;
  if (a >= SEQ_STEPS) a = SEQ_STEPS - 1;
  int b = pattern_edit_cursor_;
  if (b < 0) b = 0;
  if (b >= SEQ_STEPS) b = SEQ_STEPS - 1;
  int ar = a / kPatternStepColumns, ac = a % kPatternStepColumns;
  int br = b / kPatternStepColumns, bc = b % kPatternStepColumns;
  min_row = std::min(ar, br);
  max_row = std::max(ar, br);
  min_col = std::min(ac, bc);
  max_col = std::max(ac, bc);
}

bool PatternEditPage::isStepSelected(int stepIndex) const {
  if (!has_selection_) return false;
  int row = stepIndex / kPatternStepColumns;
  int col = stepIndex % kPatternStepColumns;
  int min_row, max_row, min_col, max_col;
  getSelectionBounds(min_row, max_row, min_col, max_col);
  return row >= min_row && row <= max_row && col >= min_col && col <= max_col;
}

bool PatternEditPage::moveSelectionFrameBy(int deltaRow, int deltaCol) {
  if (!has_selection_) return false;
  int min_row, max_row, min_col, max_col;
  getSelectionBounds(min_row, max_row, min_col, max_col);
  int dst_min_row = min_row + deltaRow;
  int dst_max_row = max_row + deltaRow;
  int dst_min_col = min_col + deltaCol;
  int dst_max_col = max_col + deltaCol;
  if (dst_min_col < 0 || dst_max_col >= kPatternStepColumns) return false;
  if (dst_min_row < 0 || dst_max_row >= kPatternStepRows) {
    // Crossing the divider is one gesture. A rectangle never straddles slots:
    // its leading edge lands against the divider, keeping the anchor direction.
    const bool down = deltaRow > 0;
    if (!pair_view_ || !selection_locked_) return false;
    if (cursorOnNextSlot() == down || !nextSlotAvailable()) {
      UI::showToast(down ? "PAIR: NO NEXT SLOT" : "PAIR: NO PREV SLOT", 1000);
      return false;
    }
    deltaRow = down ? -min_row : kPatternStepRows - 1 - max_row;
    cursor_next_ = down;
  }
  UI::showToast("", 0);
  selection_start_step_ += deltaRow * kPatternStepColumns + deltaCol;
  pattern_edit_cursor_ += deltaRow * kPatternStepColumns + deltaCol;
  return true;
}

const std::string & PatternEditPage::getTitle() const {
  return title_;
}

void PatternEditPage::setContext(int context) {
    int step = context;
    if (step < 0) step = 0;
    if (step >= SEQ_STEPS) step = SEQ_STEPS - 1;
    if (step != activePatternStep()) clearSelection();
    pattern_edit_cursor_ = step;
    cursor_next_ = false;
    focus_ = Focus::Steps;
    if (isDx()) { syncDxSlot(); return; }
    pattern_row_cursor_ = mini_acid_.current303PatternIndex(voice_index_);
    bank_index_ = mini_acid_.current303BankIndex(voice_index_);
    bank_cursor_ = bank_index_;
}

bool PatternEditPage::handleEvent(UIEvent& ui_event) {
  if (ui_event.event_type == GROOVEPUTER_KEY_DOWN) {
    if (!ui_event.ctrl && !ui_event.meta &&
        ui_event.key >= '0' && ui_event.key <= '9') {
      return false;
    }
  }

  if (pattern_bar_ && pattern_bar_->handleEvent(ui_event)) return true;
  if (bank_bar_ && bank_bar_->handleEvent(ui_event)) return true;
  // DX shares COPY and selection dismissal. Other legacy fallbacks directly
  // mutate the internal voices and must never receive this track.
  if (isDx() && !(ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
                  ui_event.app_event_type == GROOVEPUTER_APP_EVENT_COPY)) {
    if (ui_event.event_type != GROOVEPUTER_KEY_DOWN) return false;
    if (has_selection_ && (ui_event.key == 0x1B || ui_event.key == '`' ||
        ui_event.key == '~' || ui_event.scancode == GROOVEPUTER_ESCAPE)) {
      clearSelection();
      return true;
    }
    return false;
  }
  if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT) {
    switch (ui_event.app_event_type) {
      case GROOVEPUTER_APP_EVENT_COPY: {
        const int patIdx = editPatternIndex();
        const SynthPattern& source = isDx() ? dxGrid(cursorOnNextSlot() ? 1 : 0)
            : mini_acid_.sceneManager().getSynthPattern(voice_index_, patIdx);
        // Copy follows the selection: no selection copies the cursor step,
        // one cell copies that cell, an area copies the rectangle. A selection
        // of every step (Ctrl+A) is the whole pattern, which Paste can place.
        int min_row = activePatternStep() / kPatternStepColumns;
        int max_row = min_row;
        int min_col = activePatternStep() % kPatternStepColumns;
        int max_col = min_col;
        if (has_selection_) getSelectionBounds(min_row, max_row, min_col, max_col);
        auto& clip = g_pattern_step_clipboard;
        clip.sourcePage = mini_acid_.currentPageIndex();
        clip.sourceBank = bank_index_;
        clip.sourceSlot = patIdx;
        clip.sourceStep = min_row * kPatternStepColumns + min_col;
        clip.rows = max_row - min_row + 1;
        clip.cols = max_col - min_col + 1;
        int count = 0;
        for (int r = min_row; r <= max_row; ++r) {
          for (int c = min_col; c <= max_col; ++c) {
            const int i = r * kPatternStepColumns + c;
            clip.gates[count] = isDx() ? dxTrack().patterns[patIdx].steps[i].gate : DxStep{}.gate;
            clip.steps[count++] = source.steps[i];
          }
        }
        clip.has_data = true;
        g_pattern_clipboard.has_pattern = count == SEQ_STEPS;
        if (g_pattern_clipboard.has_pattern) g_pattern_clipboard.pattern = source;
        SharedMelodyBarClipboard::clear(SharedMelodyBarClipboard::Kind::Steps);
        if (has_selection_) selection_locked_ = true;
        // A toast would hide the persistent copy address during rapid navigation.
        if (has_selection_) UI::showToast("", 0);
        else UI::showToast("COPIED 1 STEP", 800);
        return true;
      }
      case GROOVEPUTER_APP_EVENT_PASTE:
        // All writes go through the prepared mutation and its Undo receipt.
        return handleEventLegacy(ui_event);
      case GROOVEPUTER_APP_EVENT_UNDO: {
        using GroovePuterUndo::SynthPatternUndoPayload;
        using GroovePuterUndo::UndoKind;
        using GroovePuterUndo::UndoResult;
        UndoResult result = GroovePuterUndo::undoOwner().togglePrepared<SynthPatternUndoPayload>(
            UndoKind::Pattern,
            [&](const SynthPatternUndoPayload& receipt) {
              return GroovePuterUndo::synthPatternUndoTargetAvailable(
                  mini_acid_.sceneManager(), receipt);
            },
            [&](SynthPatternUndoPayload& receipt) {
              const auto restore = [&]() {
                GroovePuterUndo::exchangeSynthPatternUndo(
                    mini_acid_.sceneManager(), receipt);
                (void)mini_acid_.refreshPatternRuntimeEvents(
                    receipt.synthIndex, receipt.bankIndex, receipt.patternIndex);
              };
              if (audio_guard_) audio_guard_(restore);
              else restore();
            });

        switch (result) {
          case UndoResult::Restored:
            UI::showToast("UNDO: PATTERN", 900);
            return true;
          case UndoResult::NothingToUndo:
            UI::showToast("UNDO: EMPTY", 800);
            return true;
          case UndoResult::TargetUnavailable:
            UI::showToast("UNDO: RETURN PAGE", 1000);
            return true;
          case UndoResult::Expired:
            UI::showToast("UNDO: EXPIRED", 900);
            return true;
          case UndoResult::KindMismatch:
          default:
            return false;
        }
      }
      default:
        return false;
    }
  }
  if (ui_event.event_type != GROOVEPUTER_KEY_DOWN) return false;

  if (((ui_event.scancode == GROOVEPUTER_ESCAPE) || (ui_event.key == 0x1B)) && ui_event.alt) {
    chaining_mode_ = !chaining_mode_;
    return true;
  }

  const bool early_is_escape = (ui_event.scancode == GROOVEPUTER_ESCAPE) || (ui_event.key == 0x1B);
  const bool early_is_backtick = (ui_event.key == '`' || ui_event.key == '~');
  if ((early_is_escape || early_is_backtick) && has_selection_) {
    clearSelection();
    return true;
  }

  if (UIInput::isGlobalNav(ui_event)) return false;

  bool handled = false;
  int nav = UIInput::navCode(ui_event);

  if (ui_event.alt && (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT)) {
      int dir = (nav == GROOVEPUTER_RIGHT) ? 1 : -1;
      withAudioGuard([&]() {
          mini_acid_.rotatePattern(voice_index_, dir);
      });
      return true;
  }
  bool extend_selection = ui_event.ctrl && !ui_event.alt;
  if (ui_event.meta) {
    auto applyMetaStep = [&](auto&& fn) {
      if (patternRowFocused()) {
        focusPatternSteps();
      } else {
        ensureStepFocus();
      }
      if (has_selection_) {
        int min_row, max_row, min_col, max_col;
        getSelectionBounds(min_row, max_row, min_col, max_col);
        withAudioGuard([&]() {
          for (int r = min_row; r <= max_row; ++r) {
            for (int c = min_col; c <= max_col; ++c) {
              fn(r * kPatternStepColumns + c);
            }
          }
        });
      } else {
        int step = activePatternStep();
        withAudioGuard([&]() { fn(step); });
      }
    };
    switch (nav) {
      case GROOVEPUTER_UP:
        applyMetaStep([&](int step) { mini_acid_.adjustWorking303StepNote(voice_index_, step, 1); });
        return true;
      case GROOVEPUTER_DOWN:
        applyMetaStep([&](int step) { mini_acid_.adjustWorking303StepNote(voice_index_, step, -1); });
        return true;
      case GROOVEPUTER_LEFT:
        applyMetaStep([&](int step) { mini_acid_.adjust303StepOctave(voice_index_, step, -1); });
        return true;
      case GROOVEPUTER_RIGHT:
        applyMetaStep([&](int step) { mini_acid_.adjust303StepOctave(voice_index_, step, 1); });
        return true;
      default:
        break;
    }
  }
  if (extend_selection && selection_locked_) selection_locked_ = false;
  if (selection_locked_ && has_selection_ && !extend_selection && focus_ == Focus::Steps) {
    switch (nav) {
      case GROOVEPUTER_LEFT: return moveSelectionFrameBy(0, -1);
      case GROOVEPUTER_RIGHT: return moveSelectionFrameBy(0, 1);
      case GROOVEPUTER_UP: return moveSelectionFrameBy(-1, 0);
      case GROOVEPUTER_DOWN: return moveSelectionFrameBy(1, 0);
      default: break;
    }
  }
  switch (nav) {
    case GROOVEPUTER_LEFT:
      if (ui_event.alt) {
        if (mini_acid_.isPageLoading()) {
          handled = true;
          break;
        }
        int next = mini_acid_.currentPageIndex() - 1;
        if (next < 0) next = UI::kPageCount - 1;
        mini_acid_.tryManualPageSwitch(next);
        handled = true;
        break;
      }
      if (extend_selection && focus_ == Focus::Steps) updateSelection();
      movePatternCursor(-1);
      handled = true;
      break;
    case GROOVEPUTER_RIGHT:
      if (ui_event.alt) {
        if (mini_acid_.isPageLoading()) {
          handled = true;
          break;
        }
        int next = (mini_acid_.currentPageIndex() + 1) % UI::kPageCount;
        mini_acid_.tryManualPageSwitch(next);
        handled = true;
        break;
      }
      if (extend_selection && focus_ == Focus::Steps) updateSelection();
      movePatternCursor(1);
      handled = true;
      break;
    case GROOVEPUTER_UP:
      if (ui_event.alt) break;  // owned by PatternEditPage::handleEvent()
      if (extend_selection && focus_ == Focus::Steps) updateSelection();
      movePatternCursorVertical(-1);
      handled = true;
      break;
    case GROOVEPUTER_DOWN:
      if (ui_event.alt) break;  // owned by PatternEditPage::handleEvent()
      if (extend_selection && focus_ == Focus::Steps) updateSelection();
      movePatternCursorVertical(1);
      handled = true;
      break;
    default:
      break;
  }
  if (handled) return true;

  if (UIInput::isTab(ui_event)) {
      return false;
  }

  char key = ui_event.key;
  if (key == 0) {
    if (ui_event.scancode >= GROOVEPUTER_F1 && ui_event.scancode <= GROOVEPUTER_F8) {
      key = static_cast<char>('1' + (ui_event.scancode - GROOVEPUTER_F1));
    }
  }
  char lowerKey = key ? static_cast<char>(std::tolower(static_cast<unsigned char>(key))) : 0;
  const bool is_escape = (ui_event.scancode == GROOVEPUTER_ESCAPE) || (key == 0x1B);
  const bool is_backspace = (key == '\b' || key == 0x7F);

  if (is_escape) return false;

  if (!ui_event.ctrl && !ui_event.meta && !ui_event.alt) {
    int patternIdx = patternIndexFromKey(lowerKey);
    if (patternIdx < 0) {
        patternIdx = scancodeToPatternIndex(ui_event.scancode);
    }

    if (patternIdx >= 0) {
      if (mini_acid_.songModeEnabled()) return true;
      focusPatternRow();
      setPatternCursor(patternIdx);
      withAudioGuard([&]() {
          mini_acid_.tryManual303TargetSwitch(voice_index_, patternIdx);

          if (chaining_mode_) {
              SongTrack track = (voice_index_ == 0) ? SongTrack::SynthA : SongTrack::SynthB;
              int nextPos = -1;
              for (int i = 0; i < Song::kMaxPositions; ++i) {
                  if (mini_acid_.songPatternAt(i, track) == -1) {
                      nextPos = i;
                      break;
                  }
              }
              if (nextPos != -1) {
                  mini_acid_.setSongPattern(nextPos, track, patternIdx);
              }
          }
      });
      return true;
    }
  }

  if (ui_event.ctrl && !ui_event.alt && key >= '1' && key <= '2') {
    int bankIdx = bankIndexFromKey(key);
    if (bankIdx >= 0) {
      bank_cursor_ = bankIdx;
      setBankIndex(bankIdx);
      if (!mini_acid_.songModeEnabled()) {
        focus_ = Focus::BankRow;
      }
      UI::showToast(bankIdx == 0 ? "Bank: A" : "Bank: B", 800);
      return true;
    }
  }

  if (key == '\n' || key == '\r') {
    if (has_selection_) {
      int min_row, max_row, min_col, max_col;
      getSelectionBounds(min_row, max_row, min_col, max_col);
      if (min_row == max_row && min_col == max_col) {
        clearSelection();
        return true;
      }
    }
    if (focus_ == Focus::BankRow) {
      setBankIndex(activeBankCursor());
      return true;
    }
    if (patternRowFocused()) {
      if (mini_acid_.songModeEnabled()) return true;
      int cursor = activePatternCursor();
      setPatternCursor(cursor);
      withAudioGuard([&]() { mini_acid_.tryManual303TargetSwitch(voice_index_, cursor); });
      return true;
    }
  }

  auto ensureStepFocusAndCursor = [&]() {
    if (patternRowFocused()) {
      focusPatternSteps();
    } else {
      ensureStepFocus();
    }
  };
  auto applyToSelectionOrCursor = [&](auto&& fn) {
    ensureStepFocusAndCursor();
    if (has_selection_) {
      int min_row, max_row, min_col, max_col;
      getSelectionBounds(min_row, max_row, min_col, max_col);
      withAudioGuard([&]() {
        for (int r = min_row; r <= max_row; ++r) {
          for (int c = min_col; c <= max_col; ++c) {
            fn(r * 8 + c);
          }
        }
      });
    } else {
      int step = activePatternStep();
      withAudioGuard([&]() { fn(step); });
    }
  };

  bool key_a = (lowerKey == 'a') || (ui_event.scancode == GROOVEPUTER_A);
  bool key_b = (lowerKey == 'b') || (ui_event.scancode == GROOVEPUTER_B);
  bool key_s = (lowerKey == 's') || (ui_event.scancode == GROOVEPUTER_S);
  bool key_z = (lowerKey == 'z') || (ui_event.scancode == GROOVEPUTER_Z);
  bool key_x = (lowerKey == 'x') || (ui_event.scancode == GROOVEPUTER_X);
  bool key_g = (lowerKey == 'g') || (ui_event.scancode == GROOVEPUTER_G);
  bool key_f = (lowerKey == 'f') || (ui_event.scancode == GROOVEPUTER_F);
  bool key_c = (lowerKey == 'c') || (ui_event.scancode == GROOVEPUTER_C);
  bool key_v = (lowerKey == 'v') || (ui_event.scancode == GROOVEPUTER_V);
  bool key_r = (lowerKey == 'r') || (ui_event.scancode == GROOVEPUTER_R);

  if (key_s) {
    if (ui_event.alt || ui_event.ctrl) {
      ensureStepFocusAndCursor();
      if (has_selection_) {
        int min_row, max_row, min_col, max_col;
        getSelectionBounds(min_row, max_row, min_col, max_col);
        withAudioGuard([&]() {
          int vIdx = (voice_index_ < 0) ? 0 : (voice_index_ >= 2 ? 1 : voice_index_);
          SynthPattern& pattern = mini_acid_.sceneManager().editCurrentSynthPattern(vIdx);
          bool target = !pattern.steps[min_row * 8 + min_col].slide;
          for (int r = min_row; r <= max_row; ++r) {
            for (int c = min_col; c <= max_col; ++c) {
              pattern.steps[r * 8 + c].slide = target;
            }
          }
        });
      } else {
        int step = activePatternStep();
        withAudioGuard([&]() { mini_acid_.toggle303SlideStep(voice_index_, step); });
      }
    } else {
      applyToSelectionOrCursor([&](int step) {
        mini_acid_.adjust303StepOctave(voice_index_, step, 1);
      });
    }
    return true;
  }
  if (key_a) {
    if (ui_event.alt || ui_event.ctrl) {
      ensureStepFocusAndCursor();
      if (has_selection_) {
        int min_row, max_row, min_col, max_col;
        getSelectionBounds(min_row, max_row, min_col, max_col);
        withAudioGuard([&]() {
          int vIdx = (voice_index_ < 0) ? 0 : (voice_index_ >= 2 ? 1 : voice_index_);
          SynthPattern& pattern = mini_acid_.sceneManager().editCurrentSynthPattern(vIdx);
          bool target = !pattern.steps[min_row * 8 + min_col].accent;
          for (int r = min_row; r <= max_row; ++r) {
            for (int c = min_col; c <= max_col; ++c) {
              pattern.steps[r * 8 + c].accent = target;
            }
          }
        });
      } else {
        int step = activePatternStep();
        withAudioGuard([&]() { mini_acid_.toggle303AccentStep(voice_index_, step); });
      }
    } else {
      applyToSelectionOrCursor([&](int step) {
        mini_acid_.adjustWorking303StepNote(voice_index_, step, 1);
      });
    }
    return true;
  }
  if (key_z) {
    applyToSelectionOrCursor([&](int step) {
      mini_acid_.adjustWorking303StepNote(voice_index_, step, -1);
    });
    return true;
  }
  if (key_b && !ui_event.alt && !ui_event.ctrl) {
    if (mini_acid_.songModeEnabled()) return true;
    int nextBank = (activeBankCursor() + 1) % kBankCount;
    bank_cursor_ = nextBank;
    setBankIndex(nextBank);
    return true;
  }
  if (key_x) {
    applyToSelectionOrCursor([&](int step) {
      mini_acid_.adjust303StepOctave(voice_index_, step, -1);
    });
    return true;
  }
  if (key_g) {
    if (UI::rejectLegacyGeneration()) return true;
    if (cursorOnNextSlot()) {
      UI::showToast("G: ROWS 1-2 ONLY", 900);
      return true;
    }
    withAudioGuard([&]() { mini_acid_.randomize303Pattern(voice_index_); });
    return true;
  }
  if (key_f) {
    // Public PatternEditPage::handleEvent()/handleEventLegacy() own Synth FX
    // mutation. Never let the retained unowned body mutate it directly.
    return false;
  }
  if (key_c && ui_event.ctrl) {
    ApplicationEventType type = GROOVEPUTER_APP_EVENT_COPY;
    UIEvent appEvent = ui_event;
    appEvent.event_type = GROOVEPUTER_APPLICATION_EVENT;
    appEvent.app_event_type = type;
    handleEvent(appEvent);
    return true;
  }
  if (key_v && ui_event.ctrl) {
    ApplicationEventType type = GROOVEPUTER_APP_EVENT_PASTE;
    UIEvent appEvent = ui_event;
    appEvent.event_type = GROOVEPUTER_APPLICATION_EVENT;
    appEvent.app_event_type = type;
    handleEvent(appEvent);
    return true;
  }
  if (key_r && (ui_event.ctrl || ui_event.alt)) {
    return false;
  }

  if (ui_event.ctrl && (key == '\b' || key == 0x7F)) {
    GroovePuterUndo::SynthPatternUndoPayload before{};
    if (!GroovePuterUndo::captureCurrentSynthPatternUndo(
            mini_acid_.sceneManager(), voice_index_, before)) {
      UI::showToast("PATTERN CLEAR FAILED", 1000);
      return true;
    }
    if (GroovePuterUndo::isCanonicalClearedSynthPattern(before.before)) {
      UI::showToast("PATTERN ALREADY CLEAR", 800);
      return true;
    }

    const bool committed = GroovePuterUndo::undoOwner().commitPrepared(
        GroovePuterUndo::UndoKind::Pattern, before, [&]() {
          const auto clear_pattern = [&]() {
            for (int i = 0; i < SEQ_STEPS; ++i) {
              mini_acid_.clear303Step(i, voice_index_);
            }
            // The audio engine plays the runtime event bank, not the scene:
            // rebuild the cleared pattern's events, as every other STEPS edit does.
            (void)mini_acid_.refreshPatternRuntimeEvents(
                before.synthIndex, before.bankIndex, before.patternIndex);
          };
          if (audio_guard_) audio_guard_(clear_pattern);
          else clear_pattern();
        });
    UI::showToast(committed ? "PATTERN CLEARED  CTRL+Z UNDO" : "PATTERN CLEAR FAILED", 900);
    return true;
  }

  if (is_backspace && has_selection_) {
      int min_row, max_row, min_col, max_col;
      getSelectionBounds(min_row, max_row, min_col, max_col);
      withAudioGuard([&]() {
          for (int r = min_row; r <= max_row; ++r) {
              for (int c = min_col; c <= max_col; ++c) {
                  int stepIdx = r * 8 + c;
                  mini_acid_.clear303Step(stepIdx, voice_index_);
              }
          }
      });
      clearSelection();
      UI::showToast("SELECTION CLEARED");
      return true;
  }

  if (is_backspace) {
    ensureStepFocusAndCursor();
    int step = activePatternStep();
    withAudioGuard([&]() { mini_acid_.clear303Step(step, voice_index_); });
    return true;
  }

  if (!ui_event.ctrl && !ui_event.meta && !ui_event.alt) {
    int patternIdx = patternIndexFromKey(lowerKey);
    if (patternIdx < 0) {
        patternIdx = scancodeToPatternIndex(ui_event.scancode);
    }

    if (patternIdx >= 0) {
      if (mini_acid_.songModeEnabled()) return true;
      focusPatternRow();
      setPatternCursor(patternIdx);
      withAudioGuard([&]() {
          mini_acid_.tryManual303TargetSwitch(voice_index_, patternIdx);

          if (chaining_mode_) {
              SongTrack track = (voice_index_ == 0) ? SongTrack::SynthA : SongTrack::SynthB;
              int nextPos = -1;
              for (int i = 0; i < Song::kMaxPositions; ++i) {
                  if (mini_acid_.songPatternAt(i, track) == -1) {
                      nextPos = i;
                      break;
                  }
              }

              if (nextPos != -1) {
                  mini_acid_.setSongPattern(nextPos, track, patternIdx);
              }
          }
      });
      return true;
    }
  }

  return false;
}

void PatternEditPage::tick() {
    if (isDx()) { syncDxSlot(); return; }
    if (mini_acid_.consumePairNoNextNotice(voice_index_))
        UI::showToast("PAIR PLAY: NO NEXT SLOT", 1200);
    int actualPage = mini_acid_.currentPageIndex();
    const std::string freshTitle = makePatternPageTitle(mini_acid_, voice_index_, actualPage);
    if (actualPage != last_page_ || title_ != freshTitle) {
        title_ = freshTitle;
        last_page_ = actualPage;
    }
}

std::unique_ptr<MultiPageHelpDialog> PatternEditPage::getHelpDialog() {
  return std::make_unique<MultiPageHelpDialog>(*this);
}

int PatternEditPage::getHelpFrameCount() const {
  return 1;
}

void PatternEditPage::drawHelpFrame(IGfx& gfx, int frameIndex, Rect bounds) const {
  if (bounds.w <= 0 || bounds.h <= 0) return;
  switch (frameIndex) {
    case 0:
      drawHelpPage303PatternEdit(gfx, bounds.x, bounds.y, bounds.w, bounds.h);
      break;
    default:
      break;
  }
}

namespace {

bool drawActiveMaterialRollIfNeeded(IGfx& gfx, MiniAcid& engine,
                                    int voiceIndex, const Rect& bounds) {
  const auto state = engine.songVoiceDisplayState(voiceIndex);
  if (state == MiniAcid::SongVoiceDisplayState::Pattern) return false;

  gfx.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, IGfxColor(0));
  const char* status = "MELODY";
  if (state == MiniAcid::SongVoiceDisplayState::Held) {
    status = "HOLD: WORKING MELODY";
  } else if (state == MiniAcid::SongVoiceDisplayState::Awaiting) {
    status = "WAIT: SONG MELODY";
  } else if (state == MiniAcid::SongVoiceDisplayState::LoadFailed) {
    status = "FAIL: MELODY LOAD";
  }
  gfx.setTextColor(state == MiniAcid::SongVoiceDisplayState::LoadFailed
                       ? COLOR_ACCENT
                       : voiceColor(voiceIndex));
  gfx.drawText(bounds.x + 3, bounds.y + 3, status);

  const auto* melody = engine.activeMelodyForDisplay(voiceIndex);
  if (!melody) {
    gfx.setTextColor(COLOR_GRAY);
    gfx.drawText(bounds.x + 3, bounds.y + 22, "NO ACTIVE NOTE DATA");
    UI::drawStandardFooter(gfx, "SONG MATERIAL", "WAIT/CANCEL NEXT OR RETRY");
    return true;
  }

  const uint16_t phase = engine.currentPhrasePlayTick(voiceIndex);
  const uint16_t barStart =
      static_cast<uint16_t>((phase / PhraseRuntime::kTicksPerBar) *
                            PhraseRuntime::kTicksPerBar);
  const uint16_t barEnd = static_cast<uint16_t>(
      std::min<uint32_t>(melody->lengthTicks,
                         static_cast<uint32_t>(barStart) +
                             PhraseRuntime::kTicksPerBar));
  const int rollX = bounds.x + 4;
  const int rollY = bounds.y + 18;
  const int rollW = std::max(8, bounds.w - 8);
  const int rollH = std::max(20, bounds.h - 34);

  int minPitch = 127;
  int maxPitch = 0;
  for (uint16_t i = 0; i < melody->count; ++i) {
    const auto& event = melody->events[i];
    const uint32_t durTicks = std::max<uint32_t>(
        1, (static_cast<uint32_t>(event.durationSubticks) +
            PhraseRuntime::kSubticksPerTick - 1) /
               PhraseRuntime::kSubticksPerTick);
    const uint32_t eventEnd = static_cast<uint32_t>(event.startTick) + durTicks;
    if (event.startTick >= barEnd || eventEnd <= barStart) continue;
    minPitch = std::min(minPitch, static_cast<int>(event.note));
    maxPitch = std::max(maxPitch, static_cast<int>(event.note));
  }
  if (minPitch > maxPitch) {
    minPitch = 60;
    maxPitch = 60;
  }

  gfx.drawRect(rollX, rollY, rollW, rollH, COLOR_GRAY);
  const int pitchSpan = std::max(1, maxPitch - minPitch);
  for (uint16_t i = 0; i < melody->count; ++i) {
    const auto& event = melody->events[i];
    const uint32_t durTicks = std::max<uint32_t>(
        1, (static_cast<uint32_t>(event.durationSubticks) +
            PhraseRuntime::kSubticksPerTick - 1) /
               PhraseRuntime::kSubticksPerTick);
    const uint32_t eventEnd = static_cast<uint32_t>(event.startTick) + durTicks;
    if (event.startTick >= barEnd || eventEnd <= barStart) continue;
    const uint32_t clippedStart =
        std::max<uint32_t>(event.startTick, barStart) - barStart;
    const uint32_t clippedEnd =
        std::min<uint32_t>(eventEnd, barEnd) - barStart;
    const int ex = rollX + static_cast<int>(
        clippedStart * static_cast<uint32_t>(rollW - 1) /
        PhraseRuntime::kTicksPerBar);
    const int ew = std::max(
        2, static_cast<int>(
               std::max<uint32_t>(1, clippedEnd - clippedStart) *
               static_cast<uint32_t>(rollW - 1) /
               PhraseRuntime::kTicksPerBar));
    const int ey = rollY + rollH - 3 -
        ((static_cast<int>(event.note) - minPitch) * (rollH - 6) / pitchSpan);
    gfx.fillRect(ex, ey, ew, 3, voiceColor(voiceIndex));
  }

  const int playX = MelodyPlayhead::x(phase, rollX, rollW);
  gfx.drawLine(playX, rollY, playX, rollY + rollH - 1, COLOR_WHITE);

  char phaseText[48];
  std::snprintf(phaseText, sizeof(phaseText), "T:%u/%u BAR:%u",
                static_cast<unsigned>(phase),
                static_cast<unsigned>(melody->lengthTicks),
                static_cast<unsigned>(barStart / PhraseRuntime::kTicksPerBar + 1));
  gfx.setTextColor(COLOR_WHITE);
  gfx.drawText(bounds.x + 3, bounds.y + bounds.h - 22, phaseText);
  UI::drawStandardFooter(
      gfx, "MELODY ROLL = ACTIVE MATERIAL",
      state == MiniAcid::SongVoiceDisplayState::Held
          ? "Alt+ENT:ACCEPT Alt+BKSP:DISCARD"
          : "PLAYHEAD = PHRASE PHASE");
  return true;
}

}  // namespace

void PatternEditPage::draw(IGfx& gfx) {
  if (isDx() && dxTrack().selected >= 16) return;
  switch (UI::currentStyle) {
    case VisualStyle::RETRO_CLASSIC:
    case VisualStyle::MINIMAL:
    default:
      // Both public themes share the same note and pair grid.
      drawMinimalStyle(gfx);
      break;
    case VisualStyle::AMBER:
      drawAmberStyle(gfx);
      break;
  }
  if (isDx()) {
    UI::drawStandardFooter(gfx, note_entry_mode_ ? "N:EXIT  -/=:OCT" : (pair_view_ ? "L:1 BAR N:ENTRY" : "L:2 BARS N:ENTRY"),
                           note_entry_mode_ ? "A-L Q-P:NOTES" : "Q-I:PAT B:BANK");
  } else if (mini_acid_.songVoiceDisplayState(voice_index_) ==
      MiniAcid::SongVoiceDisplayState::Pattern) {
    char pairPlayBuf[32];
    const bool pairPlaying = mini_acid_.pairPlayActive(voice_index_);
    if (pairPlaying) {
      const int n = mini_acid_.pairPlayBaseSlot(voice_index_) + 1;
      if (mini_acid_.pairPlayArmed(voice_index_)) {
        std::snprintf(pairPlayBuf, sizeof(pairPlayBuf), "PAIR PLAY: WAIT NEXT BAR");
      } else {
        std::snprintf(pairPlayBuf, sizeof(pairPlayBuf), "PAIR PLAY %d+%d", n, n + 1);
      }
    }
    // Badge: the other synth's pair plays while this page shows none.
    const int otherVoice = voice_index_ == 0 ? 1 : 0;
    const bool otherPair = !pairPlaying && mini_acid_.pairPlayActive(otherVoice);
    UI::drawStandardFooter(gfx,
        pairPlaying ? pairPlayBuf
            : note_entry_mode_ ? "G/P:NOTES N:EXIT"
            : !GroovePuterState::legacyGenerationAllowed() ?
                (pair_view_ ? "L:1 SLOT N:ENTRY" : "L:PAIR N:ENTRY")
            : (pair_view_ ? "L:1 SLOT P:STYLE G:GEN AltG:LEGACY"
                          : "L:PAIR P:STYLE G:GEN AltG:LEGACY"),
        pairPlaying ? "L:STOP"
            : otherPair ? (voice_index_ == 0 ? "B:PAIR" : "A:PAIR")
            : note_entry_mode_ ? "C1/2:BANK Alt[]:PAGE" : "L:PLAY AltE:STEP");
  }
  if (step_settings_open_) {
    UI::drawStandardFooter(gfx, "UP/DN:FIELD L/R:VALUE", "ENT/ESC:CLOSE");
    UI::publishShellInfo("UP/DN:FIELD L/R:VALUE", "ENT/ESC:CLOSE");
  }
  drawStepSettings(gfx);
}

void PatternEditPage::drawStepSettings(IGfx& gfx) const {
  if (!step_settings_open_) return;
  const UI::ThemePalette p = UI::themePalette();
  const Rect& b = getBoundaries();
  const int lineH = gfx.fontHeight() + 3;
  const int w = std::min(
      b.w - 8, std::max(150, textWidth(gfx, GroovePuterUndo::StepSettingMarks::kStepSettingsHint) + 8));
  const int fields = stepSettingsFields();
  const int h = lineH * (fields + 2) + 6;
  const int x = b.x + (b.w - w) / 2;
  const int y = b.y + std::max(0, (b.h - h) / 2);

  int first = activePatternStep();
  int count = 1;
  if (has_selection_) {
    int min_row, max_row, min_col, max_col;
    getSelectionBounds(min_row, max_row, min_col, max_col);
    first = min_row * kPatternStepColumns + min_col;
    count = (max_row - min_row + 1) * (max_col - min_col + 1);
  }
  const SynthPattern& pattern =
      isDx() ? dxGrid(cursorOnNextSlot() ? 1 : 0) : cursorOnNextSlot()
          ? mini_acid_.sceneManager().getSynthPattern(voice_index_,
                                                      editPatternIndex())
          : slotNPattern();
  const SynthStep& st = pattern.steps[first < 0 ? 0 : first % SEQ_STEPS];
  const DxPattern* dxPattern = isDx() ? &dxTrack().patterns[editPatternIndex()] : nullptr;
  bool mixed[kStepSettingsFields] = {false, false, false, false};
  if (count > 1) {
    int min_row, max_row, min_col, max_col;
    getSelectionBounds(min_row, max_row, min_col, max_col);
    for (int r = min_row; r <= max_row; ++r) {
      for (int c = min_col; c <= max_col; ++c) {
        const SynthStep& other =
            pattern.steps[(r * kPatternStepColumns + c) % SEQ_STEPS];
        if (dxPattern) {
          mixed[0] |= st.velocity != other.velocity;
          mixed[1] |= dxPattern->steps[first].gate !=
                      dxPattern->steps[r * kPatternStepColumns + c].gate;
        } else {
          for (int f = 0; f < fields; ++f)
            mixed[f] |= GroovePuterUndo::StepSettingMarks::synthFieldDiffers(st, other, f);
        }
      }
    }
  }

  gfx.fillRect(x, y, w, h, p.panel);
  gfx.drawRect(x, y, w, h, p.accent);
  char line[32];
  if (count > 1) std::snprintf(line, sizeof(line), "STEP SETTINGS  SEL %d", count);
  else std::snprintf(line, sizeof(line), "STEP SETTINGS  STEP %d", first + 1);
  gfx.setTextColor(p.accent);
  gfx.drawText(x + 4, y + 3, line);

  char values[kStepSettingsFields][12];
  if (dxPattern) {
    std::snprintf(values[0], sizeof(values[0]), "%d", st.velocity);
    std::snprintf(values[1], sizeof(values[1]), "%d t", dxPattern->steps[first].gate);
  } else {
    std::snprintf(values[0], sizeof(values[0]), "%d%%", static_cast<int>(st.probability));
    std::snprintf(values[1], sizeof(values[1]), "%+d t", static_cast<int>(st.timing));
    std::snprintf(values[2], sizeof(values[2]), "%d", static_cast<int>(st.velocity));
    // The engine multiplies CHANCE (80%) with PROB: show the product next to it.
    if (st.ghost && st.probability < GroovePuterUndo::StepSettingMarks::kDefaultProbability) {
      std::snprintf(values[3], sizeof(values[3]), "80%% =%d%%",
                    GroovePuterUndo::StepSettingMarks::effectiveChancePercent(
                        st.probability, true));
    } else {
      std::snprintf(values[3], sizeof(values[3]), "%s", st.ghost ? "80%" : "100%");
    }
  }
  for (int i = 0; i < fields; ++i) {
    if (mixed[i]) std::snprintf(values[i], sizeof(values[i]), "MIXED");
  }
  static const char* const kLabels[kStepSettingsFields] = {"PROB", "TIMING", "VEL", "CHANCE"};
  static const char* const kDxLabels[] = {"VEL", "GATE"};
  for (int i = 0; i < fields; ++i) {
    const int ry = y + 3 + lineH * (i + 1);
    const bool sel = i == step_settings_field_;
    if (sel) gfx.fillRect(x + 2, ry - 1, w - 4, lineH - 1, p.focus);
    // A value that differs from a plain step gets a 2x2 square left of the
    // label and an accent-coloured value; the default shows neither.
    const bool custom = mixed[i] || (dxPattern
        ? (i == 0 ? st.velocity != DxStep{}.velocity : dxPattern->steps[first].gate != DxStep{}.gate)
        : GroovePuterUndo::StepSettingMarks::synthFieldCustom(st, i));
    if (custom) {
      gfx.fillRect(x + 3, ry + gfx.fontHeight() / 2 - 1, 2, 2,
                   sel ? p.invert : p.accent);
    }
    gfx.setTextColor(sel ? p.invert : p.text);
    gfx.drawText(x + 6, ry, dxPattern ? kDxLabels[i] : kLabels[i]);
    if (custom && !sel) gfx.setTextColor(p.accent);
    gfx.drawText(x + w - 6 - textWidth(gfx, values[i]), ry, values[i]);
  }
  gfx.setTextColor(p.dim);
  gfx.drawText(x + 4, y + 3 + lineH * (fields + 1),
               GroovePuterUndo::StepSettingMarks::kStepSettingsHint);
}

namespace {

constexpr int stepColumnX(int col) {
  return 3 + col * 29 + (col >= 4 ? 3 : 0);
}

// The one-pixel gutter keeps the outline off pitches and articulation marks.
// A solid selection becomes a dashed copy, then a dotted paste destination.
void drawStepFrame(IGfx& gfx, int x, int y, int right, int bottom,
                   int dash, IGfxColor color) {
  if (dash == 0) {
    gfx.drawRect(x, y, right - x + 1, bottom - y + 1, color);
  } else {
    for (int i = x + 6; i <= right - 6; i += dash + 3) {
      const int width = std::min(dash, right - 5 - i);
      gfx.fillRect(i, y, width, 1, color);
      gfx.fillRect(i, bottom, width, 1, color);
    }
    for (int i = y + 5; i <= bottom - 5; i += dash + 3) {
      const int height = std::min(dash, bottom - 4 - i);
      gfx.fillRect(x, i, 1, height, color);
      gfx.fillRect(right, i, 1, height, color);
    }
  }
  for (int cornerX : {x, right}) {
    for (int cornerY : {y, bottom}) {
      gfx.fillRect(cornerX == x ? x : right - 4, cornerY, 5, 1, color);
      gfx.fillRect(cornerX == x ? x - 1 : right, cornerY == y ? y : bottom - 3,
                   2, 4, color);
    }
  }
}

void drawSynthStepCell(IGfx& gfx, const UI::ArrangementStyle& p,
                       const Rect& cell, const SynthStep* step,
                       bool focused, bool selected, bool playing, IGfxColor voice,
                       bool customGate) {
  const int x = cell.x;
  const int y = cell.y;
  const bool compact = cell.h <= 16;
  const IGfxColor ink = focused ? p.background : voice;
  const auto markInk = UI::currentStyle == VisualStyle::RETRO_CLASSIC ? p.divider : p.live;
  const bool pitched = step && (step->note >= 0 || step->note == -2);
  if (focused) {
    gfx.fillRect(x, y, cell.w, cell.h, p.cursor);
  } else if (pitched || selected) {
    gfx.fillRect(x, y, cell.w, cell.h, selected ? p.cellBeat : p.cellOff);
    if (!compact)
      gfx.drawRect(x, y, cell.w, cell.h, p.cellBeat);
  } else {
    gfx.drawRect(x, y, cell.w, cell.h, p.cellOff);
  }
  // Slot 8 has no successor. Leave the last two rows hollow, without rests.
  if (!step) return;

  if (pitched) {
    char label[8];
    formatNoteName(step->note, label, sizeof(label));
    gfx.setTextColor(ink);
    const int labelY = compact ? 4 : (cell.h - gfx.fontHeight()) / 2;
    gfx.drawText(x + (cell.w + 1 - gfx.textWidth(label)) / 2, y + labelY, label);
  } else {
    const int dash = compact ? 3 : 5;
    gfx.fillRect(x + (cell.w - dash) / 2, y + (cell.h - 1) / 2, dash, 1,
                 focused ? p.background : p.rule);
  }

  // Keep the timing corners clear even on a step with both flags set.
  if (step->slide) {
    const int sx = x + (step->timing < 0 ? 4 : 0);
    if (compact) {
      gfx.fillRect(sx + 2, y + 2, 3, 1, markInk);
    } else {
      gfx.drawLine(sx + 3, y + 5, sx + 7, y + 3, markInk);
      gfx.drawLine(sx + 7, y + 3, sx + 7, y + 5, markInk);
    }
  }
  if (step->accent) {
    const int ax = x + 22 - (step->timing > 0 ? 4 : 0);
    const int ay = y + (compact ? 2 : 4);
    const int r = compact ? 1 : 2;
    gfx.fillRect(ax - r, ay, 2 * r + 1, 1, markInk);
    gfx.fillRect(ax, ay - r, 1, 2 * r + 1, markInk);
  }
  if (step->note >= 0) {
    const IGfxColor mark = focused ? p.background : p.cursor;
    StepTimingMark::draw(gfx, x, y, cell.w, 2, step->timing, mark);
    if (customGate || GroovePuterUndo::StepSettingMarks::synthStepHasNonTimingSettings(*step))
      gfx.fillRect(x + cell.w - 4, y + cell.h - 4, 2, 2, mark);
  }
  const uint8_t retrig = GroovePuterUndo::PatternEdit::effectiveRetrigCount(*step);
  if (retrig && !compact) {
    const char label[] = {'R', static_cast<char>('0' + retrig), 0};
    gfx.setTextColor(focused ? p.background : p.warning);
    gfx.drawText(x + 14 - gfx.textWidth(label) / 2, y + 25, label);
  }
  if (focused && !compact)
    gfx.fillRect(x + 5, y + (retrig ? 8 : 28), 17, 1, p.background);
  // The playhead remains distinct when playback crosses the edit cursor.
  if (playing) {
    gfx.fillRect(x, y, cell.w, 1, p.live);
    gfx.fillRect(x, y, 1, cell.h, p.live);
    gfx.fillRect(x + 9, y + 1, 9, 2, p.live);
  }
}

}  // namespace

void PatternEditPage::drawMinimalStyle(IGfx& gfx) {
  if (isDx()) syncDxSlot();
  else bank_index_ = mini_acid_.current303BankIndex(voice_index_);
  const Rect& bounds = getBoundaries();
  if (!isDx() && drawActiveMaterialRollIfNeeded(gfx, mini_acid_, voice_index_, bounds)) return;

  const UI::ArrangementStyle p = UI::arrangementStyle();
  const SynthPattern& pattern = slotNPattern();
  const int selectedPattern = isDx() ? activePatternCursor()
                                      : mini_acid_.display303LocalPatternIndex(voice_index_);
  const bool songMode = !isDx() && mini_acid_.songModeEnabled();
  const bool patternFocus = !songMode && patternRowFocused();
  const bool bankFocus = !songMode && focus_ == Focus::BankRow;
  const bool stepFocus = !patternFocus && !bankFocus;
  UI::drawTrackSelector(gfx, *bank_bar_, *pattern_bar_, bank_index_, selectedPattern,
                        bankFocus ? activeBankCursor() : -1,
                        patternFocus ? activePatternCursor() : -1, songMode,
                        isDx() ? GroovePuterUi::kDxMuteTrack : voice_index_);

  const SynthPattern* nextPattern = nullptr;
  if (pair_view_ && nextSlotAvailable()) {
    nextPattern = isDx() ? &dxGrid(1) : &mini_acid_.sceneManager().getSynthPattern(
        voice_index_,
        gridSourceSlot(1, true, mini_acid_.pairPlayPhase(voice_index_),
                       mini_acid_.current303PatternIndex(voice_index_)));
  }

  const int gridTop = Layout::CONTENT.y + (pair_view_ ? 18 : 19);
  constexpr int gridBottom = Layout::PERFORMANCE_HUD.y - 3;
  const int row_spacing = pair_view_ ? 2 : 3;
  const int slotH = pair_view_ ? (gridBottom - gridTop - 4) / 2 : gridBottom - gridTop;
  const int cellH = (slotH - row_spacing * (kPatternStepRows - 1)) / kPatternStepRows;
  const int cursorSlot = cursorOnNextSlot() ? 1 : 0;
  const int playSlot = playheadPair();
  const auto* dx = isDx() ? &dxTrack().patterns[dxTrack().selected] : nullptr;
  const bool playingSlot = !isDx() || mini_acid_.dxPlayingPattern() == dxTrack().selected + 1 + playSlot;
  const int playing = mini_acid_.isPlaying() && selectedPattern >= 0 && playingSlot
                          ? mini_acid_.currentStep() : -1;
  if (pair_view_) {
    const int dividerY = gridTop + slotH + 1;
    gfx.drawLine(3, dividerY, 235, dividerY, p.divider);
  }
  for (int slot = 0; slot < (pair_view_ ? 2 : 1); ++slot) {
    const SynthPattern* shown = slot == 0 ? &pattern : nextPattern;
    const bool editing = stepFocus && slot == cursorSlot;
    for (int i = 0; i < SEQ_STEPS; ++i) {
      const int col = i % kPatternStepColumns;
      const int row = i / kPatternStepColumns;
      const int x = stepColumnX(col);
      const int y = gridTop + slot * (slotH + 4) + row * (cellH + row_spacing);
      drawSynthStepCell(gfx, p, Rect{x, y, 27, cellH}, shown ? &shown->steps[i] : nullptr,
                        editing && i == pattern_edit_cursor_, editing && isStepSelected(i),
                        slot == playSlot && i == playing, p.synth(voice_index_),
                        dx && shown && dx[slot].steps[i].gate != DxStep{}.gate);
    }
  }

  char left[40], right[32];
  if (has_selection_ && stepFocus) {
    int r0, r1, c0, c1;
    getSelectionBounds(r0, r1, c0, c1);
    const int slot = editPatternIndex();
    const int first = r0 * kPatternStepColumns + c0;
    const auto& clip = g_pattern_step_clipboard;
    const bool preview = selection_locked_ &&
        (slot != clip.sourceSlot || first != clip.sourceStep ||
         (!dx && (mini_acid_.currentPageIndex() != clip.sourcePage ||
                  bank_index_ != clip.sourceBank)));
    const int top = gridTop + cursorSlot * (slotH + 4);
    drawStepFrame(gfx, stepColumnX(c0) - 1, top + r0 * (cellH + row_spacing) - 1,
                  stepColumnX(c1) + 27, top + r1 * (cellH + row_spacing) + cellH,
                  !selection_locked_ ? 0 : preview ? 2 : 6, p.cursor);
    char address[8];
    formatEditAddress(address, sizeof(address));
    const int count = (r1 - r0 + 1) * (c1 - c0 + 1);
    std::snprintf(left, sizeof(left), "%s %d STEP%s",
                  !selection_locked_ ? "SELECT" : preview ? "PASTE" : "COPY",
                  count, count == 1 ? "" : "S");
    std::snprintf(right, sizeof(right), "%s  S%02d  %s", address, first + 1,
                  selection_locked_ ? "CTRL+V" : "CTRL+C");
  } else if (dx) {
    const auto& step = dxTrack().patterns[editPatternIndex()].steps[activePatternStep()];
    std::snprintf(left, sizeof(left), "DX %02d  V%03d G%02d",
                  editPatternIndex() + 1, step.velocity, step.gate);
    std::snprintf(right, sizeof(right), note_entry_mode_ ? "ENTRY  STEP %02d" : "STEP %02d  AltE:EDIT",
                  activePatternStep() + 1);
  } else if (pair_view_) {
    const int base = mini_acid_.current303PatternIndex(voice_index_);
    char first[8], second[8];
    formatPatternAddressParts(first, sizeof(first), mini_acid_.currentPageIndex(), bank_index_, base);
    formatPatternAddressParts(second, sizeof(second), mini_acid_.currentPageIndex(), bank_index_, base + 1);
    std::snprintf(left, sizeof(left), "%s  %s + %s",
                  mini_acid_.pairPlayArmed(voice_index_) ? "WAIT" : "PAIR", first, second);
    std::snprintf(right, sizeof(right), "EDIT %s  STEP %02d",
                  cursorSlot ? second : first, activePatternStep() + 1);
  } else {
    const std::string engine = currentEngineName(mini_acid_, voice_index_);
    if (engine == "TB303") {
      const char* osc = mini_acid_.parameter303(TB303ParamId::Oscillator, voice_index_).optionLabel();
      const char* filter = mini_acid_.parameter303(TB303ParamId::FilterType, voice_index_).optionLabel();
      std::snprintf(left, sizeof(left), "%s  %s  %s", engine.c_str(),
                    osc ? osc : "--", filter ? filter : "--");
      for (char* c = left; *c; ++c)
        *c = static_cast<char>(std::toupper(static_cast<unsigned char>(*c)));
    } else {
      std::snprintf(left, sizeof(left), "%s", engine.c_str());
    }
    if (note_entry_mode_ || chaining_mode_) {
      std::snprintf(right, sizeof(right), "%s%sSTEP %02d",
                    note_entry_mode_ ? "ENTRY  " : "", chaining_mode_ ? "CHAIN  " : "",
                    activePatternStep() + 1);
    } else {
      std::snprintf(right, sizeof(right), "STEP %02d  OPT MELODY", activePatternStep() + 1);
    }
  }
  if (!dx && !has_selection_) {
    const int note = mini_acid_.sceneManager().getSynthPattern(
        voice_index_, editPatternIndex()).steps[activePatternStep()].note;
    const int sounding = mini_acid_.localPitchForDisplay(voice_index_, note);
    if (note >= 0 && note != sounding) {
      char written[8], heard[8];
      formatNoteName(note, written, sizeof(written));
      formatNoteName(sounding, heard, sizeof(heard));
      std::snprintf(left, sizeof(left), "MIDI %s GP %s", written, heard);
    } else if (note_entry_mode_ && mini_acid_.localPitchForDisplay(voice_index_, 24) != 24) {
      std::snprintf(left, sizeof(left), "SN LOW <A2: OCT UP");
    }
  }
  UI::publishShellInfo(left, right);
}

void PatternEditPage::drawAmberStyle(IGfx& gfx) {
  if (isDx()) { drawMinimalStyle(gfx); return; }
#ifdef USE_AMBER_THEME
  bank_index_ = mini_acid_.current303BankIndex(voice_index_);
  const Rect& bounds = getBoundaries();
  if (drawActiveMaterialRollIfNeeded(gfx, mini_acid_, voice_index_, bounds)) return;
  int x = bounds.x;
  int y = bounds.y;
  int w = bounds.w;
  int h = bounds.h;

  const SynthPattern& pattern = slotNPattern();
  int stepCursor = pattern_edit_cursor_;
  int playing = mini_acid_.isPlaying() ? mini_acid_.currentStep() : -1;
  int selectedPattern = mini_acid_.display303LocalPatternIndex(voice_index_);
  bool songMode = mini_acid_.songModeEnabled();
  bool patternFocus = !songMode && patternRowFocused();
  bool bankFocus = !songMode && focus_ == Focus::BankRow;
  bool stepFocus = !patternFocus && !bankFocus;
  int patternCursor = songMode && selectedPattern >= 0 ? selectedPattern : activePatternCursor();
  int bankCursor = activeBankCursor();

  char modeBuf[16];
  const std::string engineName = currentEngineName(mini_acid_, voice_index_);
  formatPatternMode(modeBuf, sizeof(modeBuf),
                    mini_acid_.currentPageIndex(), bank_index_, selectedPattern,
                    engineName);
  char titleBuf[32];
  formatPatternTitle(titleBuf, sizeof(titleBuf), voice_index_, chaining_mode_,
                     pair_view_,
                     mini_acid_.current303PatternIndex(voice_index_) + 1,
                     nextSlotAvailable());

  AmberWidgets::drawHeaderBar(
      gfx, x, y, w, 14,
      titleBuf,
      modeBuf,
      mini_acid_.isPlaying(),
      (int)(mini_acid_.bpm() + 0.5f),
      playing);

  int contentY = y + 15;
  int contentH =
      std::min(y + h - 12, Layout::PERFORMANCE_HUD.y) - contentY;
  gfx.fillRect(x, contentY, w, contentH, IGfxColor(AmberTheme::BG_DEEP_BLACK));

  gfx.setTextColor(IGfxColor(AmberTheme::TEXT_SECONDARY));
  gfx.drawText(x + 4, contentY + 2, "BK");
  for (int i = 0; i < kBankCount; i++) {
    int slotX = x + 22 + i * 18;
    bool sel = (i == bank_index_);
    bool cur = (i == bankCursor);
    bool focused = bankFocus && cur;

    IGfxColor bankColor = amberVoiceColor(voice_index_);
    IGfxColor bgColor = sel ? bankColor : IGfxColor(AmberTheme::BG_PANEL);
    gfx.fillRect(slotX, contentY + 1, 16, 10, bgColor);

    if (focused) {
      AmberWidgets::drawGlowBorder(gfx, slotX, contentY + 1, 16, 10, bankColor, 1);
    } else if (cur) {
      gfx.drawRect(slotX, contentY + 1, 16, 10, IGfxColor(AmberTheme::GRID_MEDIUM));
    }

    char c[2] = {static_cast<char>('A' + i), 0};
    gfx.setTextColor(sel ? IGfxColor(AmberTheme::BG_DEEP_BLACK) : IGfxColor(AmberTheme::TEXT_SECONDARY));
    gfx.drawText(slotX + 4, contentY + 2, c);
  }

  gfx.setTextColor(IGfxColor(AmberTheme::TEXT_SECONDARY));
  gfx.drawText(x + 72, contentY + 2, "PTRN");
  for (int i = 0; i < 8; i++) {
    int slotX = x + 106 + i * 10;
    bool sel = (i == selectedPattern);
    bool cur = (i == patternCursor);
    bool focused = patternFocus && cur;

    IGfxColor selColor = amberVoiceColor(voice_index_);
    IGfxColor bgColor = sel ? selColor : IGfxColor(AmberTheme::BG_PANEL);
    gfx.fillRect(slotX, contentY + 1, 9, 10, bgColor);

    if (focused) {
      AmberWidgets::drawGlowBorder(gfx, slotX, contentY + 1, 9, 10, selColor, 1);
    } else if (cur) {
      gfx.drawRect(slotX, contentY + 1, 9, 10, IGfxColor(AmberTheme::GRID_MEDIUM));
    }

    char c1[2] = {static_cast<char>('1' + i), 0};
    gfx.setTextColor(sel ? IGfxColor(AmberTheme::BG_DEEP_BLACK) : IGfxColor(AmberTheme::TEXT_SECONDARY));
    gfx.drawText(slotX + 2, contentY + 2, c1);
  }

  // PAIR VIEW: rows 3-4 are slot N+1, so the four rows are lower and tighter.
  const int gridRows = pair_view_ ? 2 * kPatternStepRows : kPatternStepRows;
  int gridY = contentY + (pair_view_ ? 13 : 16);
  const int spacing = pair_view_ ? 1 : 2;
  int cellW = (w - 10 - spacing * (kPatternStepColumns - 1)) /
              kPatternStepColumns;
  // Leftover width (7 px in the pair view) becomes extra 1 px gaps so the last
  // column ends at the same 5 px side margin the first one starts at.
  const int gridW = w - 10;
  const int cellRem = gridW - cellW * kPatternStepColumns -
                      spacing * (kPatternStepColumns - 1);
  int cellH = (contentH - (pair_view_ ? 15 : 20) - spacing * (gridRows - 1)) /
              gridRows;
  const int minCellH = pair_view_ ? 10 : 12;
  if (cellH < minCellH) cellH = minCellH;
  const SynthPattern* nextPattern = nullptr;
  if (pair_view_ && nextSlotAvailable()) {
    nextPattern = &mini_acid_.sceneManager().getSynthPattern(
        voice_index_,
        gridSourceSlot(1, true, mini_acid_.pairPlayPhase(voice_index_),
                       mini_acid_.current303PatternIndex(voice_index_)));
  }
  const bool cursorNext = cursorOnNextSlot();
  const int shownSteps = (pair_view_ ? 2 : 1) * SEQ_STEPS;
  const int textDy = pair_view_ ? 2 : 3;

  const bool isPlayingPattern = mini_acid_.isPlaying() && selectedPattern >= 0;

  for (int vi = 0; vi < shownSteps; ++vi) {
    const int slot = vi / SEQ_STEPS;
    const int i = vi % SEQ_STEPS;
    const SynthPattern* shown = slot == 0 ? &pattern : nextPattern;
    int row = i / kPatternStepColumns + slot * kPatternStepRows;
    int col = i % kPatternStepColumns;
    int cellX = x + 5 + col * (cellW + spacing) +
                (col < cellRem ? col : cellRem);
    int cellRowY = gridY + row * (cellH + spacing);

    // Slot 8 has no N+1: its rows are empty and never take the cursor.
    if (!shown) {
      gfx.drawRect(cellX, cellRowY, cellW, cellH, IGfxColor(AmberTheme::GRID_MEDIUM));
      continue;
    }
    // The playhead sits in slot N, or in N+1 while pair play sounds it.
    const bool slotCursor = stepFocus && (cursorNext == (slot == 1));
    bool isCurrent = (slot == playheadPair() && isPlayingPattern && playing == i);
    bool isCursor = (slotCursor && stepCursor == i);
    bool isSelected = slotCursor && isStepSelected(i);

    int8_t note = shown->steps[i].note;
    bool acc = shown->steps[i].accent;
    bool sld = shown->steps[i].slide;
    bool hasNote = (note >= 0);

    IGfxColor bgColor = (col % 4 == 0) ? IGfxColor(AmberTheme::BG_INSET) : IGfxColor(AmberTheme::BG_PANEL);
    gfx.fillRect(cellX, cellRowY, cellW, cellH, bgColor);

    if (isSelected) {
      AmberWidgets::drawGlowBorder(gfx, cellX, cellRowY, cellW, cellH, IGfxColor(AmberTheme::NEON_ORANGE), 1);
    }
    if (isCursor) {
      AmberWidgets::drawGlowBorder(gfx, cellX, cellRowY, cellW, cellH, IGfxColor(AmberTheme::SELECT_BRIGHT), 1);
    } else if (!isSelected) {
      gfx.drawRect(cellX, cellRowY, cellW, cellH, IGfxColor(AmberTheme::GRID_MEDIUM));
    }

    if (isCurrent) {
      AmberWidgets::drawGlowBorder(gfx, cellX, cellRowY, cellW, cellH, IGfxColor(AmberTheme::STATUS_PLAYING), 2);
      float prog = mini_acid_.getStepProgress();
      int scanX = cellX + (int)(prog * (float)(cellW - 1));
      gfx.drawLine(scanX, cellRowY + 1, scanX, cellRowY + cellH - 2, IGfxColor(AmberTheme::NEON_YELLOW));
    }

    if (hasNote || note == -2) {
      char note_label[8];
      formatNoteName(note, note_label, sizeof(note_label));

      IGfxColor noteColor = acc ? IGfxColor(AmberTheme::NEON_ORANGE) : amberVoiceColor(voice_index_);

      int tw = textWidth(gfx, note_label);
      int tx = cellX + (cellW - tw) / 2;
      int ty = cellRowY + textDy;

      if (isCursor) {
        AmberWidgets::drawGlowText(gfx, tx, ty, note_label, IGfxColor(AmberTheme::FOCUS_GLOW), noteColor);
      } else {
        gfx.setTextColor(noteColor);
        gfx.drawText(tx, ty, note_label);
      }
    } else {
      gfx.setTextColor(IGfxColor(AmberTheme::TEXT_DIM));
      gfx.drawText(cellX + cellW/2 - 2, cellRowY + textDy, ".");
    }

    // Micro-timing: 2x2 in the top corner, left = early, right = late.
    if (hasNote) {
      StepTimingMark::draw(gfx, cellX, cellRowY, cellW, 2, shown->steps[i].timing,
                           IGfxColor(AmberTheme::NEON_CYAN));
      // PROB / VEL / CHANCE set: one dot at the bottom centre, between the LEDs.
      if (GroovePuterUndo::StepSettingMarks::synthStepHasNonTimingSettings(shown->steps[i]) &&
          cellW >= 10) {
        gfx.fillRect(cellX + cellW / 2 - 1, cellRowY + cellH - 3, 2, 2,
                     IGfxColor(AmberTheme::NEON_CYAN));
      }
    }

    // PAIR VIEW cells are too low for a LED row: the LEDs sit at the sides.
    const int dotY = pair_view_ ? cellRowY + cellH / 2 : cellRowY + cellH - 4;
    const int ledInset = pair_view_ ? 2 : 4;
    AmberWidgets::drawLED(gfx, cellX + ledInset, dotY, 1, sld, IGfxColor(AmberTheme::NEON_MAGENTA));
    AmberWidgets::drawLED(gfx, cellX + cellW - ledInset, dotY, 1, acc, IGfxColor(AmberTheme::NEON_ORANGE));
  }

  // Scanlines disabled: caused flicker on small TFT

  UI::drawStandardFooter(
      gfx,
      "A/Z:Note F:RTG AltUD:#",
      "Q-I:PAT B:Bank Alt[]:PG");
#else
  drawMinimalStyle(gfx);
#endif
}
