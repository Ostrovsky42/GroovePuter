#include "drum_sequencer_page.h"
#include "../ui_common.h"
#include "src/state/scene_revision.h"
#include "src/state/drum_step_edit.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <utility>
#include <vector>

#include "../ui_input.h"
#include "../help_dialog_frames.h"
#include "../components/bank_selection_bar.h"
#include "../components/label_option.h"
#include "../components/pattern_selection_bar.h"
#include "../components/drum_sequencer_grid.h"
#include "../screen_geometry.h"
#include "../retro_widgets.h"
#include "../amber_widgets.h"
#include "../ui_widgets.h"

namespace retro = RetroWidgets;
namespace amber = AmberWidgets;

#include "../ui_clipboard.h"
#include "../../debug_log.h"
#include "../key_normalize.h"

namespace {
// The shared clipboard holds a complete snapshot for both area and pattern
// copies. Only these bounds differ, so no second buffer is needed for layers.
struct DrumAreaClipboard {
  bool has_area = false;
  uint8_t page = 0, bank = 0, pattern = 0;
  int firstLane = 0, lastLane = 0;
  int firstStep = 0, lastStep = 0;
};

DrumAreaClipboard g_drum_area_clipboard;

const char* drumGenreTag(GenerativeMode mode) {
  switch (mode) {
    case GenerativeMode::Acid: return "ACID";
    case GenerativeMode::Outrun: return "MINIMAL";
    case GenerativeMode::Darksynth: return "TECHNO";
    case GenerativeMode::Electro: return "ELECTRO";
    case GenerativeMode::Rave: return "RAVE";
    case GenerativeMode::Reggae: return "REGGAE";
    case GenerativeMode::TripHop: return "TRIPHOP";
    case GenerativeMode::Broken: return "BROKEN";
    case GenerativeMode::Chip: return "CHIP";
    default: return "ACID";
  }
}
} // namespace

class DrumSequencerMainPage : public Container {
 public:
  DrumSequencerMainPage(MiniAcid& mini_acid, AudioGuard audio_guard);
  void draw(IGfx& gfx) override;
  bool handleEvent(UIEvent& ui_event) override;
  void setContext(int context); // context: (voice << 8) | step

 private:
  void drawMinimalStyle(IGfx& gfx);
  void drawRetroClassicStyle(IGfx& gfx);
  void drawAmberStyle(IGfx& gfx);
  int activeDrumPatternCursor() const;
  int activeDrumStep() const;
  int activeDrumLane() const;
  int activeDrumVoice() const;
  int voiceAt(const DrumPatternSet& pattern, int lane, int step) const;
  bool toneAvailable() const;
  const char* toneName(int voice, const DrumStep& cell) const;
  void cycleTone(bool reset = false);
  void toggleHit(int voice, int step);
  void clearHit(int voice, int step);
  int activeBankCursor() const;
  void setDrumPatternCursor(int cursorIndex);
  void moveDrumCursor(int delta);
  void moveDrumCursorVertical(int delta);
  bool moveSelectionFrameBy(int deltaLane, int deltaStep);
  void focusPatternRow();
  void focusGrid();
  bool patternRowFocused() const;
  void startSelection();
  void updateSelection();
  void clearSelection();
  bool hasSelection() const;
  void getSelectionBounds(int& min_lane, int& max_lane, int& min_step, int& max_step) const;
  bool isCellSelected(int step, int lane) const;
  int patternIndexFromKey(char key) const;
  int bankIndexFromKey(char key) const;
  void setBankIndex(int bankIndex);
  bool bankRowFocused() const;
  // STEP SETTINGS (Alt+E on the grid): PROB, TIMING, VEL, FLAM/ROLL.
  void openStepSettings();
  bool handleStepSettingsKey(const UIEvent& ui_event);
  void adjustStepSetting(int field, int direction);
  void resetStepSetting(int field);  // field < 0 = all fields
  void drawStepSettings(IGfx& gfx) const;
  template <typename F>
  void withAudioGuard(F&& fn) {
      if (audio_guard_) audio_guard_(std::forward<F>(fn));
      else fn();
      GroovePuterState::markSceneMutated();
  }

  template <typename PrepareFn>
  bool commitDrumPatternMutation(PrepareFn&& prepare) {
    GroovePuterUndo::DrumPatternUndoPayload before{};
    SceneManager& manager = mini_acid_.sceneManager();
    if (!GroovePuterUndo::captureCurrentDrumPatternUndo(manager, before)) return false;
    DrumPatternSet after = before.before;
    std::forward<PrepareFn>(prepare)(after);
    if (GroovePuterUndo::sameDrumPattern(before.before, after)) return false;
    if (!GroovePuterUndo::drumPatternUndoTargetAvailable(manager, before)) return false;
    return GroovePuterUndo::undoOwner().commitPrepared(
        GroovePuterUndo::UndoKind::Pattern, before, [&]() {
          const auto apply = [&]() {
            manager.currentScene().drumBanks[before.bankIndex]
                .patterns[before.patternIndex] = after;
          };
          if (audio_guard_) audio_guard_(apply);
          else apply();
        });
  }

  MiniAcid& mini_acid_;
  AudioGuard audio_guard_;
  int drum_step_cursor_;
  int drum_lane_cursor_;
  bool focusRim_ = false;  // Only disambiguates simultaneous PERC 1 hits.
  int drum_pattern_cursor_;
  int bank_index_;
  int bank_cursor_;
  bool bank_focus_;
  bool drum_pattern_focus_;
  std::shared_ptr<Component> grid_component_;
  std::shared_ptr<PatternSelectionBarComponent> pattern_bar_;
  std::shared_ptr<BankSelectionBarComponent> bank_bar_;
  bool chaining_mode_ = false;
  bool has_selection_ = false;
  int selection_start_step_ = 0;
  int selection_start_lane_ = 0;
  bool selection_locked_ = false;
  bool step_settings_open_ = false;
  uint8_t step_settings_field_ = 0;
};

class GlobalDrumFeelPage : public Container {
 public:
  explicit GlobalDrumFeelPage(MiniAcid& mini_acid);
  bool handleEvent(UIEvent& ui_event) override;
 void draw(IGfx& gfx) override;

 private:
  static constexpr int kDrumFxRows = 5;
  static constexpr int kGrooveRows = 2;  // SWING, HUMAN: two fields on one line
  static constexpr float kDrumStep = 0.05f;
  static constexpr float kSwingStep = 0.02f;
  static constexpr float kSwingMax = 0.66f;
  static constexpr float kHumanizeStep = 0.05f;
  static constexpr int kFirstGrooveRow = 1 + kDrumFxRows;  // 6
  static constexpr int kTotalRows = 1 + kDrumFxRows + kGrooveRows; // engine, FX, groove

  void adjustDrumFx(int row, float delta);
  // Groove rows keep the old DRUMS AUTO semantics: -1 is AUTO (the pattern
  // inherits the global groove), a step right from AUTO lands on 0, a step left
  // below 0 returns to AUTO.
  void adjustGroove(int row, int direction);
  void clearGroove(int row);
  void applyDrumEngineSelection();
  void syncDrumEngineSelection();

  MiniAcid& mini_acid_;
  std::vector<std::string> drum_engine_options_;
  std::shared_ptr<LabelOptionComponent> character_control_;
  UIInput::HoldAccelerator hold_accelerator_;
  int selected_row_ = 0;
};

DrumSequencerMainPage::DrumSequencerMainPage(MiniAcid& mini_acid, AudioGuard audio_guard)
  : mini_acid_(mini_acid),
    audio_guard_(std::move(audio_guard)),
    drum_step_cursor_(0),
    drum_lane_cursor_(0),
    drum_pattern_cursor_(0),
    bank_index_(0),
    bank_cursor_(0),
    bank_focus_(false),
    drum_pattern_focus_(true) {
  int drumIdx = mini_acid_.currentDrumPatternIndex();
  if (drumIdx < 0 || drumIdx >= Bank<DrumPatternSet>::kPatterns) drumIdx = 0;
  drum_pattern_cursor_ = drumIdx;
  bank_index_ = mini_acid_.currentDrumBankIndex();
  bank_cursor_ = bank_index_;
  // Pattern and bank share one row (no caption line) so the seven drum lanes
  // get the recovered height.
  pattern_bar_ = std::make_shared<PatternSelectionBarComponent>("");
  bank_bar_ = std::make_shared<BankSelectionBarComponent>("BANK", "AB");
  PatternSelectionBarComponent::Callbacks pattern_callbacks;
  pattern_callbacks.onSelect = [this](int index) {
    if (mini_acid_.songModeEnabled()) return;
    drum_pattern_focus_ = true;
    bank_focus_ = false;
    setDrumPatternCursor(index);
    withAudioGuard([&]() { mini_acid_.setDrumPatternIndex(index); });
  };
  pattern_bar_->setCallbacks(std::move(pattern_callbacks));
  BankSelectionBarComponent::Callbacks bank_callbacks;
  bank_callbacks.onSelect = [this](int index) {
    if (mini_acid_.songModeEnabled()) return;
    bank_focus_ = true;
    drum_pattern_focus_ = false;
    bank_cursor_ = index;
    setBankIndex(index);
  };
  bank_bar_->setCallbacks(std::move(bank_callbacks));
  DrumSequencerGridComponent::Callbacks callbacks;
  callbacks.onToggle = [this](int step, int voice) {
    focusGrid();
    drum_step_cursor_ = step;
    drum_lane_cursor_ = GroovePuterUi::drumVoiceLane(voice);
    focusRim_ = voice == 6;
    toggleHit(activeDrumVoice(), step);
  };
  callbacks.cursorStep = [this]() { return activeDrumStep(); };
  callbacks.cursorVoice = [this]() { return activeDrumVoice(); };
  callbacks.gridFocused = [this]() { return !patternRowFocused() && !bankRowFocused(); };
  callbacks.currentStep = [this]() { return mini_acid_.currentStep(); };
  callbacks.isSelected = [this](int step, int voice) { return isCellSelected(step, GroovePuterUi::drumVoiceLane(voice)); };
  grid_component_ = std::make_shared<DrumSequencerGridComponent>(mini_acid_, std::move(callbacks));
  addChild(grid_component_);
}

int DrumSequencerMainPage::activeDrumPatternCursor() const {
  int idx = drum_pattern_cursor_;
  if (idx < 0) idx = 0;
  if (idx >= Bank<DrumPatternSet>::kPatterns)
    idx = Bank<DrumPatternSet>::kPatterns - 1;
  return idx;
}

int DrumSequencerMainPage::activeDrumStep() const {
  int idx = drum_step_cursor_;
  if (idx < 0) idx = 0;
  if (idx >= SEQ_STEPS) idx = SEQ_STEPS - 1;
  return idx;
}

int DrumSequencerMainPage::activeDrumLane() const {
  return std::clamp(drum_lane_cursor_, 0, GroovePuterUi::kDrumLaneCount - 1);
}

int DrumSequencerMainPage::voiceAt(const DrumPatternSet& pattern, int lane, int step) const {
  using namespace GroovePuterUi;
  if (lane == kPerc1Lane && focusRim_ && drumLayered(pattern, step)) return 6;
  if (lane != kPerc1Lane) return drumLaneVoice(lane);
  return drumEditableVoice(pattern, lane, step, mini_acid_.currentDrumEngineName());
}

int DrumSequencerMainPage::activeDrumVoice() const {
  return voiceAt(mini_acid_.sceneManager().getCurrentDrumPattern(),
                 activeDrumLane(), activeDrumStep());
}

void DrumSequencerMainPage::toggleHit(int voice, int step) {
  commitDrumPatternMutation([&](DrumPatternSet& pattern) {
    DrumStep& value = pattern.voices[voice].steps[step];
    value.hit = !value.hit;
    value.accent = false;
    // Removing a legacy rim must allow Enter to put that rim back.
    if (voice == 6 && !pattern.voices[4].steps[step].hit)
      pattern.voices[4].steps[step].setPrefersRim(true);
  });
}

void DrumSequencerMainPage::clearHit(int voice, int step) {
  commitDrumPatternMutation([&](DrumPatternSet& pattern) {
    auto& cell = pattern.voices[voice].steps[step];
    if (voice == 6 && cell.hit && !pattern.voices[4].steps[step].hit)
      pattern.voices[4].steps[step].setPrefersRim(true);
    cell.hit = cell.accent = false;
  });
}

bool DrumSequencerMainPage::toneAvailable() const {
  const int lane = activeDrumLane();
  if (has_selection_ && selection_start_lane_ != lane) return false;
  if (lane == GroovePuterUi::kPerc2Lane) return true;
  if (lane != GroovePuterUi::kPerc1Lane) return false;
  // The KPR-77 has no local rim. Keep an existing layer reachable, but
  // never offer to move an ordinary hit to the silent voice.
  return mini_acid_.currentDrumEngineName() != "KPR77" ||
         mini_acid_.sceneManager().getCurrentDrumPattern().voices[6].steps[activeDrumStep()].hit;
}

const char* DrumSequencerMainPage::toneName(int voice, const DrumStep& cell) const {
  if (voice == 5) return cell.isCymbal() ? "CYM" : "HIGH TOM";
  if (voice == 6) {
    const auto& engine = mini_acid_.currentDrumEngineName();
    if (engine == "606") return "CYM";
    return engine == "KPR77" ? "RIM MIDI" : "RIM";
  }
  return "MID TOM";
}

void DrumSequencerMainPage::cycleTone(bool reset) {
  using namespace GroovePuterUi;
  if (!toneAvailable()) return;
  int lane = activeDrumLane(), endLane = lane;
  int first = activeDrumStep(), last = first;
  if (has_selection_) getSelectionBounds(lane, endLane, first, last);
  const auto& current = mini_acid_.sceneManager().getCurrentDrumPattern();
  // Selecting a layer must not dirty the scene or consume an Undo entry.
  if (lane == kPerc1Lane && first == last && drumLayered(current, first)) {
    focusRim_ = !reset && !focusRim_;
    return;
  }
  const bool cymbal = lane == kPerc2Lane;
  const bool alternate = !reset && (cymbal ? !current.voices[5].steps[first].isCymbal()
      : mini_acid_.currentDrumEngineName() != "KPR77" && drumCellVoice(current, lane, first) != 6);
  bool skipped = false;
  commitDrumPatternMutation([&](DrumPatternSet& pattern) {
    for (int step = first; step <= last; ++step) {
      if (cymbal) {
        pattern.voices[5].steps[step].setCymbal(alternate);
      } else if (drumLayered(pattern, step)) {
        skipped = true;
      } else if ((drumCellVoice(pattern, lane, step) == 6) != alternate) {
        auto& mid = pattern.voices[4].steps[step];
        auto& rim = pattern.voices[6].steps[step];
        // Move all musical fields, even those on the quiet step. Reserved
        // flags (including Song ownership) stay at their original address.
        const auto midFlags = mid.unused;
        const auto rimFlags = rim.unused;
        std::swap(mid, rim);
        mid.unused = midFlags;
        rim.unused = rimFlags;
        mid.setPrefersRim(alternate);
      }
    }
  });
  if (skipped) UI::showToast("LAYERED HITS KEPT", 900);
  if (!toneAvailable()) step_settings_field_ = 0;
}

int DrumSequencerMainPage::activeBankCursor() const {
  int cursor = bank_cursor_;
  if (cursor < 0) cursor = 0;
  if (cursor >= kBankCount) cursor = kBankCount - 1;
  return cursor;
}

void DrumSequencerMainPage::setDrumPatternCursor(int cursorIndex) {
  int cursor = cursorIndex;
  if (cursor < 0) cursor = 0;
  if (cursor >= Bank<DrumPatternSet>::kPatterns)
    cursor = Bank<DrumPatternSet>::kPatterns - 1;
  drum_pattern_cursor_ = cursor;
}

void DrumSequencerMainPage::moveDrumCursor(int delta) {
  if (mini_acid_.songModeEnabled()) {
    drum_pattern_focus_ = false;
    bank_focus_ = false;
  }
  if (bank_focus_) {
    int cursor = activeBankCursor();
    cursor = (cursor + delta) % kBankCount;
    if (cursor < 0) cursor += kBankCount;
    bank_cursor_ = cursor;
    return;
  }
  if (drum_pattern_focus_) {
    int cursor = activeDrumPatternCursor();
    cursor = (cursor + delta) % Bank<DrumPatternSet>::kPatterns;
    if (cursor < 0) cursor += Bank<DrumPatternSet>::kPatterns;
    drum_pattern_cursor_ = cursor;
    return;
  }
  int step = activeDrumStep();
  step = (step + delta) % SEQ_STEPS;
  if (step < 0) step += SEQ_STEPS;
  drum_step_cursor_ = step;
}

void DrumSequencerMainPage::moveDrumCursorVertical(int delta) {
  if (delta == 0) return;
  if (mini_acid_.songModeEnabled()) {
    drum_pattern_focus_ = false;
    bank_focus_ = false;
  }
  if (bank_focus_) {
    if (delta > 0) {
      drum_pattern_focus_ = true;
      bank_focus_ = false;
    }
    return;
  }
  if (drum_pattern_focus_) {
    if (delta > 0) {
      drum_pattern_focus_ = false;
    }
    if (delta < 0 && !mini_acid_.songModeEnabled()) {
      bank_cursor_ = bank_index_;
      bank_focus_ = true;
      drum_pattern_focus_ = false;
    }
    return;
  }

  const int newLane = activeDrumLane() + delta;
  if (newLane < 0 || newLane >= GroovePuterUi::kDrumLaneCount) {
    drum_pattern_focus_ = true;
    drum_pattern_cursor_ = activeDrumStep() % Bank<DrumPatternSet>::kPatterns;
    return;
  }
  drum_lane_cursor_ = newLane;
}

void DrumSequencerMainPage::startSelection() {
  has_selection_ = true;
  selection_locked_ = false;
  selection_start_step_ = activeDrumStep();
  selection_start_lane_ = activeDrumLane();
}

void DrumSequencerMainPage::updateSelection() {
  if (!has_selection_) startSelection();
}

void DrumSequencerMainPage::clearSelection() {
  has_selection_ = false;
  selection_locked_ = false;
}

bool DrumSequencerMainPage::hasSelection() const {
  return has_selection_;
}

void DrumSequencerMainPage::getSelectionBounds(int& min_lane, int& max_lane, int& min_step, int& max_step) const {
  int a_step = selection_start_step_;
  if (a_step < 0) a_step = 0;
  if (a_step >= SEQ_STEPS) a_step = SEQ_STEPS - 1;
  int b_step = drum_step_cursor_;
  if (b_step < 0) b_step = 0;
  if (b_step >= SEQ_STEPS) b_step = SEQ_STEPS - 1;

  const int a_lane = std::clamp(selection_start_lane_, 0, GroovePuterUi::kDrumLaneCount - 1);
  const int b_lane = activeDrumLane();

  min_step = std::min(a_step, b_step);
  max_step = std::max(a_step, b_step);
  min_lane = std::min(a_lane, b_lane);
  max_lane = std::max(a_lane, b_lane);
}

bool DrumSequencerMainPage::isCellSelected(int step, int lane) const {
  if (!has_selection_) return false;
  int min_lane, max_lane, min_step, max_step;
  getSelectionBounds(min_lane, max_lane, min_step, max_step);
  return lane >= min_lane && lane <= max_lane &&
         step >= min_step && step <= max_step;
}

bool DrumSequencerMainPage::moveSelectionFrameBy(int deltaLane, int deltaStep) {
  if (!has_selection_) return false;
  int min_lane, max_lane, min_step, max_step;
  getSelectionBounds(min_lane, max_lane, min_step, max_step);

  int dst_min_lane = min_lane + deltaLane;
  int dst_max_lane = max_lane + deltaLane;
  int dst_min_step = min_step + deltaStep;
  int dst_max_step = max_step + deltaStep;
  if (dst_min_lane < 0 || dst_max_lane >= GroovePuterUi::kDrumLaneCount) return false;
  if (dst_min_step < 0 || dst_max_step >= SEQ_STEPS) return false;

  selection_start_lane_ += deltaLane;
  selection_start_step_ += deltaStep;
  drum_lane_cursor_ += deltaLane;
  drum_step_cursor_ += deltaStep;
  return true;
}

void DrumSequencerMainPage::focusPatternRow() {
  setDrumPatternCursor(drum_pattern_cursor_);
  drum_pattern_focus_ = true;
  bank_focus_ = false;
}

void DrumSequencerMainPage::focusGrid() {
  drum_pattern_focus_ = false;
  bank_focus_ = false;
  drum_step_cursor_ = activeDrumStep();
  drum_lane_cursor_ = activeDrumLane();
}

bool DrumSequencerMainPage::patternRowFocused() const {
  if (mini_acid_.songModeEnabled()) return false;
  return drum_pattern_focus_;
}

bool DrumSequencerMainPage::bankRowFocused() const {
  if (mini_acid_.songModeEnabled()) return false;
  return bank_focus_;
}

int DrumSequencerMainPage::patternIndexFromKey(char key) const {
  return qwertyToPatternIndex(key);
}

int DrumSequencerMainPage::bankIndexFromKey(char key) const {
  switch (key) {
    case '1': return 0;
    case '2': return 1;
    case '3': return 2;
    case '4': return 3;
    default: return -1;
  }
}

void DrumSequencerMainPage::setBankIndex(int bankIndex) {
  if (bankIndex < 0) bankIndex = 0;
  if (bankIndex >= kBankCount) bankIndex = kBankCount - 1;
  if (bank_index_ == bankIndex) return;
  bank_index_ = bankIndex;
  withAudioGuard([&]() { mini_acid_.setDrumBankIndex(bank_index_); });
}

void DrumSequencerMainPage::setContext(int context) {
    int voice = (context >> 8) & 0xFF;
    int step = context & 0xFF;
    
    if (voice >= 0 && voice < NUM_DRUM_VOICES) {
      drum_lane_cursor_ = GroovePuterUi::drumVoiceLane(voice);
      focusRim_ = voice == 6;
    }
    if (step >= 0 && step < SEQ_STEPS) drum_step_cursor_ = step;
    
    // Sync cursors with engine
    drum_pattern_cursor_ = mini_acid_.currentDrumPatternIndex();
    bank_index_ = mini_acid_.currentDrumBankIndex();
    bank_cursor_ = bank_index_;
    
    drum_pattern_focus_ = false;
    bank_focus_ = false;
    focusGrid();
}

bool DrumSequencerMainPage::handleEvent(UIEvent& ui_event) {
  if (pattern_bar_ && pattern_bar_->handleEvent(ui_event)) return true;
  if (bank_bar_ && bank_bar_->handleEvent(ui_event)) return true;
  if (Container::handleEvent(ui_event)) return true;

  if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT) {
    switch (ui_event.app_event_type) {
      case GROOVEPUTER_APP_EVENT_COPY: {
        const auto& current = mini_acid_.sceneManager().getCurrentDrumPattern();
        std::memcpy(g_drum_pattern_clipboard.pattern.voices, current.voices, sizeof(current.voices));
        auto& area = g_drum_area_clipboard;
        area.has_area = has_selection_;
        g_drum_pattern_clipboard.has_pattern = !has_selection_;
        if (has_selection_) {
          getSelectionBounds(area.firstLane, area.lastLane, area.firstStep, area.lastStep);
          area.page = mini_acid_.currentPageIndex();
          area.bank = mini_acid_.currentDrumBankIndex();
          area.pattern = mini_acid_.currentDrumPatternIndex();
          selection_locked_ = true;
          char msg[32];
          std::snprintf(msg, sizeof(msg), "COPIED %d CELLS",
                        (area.lastLane - area.firstLane + 1) * (area.lastStep - area.firstStep + 1));
          UI::showToast(msg, 800);
        } else {
          UI::showToast("COPIED PATTERN", 800);
        }
        return true;
      }
      case GROOVEPUTER_APP_EVENT_PASTE: {
        using namespace GroovePuterUi;
        const auto& area = g_drum_area_clipboard;
        const bool whole = g_drum_pattern_clipboard.has_pattern;
        if (!whole && !area.has_area) return false;
        const auto& src = g_drum_pattern_clipboard.pattern;
        int row = activeDrumLane(), step = activeDrumStep();
        if (has_selection_) {
          int endLane, endStep;
          getSelectionBounds(row, endLane, step, endStep);
        }
        if (!whole && row != area.firstLane && area.firstLane <= kPerc1Lane &&
            area.lastLane >= kPerc1Lane) {
          for (int s = area.firstStep; s <= area.lastStep; ++s) {
            if (drumLayered(src, s)) {
              UI::showToast("TWO LAYERS: PASTE TO PR1", 1000);
              return true;
            }
          }
        }
        const bool changed = commitDrumPatternMutation([&](DrumPatternSet& pattern) {
          if (whole) {
            pasteDrumSteps(pattern, src);
            return;
          }
          for (int lane = area.firstLane; lane <= area.lastLane; ++lane) {
            const int destLane = row + lane - area.firstLane;
            if (destLane >= kDrumLaneCount) break;
            const int v = drumLaneVoice(destLane);
            for (int s = area.firstStep; s <= area.lastStep; ++s) {
              const int dst = step + s - area.firstStep;
              if (dst >= SEQ_STEPS) break;
              const int source = lane == destLane ? v : drumCellVoice(src, lane, s);
              pasteDrumStep(pattern.voices[v].steps[dst], src.voices[source].steps[s],
                            v, lane == destLane);
              if (destLane == kPerc1Lane) {
                auto& rim = pattern.voices[6].steps[dst];
                if (lane == kPerc1Lane) pasteDrumStep(rim, src.voices[6].steps[s], 6, true);
                else rim.hit = rim.accent = false;
              }
            }
          }
        });
        UI::showToast(changed ? "PASTED" : "PASTE: NO CHANGE", 800);
        if (has_selection_) clearSelection();
        return true;
      }
      default:
        return false;
    }
  }
  if (ui_event.event_type != GROOVEPUTER_KEY_DOWN) return false;

  // Alt+Esc must be handled before global Esc navigation.
  if ((ui_event.scancode == GROOVEPUTER_ESCAPE || ui_event.key == 0x1B) && ui_event.alt) {
    chaining_mode_ = !chaining_mode_;
    return true;
  }

  // Local ESC/backtick: clear selection first.
  if ((ui_event.scancode == GROOVEPUTER_ESCAPE || ui_event.key == '`' || ui_event.key == '~') && has_selection_) {
    clearSelection();
    return true;
  }

  // Let parent handle global navigation ([ ] page jumps, help, back, etc.)
  // IMPORTANT: we do NOT want to steal them here.
  if (UIInput::isGlobalNav(ui_event)) return false;

  bool handled = false;
  
  // Arrow-first: Cardputer may deliver arrows in scancode OR key.
  // Keep vim-keys only as silent fallback (not in footer hints).
  int nav = UIInput::navCode(ui_event);
  bool extend_selection = ui_event.ctrl;
  if (extend_selection && selection_locked_) selection_locked_ = false;
  if (selection_locked_ && has_selection_ && !extend_selection && !patternRowFocused() && !bankRowFocused()) {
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
        int next = mini_acid_.currentPageIndex() - 1;
        if (next < 0) next = UI::kPageCount - 1;
        mini_acid_.tryManualPageSwitch(next);
        handled = true;
        break;
      }
      if (extend_selection && !patternRowFocused() && !bankRowFocused()) updateSelection();
      moveDrumCursor(-1);
      handled = true;
      break;
    case GROOVEPUTER_RIGHT:
      if (ui_event.alt) {
        int next = (mini_acid_.currentPageIndex() + 1) % UI::kPageCount;
        mini_acid_.tryManualPageSwitch(next);
        handled = true;
        break;
      }
      if (extend_selection && !patternRowFocused() && !bankRowFocused()) updateSelection();
      moveDrumCursor(1);
      handled = true;
      break;
    case GROOVEPUTER_UP:
      if (extend_selection && !patternRowFocused() && !bankRowFocused()) updateSelection();
      moveDrumCursorVertical(-1);
      handled = true;
      break;
    case GROOVEPUTER_DOWN:
      if (extend_selection && !patternRowFocused() && !bankRowFocused()) updateSelection();
      moveDrumCursorVertical(1);
      handled = true;
      break;
    default:
      break;
  }

  if (handled) return true;

  char key = ui_event.key;
  if (key == 0) {
    if (ui_event.scancode >= GROOVEPUTER_F1 && ui_event.scancode <= GROOVEPUTER_F8) {
      key = static_cast<char>('1' + (ui_event.scancode - GROOVEPUTER_F1));
    }
  }
  char lowerKey = key ? static_cast<char>(std::tolower(static_cast<unsigned char>(key))) : 0;

  // Bank Selection (Ctrl + 1..2)
  if (ui_event.ctrl && !ui_event.alt && key >= '1' && key <= '2') {
    int bankIdx = bankIndexFromKey(key);
    if (bankIdx >= 0) {
      setBankIndex(bankIdx);
      if (!mini_acid_.songModeEnabled()) {
        bank_focus_ = true;
        drum_pattern_focus_ = false;
      }
      UI::showToast(bankIdx == 0 ? "Bank: A" : "Bank: B", 800);
      return true;
    }
  }

  if (key == '\n' || key == '\r') {
    if (has_selection_) {
      int min_lane, max_lane, min_step, max_step;
      getSelectionBounds(min_lane, max_lane, min_step, max_step);
      if (min_lane == max_lane && min_step == max_step) {
        clearSelection();
        return true;
      }
    }
    if (bankRowFocused()) {
      if (mini_acid_.songModeEnabled()) return true;
      setBankIndex(activeBankCursor());
    } else if (patternRowFocused()) {
      int cursor = activeDrumPatternCursor();
      withAudioGuard([&]() { mini_acid_.setDrumPatternIndex(cursor); });
    } else {
      toggleHit(activeDrumVoice(), activeDrumStep());
    }
    return true;
  }

  // Pattern quick select (Q-I)
  int patternIdx = patternIndexFromKey(lowerKey);
  if (patternIdx < 0) {
      patternIdx = scancodeToPatternIndex(ui_event.scancode);
  }
  
  if (patternIdx >= 0) {
    if (mini_acid_.songModeEnabled()) return true;
    focusPatternRow();
    setDrumPatternCursor(patternIdx);
    withAudioGuard([&]() { 
        mini_acid_.setDrumPatternIndex(patternIdx); 
        if (chaining_mode_) {
            // Find next empty position in song and append
            SongTrack track = SongTrack::Drums;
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

  bool key_a = (lowerKey == 'a') || (ui_event.scancode == GROOVEPUTER_A);
  bool key_b = (lowerKey == 'b') || (ui_event.scancode == GROOVEPUTER_B);
  bool key_g = (lowerKey == 'g') || (ui_event.scancode == GROOVEPUTER_G);
  bool key_c = (lowerKey == 'c') || (ui_event.scancode == GROOVEPUTER_C);
  bool key_v = (lowerKey == 'v') || (ui_event.scancode == GROOVEPUTER_V);

  if (key_a && ui_event.ctrl && !ui_event.alt) {
    // Ctrl+A: select every voice and step of the pattern.
    focusGrid();
    selection_start_step_ = 0;
    selection_start_lane_ = 0;
    drum_step_cursor_ = SEQ_STEPS - 1;
    drum_lane_cursor_ = GroovePuterUi::kDrumLaneCount - 1;
    has_selection_ = true;
    selection_locked_ = false;
    UI::showToast("ALL STEPS SELECTED", 800);
    return true;
  }
  if (key_a) {
    focusGrid();
    const int step = activeDrumStep();
    const int voice = activeDrumVoice();
    const DrumPatternSet& current =
        mini_acid_.sceneManager().getCurrentDrumPattern();
    if (!current.voices[voice].steps[step].hit) {
      UI::showToast("ACCENT: ADD HIT", 800);
      return true;
    }
    commitDrumPatternMutation([&](DrumPatternSet& pattern) {
      pattern.voices[voice].steps[step].accent =
          !pattern.voices[voice].steps[step].accent;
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
  // Fn+G is no longer reserved by isGlobalNav; it must not fall into the
  // unmodified legacy whole-pattern randomizer.
  if (key_g && !ui_event.meta) {
    if (UI::rejectLegacyGeneration()) return true;
    if (ui_event.ctrl) {
      int voice = activeDrumVoice();
      withAudioGuard([&]() { mini_acid_.randomizeDrumVoice(voice); });
    } else if (ui_event.alt) {
      withAudioGuard([&]() { mini_acid_.randomizeDrumPatternChaos(); });
    } else {
      withAudioGuard([&]() { mini_acid_.randomizeDrumPattern(); });
    }
    return true;
  }
  if (key_c && ui_event.ctrl) {
    UIEvent app_evt{};
    app_evt.event_type = GROOVEPUTER_APPLICATION_EVENT;
    app_evt.app_event_type = GROOVEPUTER_APP_EVENT_COPY;
    return handleEvent(app_evt);
  }
  if (key_v && ui_event.ctrl) {
    UIEvent app_evt{};
    app_evt.event_type = GROOVEPUTER_APPLICATION_EVENT;
    app_evt.app_event_type = GROOVEPUTER_APP_EVENT_PASTE;
    return handleEvent(app_evt);
  }

  if (key == '\b' || key == 0x7F) {
    if (ui_event.alt) {
        // Alt+Backspace no longer clears; Ctrl+Backspace does (as on SYNTH).
        UI::showToast("CTRL+BKSP CLEARS PATTERN", 1000);
        return true;
    } else if (ui_event.ctrl) {
        // Ctrl+Backspace = Clear Pattern (one undoable mutation), as on SYNTH:
        // the whole pattern, with or without a selection. The toast reports
        // the actual result.
        bool prepared = false;
        bool anySet = false;
        const bool changed = commitDrumPatternMutation([&](DrumPatternSet& pattern) {
            prepared = true;
            for (int v = 0; v < NUM_DRUM_VOICES; ++v) {
                for (int i = 0; i < SEQ_STEPS; ++i) {
                    anySet = anySet || pattern.voices[v].steps[i].hit ||
                             pattern.voices[v].steps[i].accent;
                    pattern.voices[v].steps[i].hit = false;
                    pattern.voices[v].steps[i].accent = false;
                }
            }
        });
        if (has_selection_) clearSelection();
        UI::showToast(changed                 ? "DRUMS CLEARED  CTRL+Z UNDO"
                      : (prepared && !anySet) ? "DRUMS ALREADY CLEAR"
                                              : "DRUMS CLEAR FAILED",
                      1000);
        return true;
    } else if (has_selection_) {
        int min_v, max_v, min_s, max_s;
        getSelectionBounds(min_v, max_v, min_s, max_s);
        commitDrumPatternMutation([&](DrumPatternSet& pattern) {
            for (int v = min_v; v <= max_v; ++v) {
                for (int s = min_s; s <= max_s; ++s) {
                    auto& cell = pattern.voices[GroovePuterUi::drumLaneVoice(v)].steps[s];
                    cell.hit = cell.accent = false;
                    if (v == GroovePuterUi::kPerc1Lane) {
                      auto& rim = pattern.voices[6].steps[s];
                      rim.hit = rim.accent = false;
                    }
                }
            }
        });
        clearSelection();
        return true;
    } else {
        // Backspace = clear the current voice/step (one undoable mutation)
        int voice = activeDrumVoice();
        int step = activeDrumStep();
        if (!patternRowFocused() && !bankRowFocused()) {
            clearHit(voice, step);
            return true;
        }
    }
  }

  return false;
}

void DrumSequencerMainPage::draw(IGfx& gfx) {
  if (step_settings_open_) {
    drawStepSettings(gfx);
    return;
  }
  GrooveboxStyle style = UI::currentStyle;
  auto* grid = static_cast<DrumSequencerGridComponent*>(grid_component_.get());

  switch (style) {
    case GrooveboxStyle::AMBER:
      grid->setStyle(style);
      drawAmberStyle(gfx);
      break;
    case GrooveboxStyle::RETRO_CLASSIC:
    case GrooveboxStyle::MINIMAL:
    default:
      grid->useEditorLayout();
      drawRetroClassicStyle(gfx);
      break;
  }
}

void DrumSequencerMainPage::openStepSettings() {
  focusGrid();
  step_settings_open_ = true;
  step_settings_field_ = 0;
}

void DrumSequencerMainPage::adjustStepSetting(int field, int direction) {
  namespace Edit = GroovePuterUndo::DrumStepEdit;
  if (field == Edit::kFieldCount) return cycleTone();
  if (field < 0 || field >= Edit::kFieldCount) return;
  int min_lane = activeDrumLane(), max_lane = min_lane;
  int min_step = activeDrumStep(), max_step = min_step;
  if (has_selection_) getSelectionBounds(min_lane, max_lane, min_step, max_step);
  // One press is one canonical drum mutation, so one Undo step. The first
  // cell of the area decides the new value (same rule as synth Alt+E).
  commitDrumPatternMutation([&](DrumPatternSet& pattern) {
    const DrumStep anchor = pattern.voices[voiceAt(pattern, min_lane, min_step)].steps[min_step];
    for (int v = min_lane; v <= max_lane; ++v) {
      for (int s = min_step; s <= max_step; ++s) {
        Edit::applyField(pattern.voices[voiceAt(pattern, v, s)].steps[s], anchor, field, direction);
      }
    }
  });
}

// Backspace in STEP SETTINGS: the field under the cursor (or, with field < 0,
// every field) of the whole area back to a plain step. One press is one Undo.
void DrumSequencerMainPage::resetStepSetting(int field) {
  namespace Edit = GroovePuterUndo::DrumStepEdit;
  namespace Marks = GroovePuterUndo::StepSettingMarks;
  if (field == Edit::kFieldCount) return cycleTone(true);
  if (field >= Edit::kFieldCount) return;
  int min_lane = activeDrumLane(), max_lane = min_lane;
  int min_step = activeDrumStep(), max_step = min_step;
  if (has_selection_) getSelectionBounds(min_lane, max_lane, min_step, max_step);
  commitDrumPatternMutation([&](DrumPatternSet& pattern) {
    for (int v = min_lane; v <= max_lane; ++v) {
      for (int s = min_step; s <= max_step; ++s) {
        DrumStep& st = pattern.voices[voiceAt(pattern, v, s)].steps[s];
        if (field < 0 || field == Edit::kFieldProb)
          st.probability = static_cast<uint8_t>(Marks::kDefaultProbability);
        if (field < 0 || field == Edit::kFieldTiming)
          st.timing = static_cast<int8_t>(Marks::kDefaultTiming);
        if (field < 0 || field == Edit::kFieldVelocity)
          st.velocity = static_cast<uint8_t>(Marks::kDefaultVelocity);
        if (field < 0 || field == Edit::kFieldOrnament)
          Edit::setOrnament(st, Edit::Ornament::None);
      }
    }
  });
}

bool DrumSequencerMainPage::handleStepSettingsKey(const UIEvent& ui_event) {
  namespace Edit = GroovePuterUndo::DrumStepEdit;
  const bool esc = ui_event.key == 0x1B ||
                   ui_event.scancode == GROOVEPUTER_ESCAPE;
  const bool enter = ui_event.key == '\n' || ui_event.key == '\r';
  if (esc || enter) {
    step_settings_open_ = false;
    return true;
  }
  if (ui_event.key == '\b' || ui_event.key == 0x7F) {
    // Backspace = this field to its default; Ctrl+Backspace = all fields.
    resetStepSetting(ui_event.ctrl ? -1 : static_cast<int>(step_settings_field_));
    return true;
  }
  if (isDrumToneKey(ui_event)) {
    if (!ui_event.repeat) cycleTone();
    return true;
  }
  const int fields = Edit::kFieldCount + (toneAvailable() ? 1 : 0);
  const int nav = UIInput::navCode(ui_event);
  if (nav == GROOVEPUTER_UP) {
    step_settings_field_ = static_cast<uint8_t>(
        (step_settings_field_ + fields - 1) % fields);
  } else if (nav == GROOVEPUTER_DOWN) {
    step_settings_field_ = static_cast<uint8_t>(
        (step_settings_field_ + 1) % fields);
  } else if (nav == GROOVEPUTER_LEFT || ui_event.key == '-') {
    adjustStepSetting(step_settings_field_, -1);
  } else if (nav == GROOVEPUTER_RIGHT || ui_event.key == '=' ||
             ui_event.key == '+') {
    adjustStepSetting(step_settings_field_, 1);
  }
  // Modal: every other key (Alt+E included) is swallowed so a stray press
  // cannot edit the grid, switch the slot or regenerate.
  return true;
}

void DrumSequencerMainPage::drawStepSettings(IGfx& gfx) const {
  namespace Edit = GroovePuterUndo::DrumStepEdit;
  if (!step_settings_open_) return;
  const auto p = UI::arrangementStyle();
  gfx.fillRect(0, Layout::CONTENT.y, gfx.width(), Layout::FOOTER.y - Layout::CONTENT.y, p.background);
  int min_lane = activeDrumLane(), max_lane = min_lane;
  int min_step = activeDrumStep(), max_step = min_step;
  if (has_selection_) getSelectionBounds(min_lane, max_lane, min_step, max_step);
  const int count = (max_lane - min_lane + 1) * (max_step - min_step + 1);
  const auto& pat = mini_acid_.sceneManager().getCurrentDrumPattern();
  const int voice = voiceAt(pat, min_lane, min_step);
  const DrumStep& st = pat.voices[voice].steps[min_step];
  const bool tone = toneAvailable();
  bool mixedTone = false;
  bool mixed[Edit::kFieldCount] = {false, false, false, false};
  if (count > 1) {
    for (int v = min_lane; v <= max_lane; ++v) {
      for (int s = min_step; s <= max_step; ++s) {
        const int other = voiceAt(pat, v, s);
        const auto& cell = pat.voices[other].steps[s];
        if (tone && (voice != other || cell.isCymbal() != st.isCymbal() ||
                     (v == GroovePuterUi::kPerc1Lane && GroovePuterUi::drumLayered(pat, s))))
          mixedTone = true;
        for (int f = 0; f < Edit::kFieldCount; ++f) {
          if (GroovePuterUndo::StepSettingMarks::drumFieldDiffers(
                  st, cell, f))
            mixed[f] = true;
        }
      }
    }
  }

  gfx.drawRect(4, 17, 232, 99, p.divider);
  char line[32];
  if (count > 1) std::snprintf(line, sizeof(line), "SEL %d", count);
  else std::snprintf(line, sizeof(line), "%.3s   STEP %02d",
                     drumVoiceKeyLabel(mini_acid_.currentDrumEngineName(), voice) + 1,
                     min_step + 1);
  gfx.setTextColor(p.text);
  gfx.drawText(8, 21, line);
  gfx.fillRect(5, 33, 230, 1, p.rule);

  char values[Edit::kFieldCount][12];
  std::snprintf(values[0], sizeof(values[0]), "%d%%", static_cast<int>(st.probability));
  std::snprintf(values[1], sizeof(values[1]), "%+d t", static_cast<int>(st.timing));
  std::snprintf(values[2], sizeof(values[2]), "%d", static_cast<int>(st.velocity));
  std::snprintf(values[3], sizeof(values[3]), "%s", Edit::ornamentName(st));
  for (int i = 0; i < Edit::kFieldCount; ++i) {
    if (mixed[i]) std::snprintf(values[i], sizeof(values[i]), "MIXED");
  }
  static const char* const kLabels[Edit::kFieldCount] = {"PROB", "TIMING", "VEL", "FLAM/ROLL"};
  for (int i = 0; i < Edit::kFieldCount; ++i) {
    const int ry = tone ? 39 + i * 16 : 41 + i * 20;
    const bool sel = i == step_settings_field_;
    const bool custom = GroovePuterUndo::StepSettingMarks::drumFieldCustom(st, i) || mixed[i];
    if (sel) gfx.fillRect(5, ry - 3, 230, 13, p.cursor);
    gfx.setTextColor(sel ? p.background : p.secondary);
    gfx.drawText(8, ry, kLabels[i]);
    if (i < Edit::kFieldOrnament) {
      const int y = ry + 3;
      gfx.fillRect(75, y, 93, 1, sel ? p.secondary : p.rule);
      if (i == Edit::kFieldTiming) {
        gfx.fillRect(121, y - 4, 1, 9, sel ? p.rule : p.secondary);
        if (!mixed[i]) {
          const int x = 121 + st.timing * 46 / Edit::kTimingMax;
          gfx.fillRect(x, y - 4, 1, 9, sel ? p.background : p.ink);
          gfx.fillRect(x - 1, y - 5, 3, 2, sel ? p.background : p.ink);
        }
        if (sel && !tone) {
          gfx.setTextColor(p.secondary);
          gfx.drawText(75, y + 8, "EARLY");
          gfx.drawText(144, y + 8, "LATE");
        }
      } else if (!mixed[i]) {
        const int w = i == Edit::kFieldProb ? st.probability * 93 / 100
                                                   : st.velocity * 93 / Edit::kVelocityMax;
        if (w) gfx.fillRect(75, y, w, 2, sel ? p.background : p.ink);
      }
    }
    gfx.setTextColor(sel ? p.background : custom ? p.warning : p.text);
    gfx.drawText(206 - textWidth(gfx, values[i]) / 2, ry, values[i]);
  }
  if (tone) {
    const bool layered = count == 1 && min_lane == GroovePuterUi::kPerc1Lane &&
                         GroovePuterUi::drumLayered(pat, min_step);
    const bool sel = step_settings_field_ == Edit::kFieldCount;
    if (sel) gfx.fillRect(5, 100, 230, 13, p.cursor);
    gfx.setTextColor(sel ? p.background : p.secondary);
    gfx.drawText(8, 103, layered ? (voice == 6 ? "LAYER 2/2" : "LAYER 1/2") : "TONE");
    gfx.drawText(119, 103, "V");
    const char* name = mixedTone ? "MIXED" : toneName(voice, st);
    gfx.setTextColor(sel ? p.background : p.warning);
    gfx.drawText(206 - textWidth(gfx, name) / 2, 103, name);
  }
}

void DrumSequencerMainPage::drawMinimalStyle(IGfx& gfx) {
  bank_index_ = mini_acid_.currentDrumBankIndex();
  const Rect& bounds = getBoundaries();
  int x = bounds.x;
  int y = bounds.y;
  int w = bounds.w;
  int h = bounds.h;

  if (chaining_mode_) {
      gfx.setTextColor(COLOR_ACCENT);
      gfx.drawText(x + w - 40, y + 1, "CHAIN");
  }

  int body_y = y + 2;
  int body_h = h - 2;
  if (body_h <= 0) return;

  bool songMode = mini_acid_.songModeEnabled();
  bool bankFocus = !songMode && bankRowFocused();
  int bankCursor = activeBankCursor();

  int selectedPattern = mini_acid_.displayDrumPatternIndex();
  int patternCursor = activeDrumPatternCursor();
  bool patternFocus = !songMode && patternRowFocused();
  if (songMode && selectedPattern >= 0) patternCursor = selectedPattern;
  PatternSelectionBarComponent::State pattern_state;
  pattern_state.pattern_count = Bank<DrumPatternSet>::kPatterns;
  pattern_state.selected_index = selectedPattern;
  pattern_state.cursor_index = patternCursor;
  pattern_state.show_cursor = patternFocus;
  pattern_state.song_mode = songMode;
  pattern_bar_->setState(pattern_state);

  BankSelectionBarComponent::State bank_state;
  bank_state.bank_count = kBankCount;
  bank_state.selected_index = bank_index_;
  bank_state.cursor_index = bankCursor;
  bank_state.show_cursor = bankFocus;
  bank_state.song_mode = songMode;
  bank_bar_->setState(bank_state);

  // One selector row directly below the shell header: patterns 1..8 on the
  // left, BANK A/B right-aligned. The shell header owns y < CONTENT.y.
  const int row_y = std::max(body_y, Layout::CONTENT.y);
  const int bank_w = bank_bar_->barWidth(gfx);
  const int pattern_w = std::max(1, w - bank_w - 6);
  pattern_bar_->setBoundaries(Rect{x, row_y, pattern_w, 0});
  const int pattern_bar_h = pattern_bar_->barHeight(gfx);
  pattern_bar_->setBoundaries(Rect{x, row_y, pattern_w, pattern_bar_h});
  pattern_bar_->draw(gfx);
  bank_bar_->setBoundaries(Rect{x, row_y, w, 0});
  const int bank_bar_h = bank_bar_->barHeight(gfx);
  bank_bar_->setBoundaries(Rect{x, row_y, w, bank_bar_h});
  bank_bar_->draw(gfx);
  const int selector_h = std::max(pattern_bar_h, bank_bar_h) + 2;

  // Page Indicator
  char pageBuf[8];
  snprintf(pageBuf, sizeof(pageBuf), "P%d", mini_acid_.currentPageIndex() + 1);
  char genreBuf[20];
  std::snprintf(genreBuf, sizeof(genreBuf), "[%s]",
                drumGenreTag(mini_acid_.genreManager().generativeMode()));
  gfx.setTextColor(COLOR_WHITE);
  int genreX = x + w - 28 - gfx.textWidth(genreBuf);
  if (genreX < x + 2) genreX = x + 2;
  gfx.setTextColor(COLOR_LABEL);
  gfx.drawText(genreX, y + 2, genreBuf);
  gfx.setTextColor(COLOR_WHITE);
  gfx.drawText(x + w - 24, y + 2, pageBuf);

  int grid_y = row_y + selector_h;
  int grid_h = (y + h) - grid_y;
  if (grid_h <= 0) {
    if (grid_component_) {
      grid_component_->setBoundaries(Rect{0, 0, 0, 0});
    }
    return;
  }
  grid_component_->setBoundaries(Rect{x, grid_y, w, grid_h});
  grid_component_->draw(gfx);
  Container::draw(gfx); // This line was originally outside the if (grid_h <= 0) block, but inside the original draw.
                        // It should probably be called after grid_component_->draw(gfx) if grid_component_ is a child.
                        // For minimal style, it's fine here.
}

void DrumSequencerMainPage::drawRetroClassicStyle(IGfx& gfx) {
  const Rect& bounds = getBoundaries();
  const bool songMode = mini_acid_.songModeEnabled();
  UI::drawTrackSelector(gfx, *bank_bar_, *pattern_bar_, mini_acid_.currentDrumBankIndex(),
                        mini_acid_.displayDrumLocalPatternIndex(),
                        bankRowFocused() ? activeBankCursor() : -1,
                        patternRowFocused() ? activeDrumPatternCursor() : -1, songMode);

  const auto engine = mini_acid_.currentDrumEngineName();
  const int kitX = bounds.x + bounds.w - 4 - gfx.textWidth(engine.c_str());
  const int kitY = Layout::CONTENT.y + 5;
  gfx.setTextColor(UI::arrangementStyle().text);
  // The five-character KPR77 needs a tighter gap after KIT.
  gfx.drawText(std::max(bounds.x + 186, kitX - gfx.textWidth("KIT ")), kitY, "KIT");
  gfx.drawText(kitX, kitY, engine.c_str());

  constexpr int gridY = Layout::CONTENT.y + 18;
  constexpr int gridBottom = Layout::PERFORMANCE_HUD.y - 3;
  grid_component_->setBoundaries(Rect{bounds.x, gridY, bounds.w, gridBottom - gridY});
  if (has_selection_) {
    using namespace DrumGridGeometry;
    int lane, lastLane, step, lastStep;
    getSelectionBounds(lane, lastLane, step, lastStep);
    const auto& area = g_drum_area_clipboard;
    const bool atSource = lane == area.firstLane && step == area.firstStep &&
        area.page == mini_acid_.currentPageIndex() && area.bank == mini_acid_.currentDrumBankIndex() &&
        area.pattern == mini_acid_.currentDrumPatternIndex();
    const auto phase = !selection_locked_ ? UI::AreaFrame::Select :
                       atSource ? UI::AreaFrame::Copy : UI::AreaFrame::Paste;
    constexpr int header = DrumGridView::kStepHeaderHeight;
    const int h = laneHeight(gridY, gridBottom - gridY, header, GroovePuterUi::kDrumLaneCount);
    const int x = bounds.x + kEditorLabelWidth;
    // Draw first so the playhead owns its entire column even at the left edge.
    UI::drawAreaFrame(gfx, x + editorColumnX(step) - 1, gridY + header + lane * h - 1,
                      x + editorColumnX(lastStep) + kEditorStepWidth - 1,
                      gridY + header + (lastLane + 1) * h - 1, phase, UI::arrangementStyle().cursor);
    char address[16];
    std::snprintf(address, sizeof(address), "%s S%02d",
                  drumVoiceKeyLabel(engine, GroovePuterUi::drumLaneVoice(lane)) + 1, step + 1);
    UI::publishAreaInfo(phase, (lastLane - lane + 1) * (lastStep - step + 1), address);
  }
  grid_component_->draw(gfx);
}

void DrumSequencerMainPage::drawAmberStyle(IGfx& gfx) {
    const Rect& bounds = getBoundaries();
    int x = bounds.x;
    int y = bounds.y;
    int w = bounds.w;
    int h = bounds.h;

    char modeBuf[32];
    std::snprintf(modeBuf, sizeof(modeBuf), "%s [%s]",
                  mini_acid_.currentDrumEngineName().c_str(),
                  drumGenreTag(mini_acid_.genreManager().generativeMode()));
    char titleBuf[16];
    std::snprintf(titleBuf, sizeof(titleBuf), "DRUMS P%d", mini_acid_.currentPageIndex() + 1);
    amber::drawHeaderBar(gfx, x, y, w, 12, titleBuf, modeBuf, mini_acid_.isPlaying(), (int)mini_acid_.bpm(), mini_acid_.currentSongPosition());

    bool songMode = mini_acid_.songModeEnabled();
    int selectedPattern = mini_acid_.displayDrumLocalPatternIndex();

    amber::SelectionBarConfig pCfg;
    // PTRN and BK share one row directly below the shell header.
    pCfg.x = x + 4; pCfg.y = y + 16; pCfg.w = w - 8 - 52 - 2; pCfg.h = 10;
    pCfg.label = "PTRN";
    pCfg.count = Bank<DrumPatternSet>::kPatterns;
    pCfg.selected = selectedPattern;
    pCfg.cursor = activeDrumPatternCursor();
    pCfg.showCursor = !songMode && patternRowFocused();
    amber::drawSelectionBar(gfx, pCfg);

    amber::SelectionBarConfig bCfg;
    bCfg.x = x + w - 52; bCfg.y = y + 16; bCfg.w = 48; bCfg.h = 10;
    bCfg.label = "BK";
    bCfg.count = kBankCount;
    bCfg.selected = mini_acid_.currentDrumBankIndex();
    bCfg.cursor = activeBankCursor();
    bCfg.showCursor = !songMode && bankRowFocused();
    bCfg.alphaLabels = true;
    amber::drawSelectionBar(gfx, bCfg);

    // The shared PTRN/BK row ends at y+26. The grid component itself stops
    // above the shell-owned performance HUD/footer band.
    int grid_y = y + 28;
    int grid_h = h - 28;
    grid_component_->setBoundaries(Rect{x, grid_y, w, grid_h});
    grid_component_->draw(gfx);

    UI::drawStandardFooter(gfx, "OPT:RHYTHMS Q-I:PAT B:BANK", "DRUM Alt[]:PG");
}
#include "../retro_widgets.h"
#include "../amber_widgets.h"
#include "../retro_ui_theme.h"
#include "../amber_ui_theme.h"



GlobalDrumFeelPage::GlobalDrumFeelPage(MiniAcid& mini_acid)
  : mini_acid_(mini_acid) {
  character_control_ = std::make_shared<LabelOptionComponent>(
      "Character", COLOR_LABEL, COLOR_WHITE);
  drum_engine_options_ = mini_acid_.getAvailableDrumEngines();
  if (drum_engine_options_.empty()) {
    drum_engine_options_ = {"808", "909", "606"};
  }
  character_control_->setOptions(drum_engine_options_);
  addChild(character_control_);
}

bool GlobalDrumFeelPage::handleEvent(UIEvent& ui_event) {
  if (ui_event.event_type == GROOVEPUTER_KEY_DOWN) {
    const int nav = UIInput::navCode(ui_event);
    if (nav == GROOVEPUTER_UP) {
      hold_accelerator_.reset();
      if (selected_row_ > 0) selected_row_--;
      return true;
    }
    if (nav == GROOVEPUTER_DOWN) {
      hold_accelerator_.reset();
      if (selected_row_ < kTotalRows - 1) selected_row_++;
      return true;
    }
    if (selected_row_ >= kFirstGrooveRow &&
        (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT)) {
      const int direction = nav == GROOVEPUTER_RIGHT ? 1 : -1;
      adjustGroove(selected_row_,
                   direction * hold_accelerator_.multiplier(direction));
      return true;
    }
    if (selected_row_ > 0 && (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT)) {
      hold_accelerator_.reset();
      adjustDrumFx(selected_row_ - 1, nav == GROOVEPUTER_LEFT ? -kDrumStep : kDrumStep);
      return true;
    }
    if (selected_row_ >= kFirstGrooveRow &&
        (ui_event.key == '\n' || ui_event.key == '\r')) {  // Enter sets AUTO
      hold_accelerator_.reset();
      clearGroove(selected_row_);
      return true;
    }
  }

  if (selected_row_ != 0) return false;
  int before = character_control_ ? character_control_->optionIndex() : -1;
  bool handled = Container::handleEvent(ui_event);
  int after = character_control_ ? character_control_->optionIndex() : -1;
  if (before != after) {
    applyDrumEngineSelection();
  }
  return handled;
}

void GlobalDrumFeelPage::draw(IGfx& gfx) {
  const Rect& bounds = getBoundaries();
  if (bounds.w <= 0 || bounds.h <= 0) return;
  UI::publishPanel(UI::Panel::DrumSound);
  syncDrumEngineSelection();
  const auto p = UI::arrangementStyle();
  constexpr int left = Layout::CONTENT_PAD_X + 1;
  constexpr int right = Layout::CONTENT.w - Layout::CONTENT_PAD_X - 1;
  constexpr int valueX = 98;
  constexpr int top = Layout::CONTENT.y + 3;
  gfx.fillRect(Layout::CONTENT.x, Layout::CONTENT.y, Layout::CONTENT.w, Layout::CONTENT.h,
               p.background);

  const auto field = [&](int row, int x, int y, const char* label, int vx, const char* value) {
    const bool selected = selected_row_ == row;
    gfx.setTextColor(selected ? p.text : p.secondary);
    gfx.drawText(x, y, label);
    if (selected) gfx.fillRect(vx - 3, y - 2, gfx.textWidth(value) + 5, 11, p.cursor);
    gfx.setTextColor(selected ? p.background : p.text);
    gfx.drawText(vx, y, value);
  };
  if (character_control_) {
    character_control_->setBoundaries(Rect{left, top, right - left, gfx.fontHeight()});
    const int kit = character_control_->optionIndex();
    field(0, left, top, "KIT", valueX, drum_engine_options_[kit].c_str());
  }
  gfx.setTextColor(p.secondary);
  gfx.drawText(right + 1 - gfx.textWidth("ALL PATTERNS"), top, "ALL PATTERNS");
  gfx.drawLine(left - 1, top + 10, right, top + 10, p.rule);

  const auto& manager = mini_acid_.sceneManager();
  const DrumFX& fx = manager.currentScene().drumFX;
  const auto percent = [](float level) {
    return static_cast<int>(level * 100.0f + (level < 0.0f ? -0.5f : 0.5f));
  };
  const auto effect = [&](int row, const char* label, float level, float low, float high) {
    const int y = top + 14 + (row - 1) * 11;
    const float clamped = std::clamp(level, low, high);
    char value[12];
    std::snprintf(value, sizeof(value), low < 0 ? "%+d%%" : "%d%%", percent(clamped));
    field(row, left, y, label, valueX, value);

    // Attack and sustain extend in both directions from the neutral mark.
    constexpr int start = 145;
    const int zero = low < 0 ? (start + right) / 2 : start;
    const int thumb = start + static_cast<int>((clamped - low) * (right - start) / (high - low) + 0.5f);
    gfx.drawLine(start, y + 3, right, y + 3, p.rule);
    if (low < 0) gfx.drawLine(zero, y + 1, zero, y + 5, p.secondary);
    gfx.drawLine(zero, y + 3, thumb, y + 3, p.ink);
    gfx.drawLine(thumb, y, thumb, y + 6, p.ink);
  };
  effect(1, "COMPRESSION", fx.compression, 0.0f, 1.0f);
  effect(2, "ATTACK", fx.transientAttack, -1.0f, 1.0f);
  effect(3, "SUSTAIN", fx.transientSustain, -1.0f, 1.0f);
  effect(4, "REVERB MIX", fx.reverbMix, 0.0f, 1.0f);
  effect(5, "REVERB DECAY", fx.reverbDecay, 0.05f, 0.95f);

  // Groove overrides live on the edited pattern, independently of the kit.
  constexpr int grooveY = Layout::CONTENT.y + 80;
  gfx.drawLine(left - 1, grooveY - 7, right, grooveY - 7, p.divider);
  char address[8];
  formatPatternAddressParts(address, sizeof(address), manager.currentPageIndex(),
                            manager.getCurrentBankIndex(0), manager.getCurrentDrumPatternIndex());
  gfx.setTextColor(p.secondary);
  gfx.drawText(left, grooveY, "GROOVE");
  gfx.setTextColor(p.ink);
  gfx.drawText(left + 42, grooveY, address);
  const auto grooveField = [&](int row, int x, const char* label, float level) {
    char value[12] = "AUTO";
    if (level >= 0.0f)
      std::snprintf(value, sizeof(value), "%d%%", percent(std::clamp(level, 0.0f, 1.0f)));
    field(row, x, grooveY, label, x + 36, value);
  };
  const PatternGroove& groove = manager.getCurrentDrumPattern().groove;
  grooveField(kFirstGrooveRow, 95, "SWING", groove.swing);
  grooveField(kFirstGrooveRow + 1, 172, "HUMAN", groove.humanize);

#if GROOVEPUTER_ENABLE_SAMPLER
  constexpr const char* next = "TAB SAMPLES";
#else
  constexpr const char* next = "TAB GRID";
#endif
  UI::publishShellInfo(selected_row_ >= kFirstGrooveRow ? "ENT AUTO  L/R SET" :
                       selected_row_ == 0 ? "L/R CHANGE KIT" : "L/R ADJUST  5% STEPS", next);
  UI::drawStandardFooter(gfx, "U/D FIELD  L/R VALUE", "ENT AUTO ON GROOVE");
}

void GlobalDrumFeelPage::adjustDrumFx(int row, float delta) {
  auto& dfx = mini_acid_.sceneManager().currentScene().drumFX;
  bool changed = false;
  if (row == 0) {
    const float before = dfx.compression;
    dfx.compression = std::clamp(dfx.compression + delta, 0.0f, 1.0f);
    changed = dfx.compression != before;
    mini_acid_.updateDrumCompression(dfx.compression);
  } else if (row == 1) {
    const float before = dfx.transientAttack;
    dfx.transientAttack = std::clamp(dfx.transientAttack + delta, -1.0f, 1.0f);
    changed = dfx.transientAttack != before;
    mini_acid_.updateDrumTransientAttack(dfx.transientAttack);
  } else if (row == 2) {
    const float before = dfx.transientSustain;
    dfx.transientSustain = std::clamp(dfx.transientSustain + delta, -1.0f, 1.0f);
    changed = dfx.transientSustain != before;
    mini_acid_.updateDrumTransientSustain(dfx.transientSustain);
  } else if (row == 3) {
    const float before = dfx.reverbMix;
    dfx.reverbMix = std::clamp(dfx.reverbMix + delta, 0.0f, 1.0f);
    changed = dfx.reverbMix != before;
    mini_acid_.updateDrumReverbMix(dfx.reverbMix);
  } else if (row == 4) {
    const float before = dfx.reverbDecay;
    dfx.reverbDecay = std::clamp(dfx.reverbDecay + delta, 0.05f, 0.95f);
    changed = dfx.reverbDecay != before;
    mini_acid_.updateDrumReverbDecay(dfx.reverbDecay);
  }
  if (changed) GroovePuterState::markSceneMutated();
}

void GlobalDrumFeelPage::adjustGroove(int row, int direction) {
  // direction already carries the hold multiplier (see handleEvent).
  PatternGroove& groove = mini_acid_.sceneManager().editCurrentDrumPattern().groove;
  bool changed = false;
  if (row == kFirstGrooveRow) {
    const float before = groove.swing;
    if (groove.swing < 0.0f) {
      if (direction > 0) groove.swing = 0.0f;
    } else {
      const float next = groove.swing + kSwingStep * static_cast<float>(direction);
      if (next < 0.0f) groove.swing = -1.0f;
      else groove.swing = std::clamp(next, 0.0f, kSwingMax);
    }
    changed = groove.swing != before;
  } else if (row == kFirstGrooveRow + 1) {
    const float before = groove.humanize;
    if (groove.humanize < 0.0f) {
      if (direction > 0) groove.humanize = 0.0f;
    } else {
      const float next = groove.humanize + kHumanizeStep * static_cast<float>(direction);
      if (next < 0.0f) groove.humanize = -1.0f;
      else groove.humanize = std::clamp(next, 0.0f, 1.0f);
    }
    changed = groove.humanize != before;
  }
  if (changed) GroovePuterState::markSceneMutated();
}

void GlobalDrumFeelPage::clearGroove(int row) {
  PatternGroove& groove = mini_acid_.sceneManager().editCurrentDrumPattern().groove;
  float& value = row == kFirstGrooveRow ? groove.swing : groove.humanize;
  if (value != -1.0f) {
    value = -1.0f;
    GroovePuterState::markSceneMutated();
  }
}

void GlobalDrumFeelPage::applyDrumEngineSelection() {
  if (!character_control_) return;
  int index = character_control_->optionIndex();
  if (index < 0 || index >= static_cast<int>(drum_engine_options_.size())) return;
  const std::string before = mini_acid_.currentDrumEngineName();
  mini_acid_.setDrumEngine(drum_engine_options_[index]);
  if (mini_acid_.currentDrumEngineName() != before) {
    GroovePuterState::markSceneMutated();
  }
}

void GlobalDrumFeelPage::syncDrumEngineSelection() {
  if (!character_control_) return;
  std::string current = mini_acid_.currentDrumEngineName();
  if (current.empty()) return;
  int target = -1;
  for (int i = 0; i < static_cast<int>(drum_engine_options_.size()); ++i) {
    if (drum_engine_options_[i] == current) {
      target = i;
      break;
    }
  }
  if (target < 0) return;
  if (character_control_->optionIndex() == target) return;
  character_control_->setOptionIndex(target);
}



DrumSequencerPage::DrumSequencerPage(IGfx& gfx, MiniAcid& mini_acid, AudioGuard audio_guard) {
  (void)gfx;
  addPage(std::make_shared<DrumSequencerMainPage>(mini_acid, audio_guard));
  addPage(std::make_shared<GlobalDrumFeelPage>(mini_acid));
}

bool DrumSequencerPage::handleEvent(UIEvent& ui_event) {
  if (ui_event.event_type == GROOVEPUTER_KEY_DOWN && UIInput::isTab(ui_event)) {
    static uint32_t last_tab_ms = 0;
    uint32_t now = millis();
    if (last_tab_ms != 0 && (now - last_tab_ms) < 250u) return true;
    last_tab_ms = now;
    return stepActivePage(1);
  }
  return MultiPage::handleEvent(ui_event);
}

const std::string & DrumSequencerPage::getTitle() const {
  static std::string title = "DRUM SEQUENCER";
  return title;
}

std::unique_ptr<MultiPageHelpDialog> DrumSequencerPage::getHelpDialog() {
  return std::make_unique<MultiPageHelpDialog>(*this);
}

int DrumSequencerPage::getHelpFrameCount() const {
  return 3;
}

void DrumSequencerPage::drawHelpFrame(IGfx& gfx, int frameIndex, Rect bounds) const {
  if (bounds.w <= 0 || bounds.h <= 0) return;
  switch (frameIndex) {
    case 0:
      drawHelpPageDrumPatternEdit(gfx, bounds.x, bounds.y, bounds.w, bounds.h);
      break;
    case 1:
      drawHelpPageMIDI(gfx, bounds.x, bounds.y, bounds.w, bounds.h);
      break;
    case 2:
      drawHelpPageTransport(gfx, bounds.x, bounds.y, bounds.w, bounds.h);
      break;
    default:
      break;
  }
}
void DrumSequencerPage::setContext(int context) {
    // Jump to the first page (Main Sequencer)
    setActivePageIndex(0);
    // Pass it down (we know index 0 is Main Page)
    auto mainPage = std::static_pointer_cast<DrumSequencerMainPage>(getPagePtr(0)); 
    if (mainPage) mainPage->setContext(context);
}
