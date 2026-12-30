#include "drum_sequencer_grid.h"
#include "drum_grid_view.h"
#include "drum_grid_geometry.h"
#include "step_timing_mark.h"
#include "../project_mute_keys.h"
#include "../drum_lanes.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace {
constexpr int kLaneLabelWidth = DrumGridView::kDefaultLaneLabelWidth;
constexpr int kStepHeaderHeight = DrumGridView::kStepHeaderHeight;

uint8_t effectiveVelocity(const DrumStep& step) {
  if (!step.hit) return 0;
  if (step.velocity > 0) return step.velocity;
  return step.accent ? 110 : 92;
}

bool hasStepSettingsDot(const DrumStep& step) {
  namespace Marks = GroovePuterUndo::StepSettingMarks;
  return Marks::drumFieldCustom(step, 0) || Marks::drumFieldCustom(step, 2) ||
         Marks::drumFieldCustom(step, 3);
}

const char* drumVoiceLabel(const std::string&, int voice) {
  if (voice < 0 || voice >= NUM_DRUM_VOICES) return "----";

  // The public callback and label API still use physical voices. Both
  // percussion layers share the PR1 row and its project mute key.
  struct Labels {
    char text[NUM_DRUM_VOICES][5]{};
    constexpr Labels() {
      const char* names[] = {"KIK", "SNR", "HH1", "HH2", "PR1", "PR2",
                             "PR1", "CLP"};
      for (int v = 0; v < NUM_DRUM_VOICES; ++v) {
        text[v][0] = GroovePuterUi::projectMuteKey(v + 2);
        for (int i = 0; i < 3; ++i) text[v][i + 1] = names[v][i];
      }
    }
  };
  static constexpr Labels labels{};
  return labels.text[voice];
}

void drawLocalGridWithView(IGfx& gfx,
                           MiniAcid& miniAcid,
                           const DrumSequencerGridComponent::Callbacks& callbacks,
                           const DrumGridView::LayoutMetrics& metrics,
                           const Rect& bounds,
                           GrooveboxStyle style,
                           int highlightCol,
                           bool editor = false) {
  const DrumPatternSet& patternSet = miniAcid.sceneManager().getCurrentDrumPattern();
  const std::string engine = miniAcid.currentDrumEngineName();
  using namespace GroovePuterUi;
  const char* labels[kDrumLaneCount]{};
  for (int row = 0; row < kDrumLaneCount; ++row) {
    labels[row] = drumVoiceLabel(engine, drumLaneVoice(row));
  }
  DrumGridView::ViewConfig cfg{};
  cfg.style = style;
  cfg.boundsX = bounds.x;
  cfg.boundsY = bounds.y;
  cfg.boundsW = bounds.w;
  cfg.boundsH = bounds.h;
  cfg.labelWidth = kLaneLabelWidth;
  cfg.rowCount = kDrumLaneCount;
  cfg.firstStepNumber = 1;
  cfg.cursorCol = callbacks.cursorStep ? callbacks.cursorStep() : 0;
  const int cursorVoice = callbacks.cursorVoice ? callbacks.cursorVoice() : 0;
  cfg.cursorRow = drumVoiceLane(cursorVoice);
  cfg.gridFocused = callbacks.gridFocused ? callbacks.gridFocused() : false;
  cfg.playheadCol = highlightCol;
  cfg.labels = labels;

  const auto cellAt = [&](int col, int row) {
    const bool layered = row == kPerc1Lane && drumLayered(patternSet, col);
    const int voice = layered && cfg.cursorCol == col && cfg.cursorRow == row
                          ? cursorVoice : drumCellVoice(patternSet, row, col);
    const DrumStep& stepData = patternSet.voices[voice].steps[col];
    DrumGridView::CellState c{};
    c.hit = stepData.hit != 0;
    c.accent = stepData.accent;
    c.velocity = effectiveVelocity(stepData);
    c.timing = stepData.timing;
    c.settingsDot = c.hit && hasStepSettingsDot(stepData);
    c.selected = callbacks.isSelected ? callbacks.isSelected(col, voice) : false;
    c.alternateTone = voice == 6 || (voice == 5 && stepData.isCymbal());
    c.stackedTone = layered;
    return c;
  };
  if (editor) DrumGridView::drawEditor(gfx, cfg, metrics, cellAt);
  else DrumGridView::draw(gfx, cfg, metrics, cellAt);
}
}  // namespace

DrumSequencerGridComponent::DrumSequencerGridComponent(MiniAcid& mini_acid, Callbacks callbacks)
    : mini_acid_(mini_acid), callbacks_(std::move(callbacks)) {}

bool DrumSequencerGridComponent::handleEvent(UIEvent& ui_event) {
  if (ui_event.event_type != GROOVEPUTER_MOUSE_DOWN) return false;
  if (ui_event.button != MOUSE_BUTTON_LEFT) return false;
  if (!contains(ui_event.x, ui_event.y)) return false;

  GridLayout layout{};
  if (!computeLayout(layout)) return false;
  if (ui_event.x < layout.grid_x || ui_event.x >= layout.grid_right) return false;
  const int relX = ui_event.x - layout.grid_x;
  const int step = view_ == View::Editor ? DrumGridGeometry::editorStepAt(relX)
                                         : relX / layout.cell_w;
  if (step < 0 || step >= SEQ_STEPS) {
    return false;
  }

  if (ui_event.y < layout.grid_y || ui_event.y >= layout.grid_bottom) return false;
  const int lane = (ui_event.y - layout.grid_y) / layout.stripe_h;
  if (lane < 0 || lane >= GroovePuterUi::kDrumLaneCount) return false;
  const auto& pattern = mini_acid_.sceneManager().getCurrentDrumPattern();
  int voice = GroovePuterUi::drumCellVoice(pattern, lane, step);
  if (lane == GroovePuterUi::kPerc1Lane && GroovePuterUi::drumLayered(pattern, step) &&
      callbacks_.cursorVoice && callbacks_.cursorVoice() == 6 &&
      callbacks_.cursorStep && callbacks_.cursorStep() == step) voice = 6;
  if (callbacks_.onToggle) callbacks_.onToggle(step, voice);
  return true;
}

void DrumSequencerGridComponent::draw(IGfx& gfx) {
  GridLayout layout{};
  if (!computeLayout(layout)) return;

  switch (view_) {
    case View::Amber:
      drawAmberStyle(gfx, layout);
      break;
    case View::Uniform:
    case View::Editor:
      drawRetroClassicStyle(gfx, layout);
      break;
  }
}

void DrumSequencerGridComponent::drawMinimalStyle(IGfx& gfx, const GridLayout& layout) {
  const int highlight = callbacks_.currentStep ? callbacks_.currentStep() : 0;
  const DrumGridView::LayoutMetrics m{layout.grid_x - layout.bounds_x,
                                     layout.cell_w,
                                     layout.grid_x,
                                     layout.grid_y,
                                     layout.stripe_h,
                                     layout.grid_w,
                                     layout.grid_h,
                                     layout.grid_right,
                                     layout.grid_bottom};
  drawLocalGridWithView(gfx, mini_acid_, callbacks_, m,
                        {layout.bounds_x, layout.bounds_y, layout.bounds_w, layout.bounds_h},
                        GrooveboxStyle::MINIMAL, highlight);
}

void DrumSequencerGridComponent::drawRetroClassicStyle(IGfx& gfx, const GridLayout& layout) {
  const bool transportRunning = mini_acid_.isPlaying();
  const int highlight = (callbacks_.currentStep && transportRunning) ? callbacks_.currentStep() : -1;
  const DrumGridView::LayoutMetrics m{layout.grid_x - layout.bounds_x,
                                     layout.cell_w,
                                     layout.grid_x,
                                     layout.grid_y,
                                     layout.stripe_h,
                                     layout.grid_w,
                                     layout.grid_h,
                                     layout.grid_right,
                                     layout.grid_bottom};
  drawLocalGridWithView(gfx, mini_acid_, callbacks_, m,
                        {layout.bounds_x, layout.bounds_y, layout.bounds_w, layout.bounds_h},
                        GrooveboxStyle::RETRO_CLASSIC, highlight, view_ == View::Editor);
}

void DrumSequencerGridComponent::drawAmberStyle(IGfx& gfx, const GridLayout& layout) {
  const int highlight = callbacks_.currentStep ? callbacks_.currentStep() : 0;
  const DrumGridView::LayoutMetrics m{layout.grid_x - layout.bounds_x,
                                     layout.cell_w,
                                     layout.grid_x,
                                     layout.grid_y,
                                     layout.stripe_h,
                                     layout.grid_w,
                                     layout.grid_h,
                                     layout.grid_right,
                                     layout.grid_bottom};
  drawLocalGridWithView(gfx, mini_acid_, callbacks_, m,
                        {layout.bounds_x, layout.bounds_y, layout.bounds_w, layout.bounds_h},
                        GrooveboxStyle::AMBER, highlight);
}

bool DrumSequencerGridComponent::computeLayout(GridLayout& layout) const {
  const Rect& bounds = getBoundaries();
  if (bounds.w <= 0 || bounds.h <= 0) return false;

  layout.bounds_x = bounds.x;
  layout.bounds_y = bounds.y;
  layout.bounds_w = bounds.w;
  layout.bounds_h = bounds.h;

  const int labelWidth = std::min(kLaneLabelWidth,
                                  std::max(0, bounds.w - SEQ_STEPS));
  const int availableW = std::max(1, bounds.w - labelWidth);
  layout.cell_w = availableW / SEQ_STEPS;
  if (layout.cell_w < 1) layout.cell_w = 1;

  // Accent is a property of an individual hit, rendered inside its cell.
  // The height below the step header belongs to the seven drum lanes, but
  // never to the shell-owned performance HUD/footer band.
  layout.grid_x = bounds.x + labelWidth;
  layout.stripe_h = DrumGridGeometry::laneHeight(
      bounds.y, bounds.h, kStepHeaderHeight, GroovePuterUi::kDrumLaneCount);

  layout.grid_y = bounds.y + kStepHeaderHeight;

  layout.grid_w = layout.cell_w * SEQ_STEPS;
  if (view_ == View::Editor) {
    using namespace DrumGridGeometry;
    if (bounds.w < kEditorLabelWidth + kEditorWidth || layout.stripe_h < 8) return false;
    layout.grid_x = bounds.x + kEditorLabelWidth;
    layout.cell_w = kEditorStepWidth;
    layout.grid_w = kEditorWidth;
  }
  layout.grid_h = layout.stripe_h * GroovePuterUi::kDrumLaneCount;

  layout.grid_right = layout.grid_x + layout.grid_w;
  layout.grid_bottom = layout.grid_y + layout.grid_h;


  return true;
}

const char* drumVoiceKeyLabel(const std::string& engine, int voice) {
  return drumVoiceLabel(engine, voice);
}
