#include "../components/dial_math.h"
#include "src/state/scene_revision.h"
#include "src/state/undo_receipts.h"
#include "src/state/undo_owner.h"
#if defined(ARDUINO)
#include <Arduino.h>
#else
#include "../../../platform_sdl/arduino_compat.h"
#endif
#include "tb303_params_page.h"
#include "src/dsp/sound_quality_presets.h"
#include "src/dsp/dual_osc_presets.h"
#include "../arrangement_style.h"
#include "../ui_common.h"
#include "../ui_theme.h"
#include "../phrase_source_toggle.h"
#include "../ui_utils.h"
#include "../../debug_log.h"
#include "../key_normalize.h"
#include "../live_control_editor_keys.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "../help_dialog_frames.h"
#include "../layout_manager.h"
#include "../screen_geometry.h"
#include "../ui_colors.h"
#include "../ui_input.h"

namespace {
constexpr int kMainKnobCenterY = 55;
constexpr int kMainKnobRadius = 18;
constexpr int kMainKnobOuterRadius = 25;
constexpr int kMainKeyHintY = kMainKnobCenterY + 14;
constexpr int kMainSummaryY = 5;
constexpr int kMainSummaryH = 8;
constexpr int kMoreRowY = 20;
constexpr int kMoreRowHeight = 9;
constexpr int kMoreRowGap = 1;
constexpr int kMoreRowCount = 7;

static_assert(Layout::CONTENT.y + kMainSummaryY + kMainSummaryH <=
                  Layout::PERFORMANCE_HUD.y,
              "synth summary must stay above the performance HUD");
static_assert(Layout::CONTENT.y + kMainKnobCenterY + 23 + 11 <=
                  Layout::PERFORMANCE_HUD.y,
              "synth knob labels must stay above the performance HUD");
static_assert(Layout::CONTENT.y + kMoreRowY +
                      (kMoreRowCount - 1) * (kMoreRowHeight + kMoreRowGap) +
                      kMoreRowHeight <=
                  Layout::PERFORMANCE_HUD.y,
              "synth MORE rows must stay above the performance HUD");

inline constexpr int kKnobStepCoarse = 5;
inline constexpr int kKnobStepFine = 1;

inline std::string upperCopy(const std::string& s) {
  std::string out = s;
  for (char& c : out) {
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  }
  return out;
}

inline bool isDisabledSynthEngine(const std::string& value) {
  const std::string upper = upperCopy(value);
  return upper == "OPL2" || upper == "YM3812";
}

inline void removeDisabledSynthEngines(std::vector<std::string>& options) {
  options.erase(std::remove_if(options.begin(), options.end(), isDisabledSynthEngine),
                options.end());
}

inline int findEngineIndex(const std::vector<std::string>& options,
                           const std::string& current) {
  if (options.empty()) return -1;
  const std::string target = upperCopy(current);
  for (int i = 0; i < static_cast<int>(options.size()); ++i) {
    if (upperCopy(options[i]) == target) return i;
  }
  return -1;
}

inline void appendEngineIfMissing(std::vector<std::string>& options,
                                  const char* engine) {
  if (!engine || findEngineIndex(options, engine) >= 0) return;
  options.emplace_back(engine);
}

std::vector<std::string> availableSynthEngines(MiniAcid& engine) {
  std::vector<std::string> options = engine.getAvailableSynthEngines();
  removeDisabledSynthEngines(options);
  if (options.empty()) options = {"TB303", "SID", "AY", "SH101", "SN76489"};
  appendEngineIfMissing(options, "SH101");
  appendEngineIfMissing(options, "SN76489");
  return options;
}

void formatParameterValue(const Parameter& parameter,
                          char* destination,
                          size_t capacity) {
  if (!destination || capacity == 0) return;
  if (parameter.hasOptions()) {
    const char* option = parameter.optionLabel();
    std::snprintf(destination, capacity, "%s", option ? option : "-");
    return;
  }

  const char* unit = parameter.unit();
  if (unit && unit[0]) {
    if (std::fabs(parameter.step()) >= 1.0f) {
      std::snprintf(destination, capacity, "%.0f%s", parameter.value(), unit);
    } else {
      std::snprintf(destination, capacity, "%.2f%s", parameter.value(), unit);
    }
    return;
  }

  if (std::fabs(parameter.step()) >= 1.0f) {
    std::snprintf(destination, capacity, "%.0f", parameter.value());
  } else {
    std::snprintf(destination, capacity, "%.2f", parameter.value());
  }
}

const char* modeLabel(GrooveboxMode mode) {
  switch (mode) {
    case GrooveboxMode::Acid: return "ACID";
    case GrooveboxMode::Breaks: return "BRK";
    case GrooveboxMode::Dub: return "DUB";
    case GrooveboxMode::Electro: return "ELC";
    default: return "MIN";
  }
}

void upperCase(char* text) {
  for (; *text; ++text) {
    *text = static_cast<char>(std::toupper(static_cast<unsigned char>(*text)));
  }
}

using UI::dialSine;

void drawDial(IGfx& gfx, int cx, int cy, const Parameter& parameter, bool focused) {
  const auto p = UI::arrangementStyle();
  const bool cyber = UI::currentStyle == VisualStyle::RETRO_CLASSIC;
  const IGfxColor ink = focused ? p.cursor : p.ink;
  const float level = std::clamp(parameter.normalized(), 0.0f, 1.0f) * 96.0f;

  char value[24];
  formatParameterValue(parameter, value, sizeof(value));
  if (parameter.hasOptions()) upperCase(value);
  gfx.setTextColor(focused ? p.cursor : p.text);
  gfx.drawText(cx - gfx.textWidth(value) / 2, cy - 36, value);

  // The arc runs clockwise from 135 to 405 degrees. Every fourth segment
  // carries a tick, every fourth tick is a long one.
  constexpr int start = 48;
  auto x = [cx](int t, int r) { return cx + ((dialSine(start + t + 32) * r + 8192) >> 14); };
  auto y = [cy](int t, int r) { return cy + ((dialSine(start + t) * r + 8192) >> 14); };
  for (int t = 0; t <= 96; t += 4) {
    const bool major = t % 16 == 0;
    const int outer = major ? kMainKnobOuterRadius : 23;
    gfx.drawLine(x(t, 21), y(t, 21), x(t, outer), y(t, outer),
                 t <= level ? ink : (major ? p.secondary : p.rule));
  }
  auto segment = [&](int t, int radius, IGfxColor color) {
    gfx.drawLine(x(t - 1, radius), y(t - 1, radius), x(t, radius), y(t, radius), color);
  };
  for (int t = 1; t <= 96; ++t) {
    if (!cyber || t % 4 != 0) {
      segment(t, kMainKnobRadius + 1, t <= level ? ink : (focused ? p.secondary : p.rule));
    }
    if (t <= level) segment(t, kMainKnobRadius, ink);
  }

  // Interpolate between the two nearest marks for fine parameter changes.
  const int step = static_cast<int>(level);
  auto needle = [&](int phase) {
    const int a = dialSine(phase + step);
    const int b = dialSine(phase + step + 1);
    return static_cast<int>(roundf((a + (b - a) * (level - step)) * (15.0f / 16384)));
  };
  gfx.drawLine(cx, cy, cx + needle(start + 32), cy + needle(start), ink);
  gfx.fillRect(cx - 1, cy - 1, 3, 3, ink);

  char label[10];
  std::snprintf(label, sizeof(label), "%s", parameter.label() ? parameter.label() : "");
  upperCase(label);
  const int width = gfx.textWidth(label);
  if (focused) gfx.fillRect(cx - width / 2 - 3, cy + 23, width + 6, 11, p.cursor);
  gfx.setTextColor(focused ? p.background : p.text);
  gfx.drawText(cx - width / 2, cy + 25, label);
}
} // namespace

class TB303ParamsPage::KnobComponent : public FocusableComponent {
 public:
  KnobComponent(TB303ParamsPage& page, int knob_index)
      : page_(page), knob_index_(knob_index) {}

  void setValue(int direction) {
    auto& engine = page_.mini_acid_;
    if (page_.isDx()) {
      const auto* knob = engine.dxKnob(knob_index_);
      if (!knob) return;
      const float before = knob->value();
      page_.audio_guard_([&] { engine.adjustDxKnob(knob_index_, direction); });
      if (knob->value() == before) return;
    } else {
      engine.adjustSynthParameter(page_.voice_index_, knob_index_, direction);
    }
    GroovePuterState::markSceneMutated();
  }

  bool handleEvent(UIEvent& ui_event) override {
    if (ui_event.event_type == GROOVEPUTER_MOUSE_DOWN) {
      if (ui_event.button != MOUSE_BUTTON_LEFT) return false;
      if (!contains(ui_event.x, ui_event.y)) return false;
      dragging_ = true;
      last_drag_y_ = ui_event.y;
      drag_accum_ = 0;
      return true;
    }

    if (ui_event.event_type == GROOVEPUTER_MOUSE_UP) {
      if (!dragging_) return false;
      dragging_ = false;
      drag_accum_ = 0;
      return true;
    }

    if (ui_event.event_type == GROOVEPUTER_MOUSE_DRAG) {
      if (!dragging_) return false;
      int delta = ui_event.dy;
      if (delta == 0) delta = ui_event.y - last_drag_y_;
      last_drag_y_ = ui_event.y;
      drag_accum_ += delta;
      constexpr int kPixelsPerStep = 4;
      while (drag_accum_ <= -kPixelsPerStep) {
        setValue(1);
        drag_accum_ += kPixelsPerStep;
      }
      while (drag_accum_ >= kPixelsPerStep) {
        setValue(-1);
        drag_accum_ -= kPixelsPerStep;
      }
      return true;
    }

    if (ui_event.event_type == GROOVEPUTER_MOUSE_SCROLL) {
      if (!contains(ui_event.x, ui_event.y)) return false;
      if (ui_event.wheel_dy > 0) {
        setValue(1);
        return true;
      }
      if (ui_event.wheel_dy < 0) {
        setValue(-1);
        return true;
      }
    }

    return false;
  }

  void draw(IGfx& gfx) override {
    const Rect& bounds = getBoundaries();
    if (bounds.w <= 0 || bounds.h <= 0) return;

    const int cx = bounds.x + bounds.w / 2;
    const int cy = bounds.y + bounds.h / 2;
    const auto& engine = page_.mini_acid_;
    const Parameter* knob = page_.isDx() ? engine.dxKnob(knob_index_)
        : &engine.synthParameter(page_.voice_index_, knob_index_);
    if (knob) drawDial(gfx, cx, cy, *knob, isFocused());

    if (UI::isHintOverlayActive()) {
      const auto p = UI::arrangementStyle();
      const auto& content = Layout::CONTENT;
      const int keyY = content.y + kMainKeyHintY;
      const char* keyHints[4] = {"A/Z", "S/X", "D/C", "F/V"};
      const char* hint = keyHints[knob_index_];
      const int tw = gfx.textWidth(hint);
      gfx.fillRect(cx - tw / 2 - 2, keyY - 1, tw + 4, 9, p.cursor);
      gfx.setTextColor(p.background);
      gfx.drawText(cx - tw / 2, keyY, hint);
    }
  }

 private:
  TB303ParamsPage& page_;
  int knob_index_;
  bool dragging_ = false;
  int last_drag_y_ = 0;
  int drag_accum_ = 0;
};

class TB303ParamsPage::LabelValueComponent : public FocusableComponent {
 public:
  enum class Style : uint8_t {
    Stepper,
    Toggle,
  };

  LabelValueComponent(const char* label, Style style)
      : label_(label ? label : ""), style_(style) {}

  void setLabel(const char* label) { label_ = label ? label : ""; }
  void setValue(const char* value) { value_ = value ? value : ""; }
  const char* value() const { return value_.c_str(); }
  void setToggle(bool enabled) { toggled_ = enabled; }
  void setEnabled(bool enabled) { enabled_ = enabled; }
  bool enabled() const { return enabled_; }

  void draw(IGfx& gfx) override {
    const Rect& row = getBoundaries();
    if (row.w <= 0 || row.h <= 0) return;

    const auto p = UI::arrangementStyle();
    const bool focused = isFocused() && enabled_;
    const int textY = row.y + 1;
    constexpr int valueX = 98;
    gfx.setTextColor(focused ? p.text : p.secondary);
    Widgets::drawClippedText(gfx, row.x, textY, valueX - row.x - 6, label_.c_str());

    if (!enabled_) {
      // Unavailable is distinct from an available OFF toggle: no track or thumb.
      gfx.drawText(valueX + (gfx.textWidth("OFF") - gfx.textWidth("--")) / 2, textY, "--");
      return;
    }

    const int maxWidth = row.x + row.w - valueX - 3;
    if (focused) {
      const int width = std::min(gfx.textWidth(value()), maxWidth);
      const Rect bounds{valueX - 3, row.y, width + 5, row.h};
      const auto focus_color_ = p.cursor;
      gfx.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, focus_color_);
    }
    gfx.setTextColor(focused ? p.background : p.ink);
    if (style_ == Style::Stepper) {
      // Match the dial summary's waveform and filter names without changing units.
      char option[24];
      const char* text = value();
      if (label_ == "OSC" || label_ == "FLT") {
        std::snprintf(option, sizeof(option), "%s", text);
        upperCase(option);
        text = option;
      }
      Widgets::drawClippedText(gfx, valueX, textY, maxWidth, text);
      return;
    }

    gfx.drawText(valueX, textY, value());
    constexpr int kTrackWidth = 30;
    constexpr int kTrackHeight = 7;
    const int trackX = row.x + row.w - kTrackWidth;
    const int trackY = row.y + (row.h - kTrackHeight) / 2;
    const IGfxColor switchColor = toggled_ ? p.ink : p.secondary;
    if (toggled_) {
      gfx.fillRect(trackX, trackY, kTrackWidth, kTrackHeight, switchColor);
    } else {
      gfx.drawRect(trackX, trackY, kTrackWidth, kTrackHeight, switchColor);
    }
    const int knobX = toggled_ ? trackX + kTrackWidth - 5 : trackX + 5;
    gfx.fillCircle(knobX, trackY + kTrackHeight / 2, 2,
                   toggled_ ? p.background : switchColor);
  }

 private:
  std::string label_;
  std::string value_;
  Style style_;
  bool toggled_{false};
  bool enabled_{true};
};

TB303ParamsPage::TB303ParamsPage(IGfx& gfx,
                                 MiniAcid& mini_acid,
                                 AudioGuard audio_guard,
                                 int voice_index)
    : gfx_(gfx),
      mini_acid_(mini_acid),
      audio_guard_(audio_guard),
      voice_index_(voice_index) {
  title_ = isDx() ? "DX KNOBS" : (voice_index_ == 0) ? "SYNTH A PARAMS" : "SYNTH B PARAMS";
}

void TB303ParamsPage::setBoundaries(const Rect& rect) {
  Frame::setBoundaries(rect);
  if (!initialized_) initComponents();
}

void TB303ParamsPage::initComponents() {
  cutoff_knob_ = std::make_shared<KnobComponent>(*this, 0);
  resonance_knob_ = std::make_shared<KnobComponent>(*this, 1);
  env_amount_knob_ = std::make_shared<KnobComponent>(*this, 2);
  env_decay_knob_ = std::make_shared<KnobComponent>(*this, 3);

  addChild(cutoff_knob_);
  addChild(resonance_knob_);
  addChild(env_amount_knob_);
  addChild(env_decay_knob_);
  // DX has its own fixed 303. Engine selection, sound banks and post-FX belong to A/B.
  if (isDx()) {
    initialized_ = true;
    return;
  }

  engine_type_control_ = std::make_shared<LabelValueComponent>("TYPE", LabelValueComponent::Style::Stepper);
  osc_control_ = std::make_shared<LabelValueComponent>("OSC", LabelValueComponent::Style::Stepper);
  filter_control_ = std::make_shared<LabelValueComponent>("FLT", LabelValueComponent::Style::Stepper);
  distortion_control_ = std::make_shared<LabelValueComponent>("DST", LabelValueComponent::Style::Toggle);
  delay_control_ = std::make_shared<LabelValueComponent>("DLY", LabelValueComponent::Style::Toggle);
  preset_control_ = std::make_shared<LabelValueComponent>("PRESET", LabelValueComponent::Style::Stepper);
  make_phrase_control_ = std::make_shared<LabelValueComponent>("MAKE MELODY", LabelValueComponent::Style::Stepper);

  addChild(engine_type_control_);
  addChild(osc_control_);
  addChild(filter_control_);
  addChild(distortion_control_);
  addChild(delay_control_);
  addChild(preset_control_);
  addChild(make_phrase_control_);

  initialized_ = true;
}

bool TB303ParamsPage::isTb303Engine() const {
  return upperCopy(mini_acid_.currentSynthEngineName(voice_index_)) == "TB303";
}

void TB303ParamsPage::cycleEngine(int direction) {
  std::vector<std::string> options = availableSynthEngines(mini_acid_);
  if (options.empty()) return;

  int index = findEngineIndex(options, mini_acid_.currentSynthEngineName(voice_index_));
  if (index < 0) index = 0;
  index = (index + (direction >= 0 ? 1 : -1)) % static_cast<int>(options.size());
  if (index < 0) index += static_cast<int>(options.size());

  const std::string selected = options[index];
  applyEngine(selected);
}

void TB303ParamsPage::applyEngine(const std::string& selected) {
  if (selected == mini_acid_.currentSynthEngineName(voice_index_)) return;
  withAudioGuard([&]() { mini_acid_.setSynthEngine(voice_index_, selected); });

  char toast[32];
  std::snprintf(toast, sizeof(toast), "SYNTH %c: %s",
                voice_index_ == 0 ? 'A' : 'B', selected.c_str());
  UI::showToast(toast, 800);
}

void TB303ParamsPage::adjustGenericParameter(int parameterIndex,
                                             int direction,
                                             bool fine) {
  if (parameterIndex < 0 ||
      parameterIndex >= static_cast<int>(mini_acid_.synthParameterCount(voice_index_))) {
    return;
  }

  const Parameter& parameter = mini_acid_.synthParameter(voice_index_, parameterIndex);
  const int magnitude = (fine || parameter.hasOptions()) ? 1 : kKnobStepCoarse;
  withAudioGuard([&]() {
    mini_acid_.adjustSynthParameter(voice_index_, parameterIndex,
                                    direction * magnitude);
  });
}

void TB303ParamsPage::layoutKnobs() {
  const auto& content = Layout::CONTENT;
  const int x0 = content.x + Layout::CONTENT_PAD_X;
  const int width = content.w - Layout::CONTENT_PAD_X * 2;
  const int knobRowY = content.y + kMainKnobCenterY;
  const int spacing = width / 4;
  KnobComponent* knobs[] = {cutoff_knob_.get(), resonance_knob_.get(),
                            env_amount_knob_.get(), env_decay_knob_.get()};
  for (int i = 0; i < 4; ++i) {
    const int cx = x0 + spacing * i + spacing / 2;
    constexpr int r = kMainKnobOuterRadius;
    knobs[i]->setBoundaries(Rect{cx - r, knobRowY - r, 2 * r + 1, 2 * r + 1});
  }
}

void TB303ParamsPage::layoutComponents() {
  const auto& content = Layout::CONTENT;
  const int x0 = content.x + Layout::CONTENT_PAD_X;
  const int width = content.w - Layout::CONTENT_PAD_X * 2;

  // Clear every inactive row, including PRESET and MAKE MELODY after MORE.
  for (const auto& child : getChildren()) child->setBoundaries(Rect{});

  const std::string engineName = mini_acid_.currentSynthEngineName(voice_index_);
  const bool tb303 = isTb303Engine();
  const int parameterCount = mini_acid_.synthParameterCount(voice_index_);

  engine_type_control_->setLabel("TYPE");
  engine_type_control_->setValue(engineName.c_str());
  engine_type_control_->setEnabled(true);

  const bool oscAvailable = tb303 || parameterCount > 4;
  const bool filterAvailable = tb303 || parameterCount > 5;
  char value[24]{};
  std::string label;

  if (tb303) {
    const Parameter& oscillator = mini_acid_.parameter303(TB303ParamId::Oscillator, voice_index_);
    const Parameter& filter = mini_acid_.parameter303(TB303ParamId::FilterType, voice_index_);
    osc_control_->setLabel("OSC");
    osc_control_->setValue(oscillator.optionLabel());
    filter_control_->setLabel("FLT");
    filter_control_->setValue(filter.optionLabel());
  } else {
    if (oscAvailable) {
      const Parameter& parameter = mini_acid_.synthParameter(voice_index_, 4);
      label = parameter.label() ? parameter.label() : "P5";
      formatParameterValue(parameter, value, sizeof(value));
      osc_control_->setLabel(label.c_str());
      osc_control_->setValue(value);
    } else {
      osc_control_->setLabel("P5");
      osc_control_->setValue("--");
    }

    if (filterAvailable) {
      const Parameter& parameter = mini_acid_.synthParameter(voice_index_, 5);
      label = parameter.label() ? parameter.label() : "P6";
      formatParameterValue(parameter, value, sizeof(value));
      filter_control_->setLabel(label.c_str());
      filter_control_->setValue(value);
    } else {
      filter_control_->setLabel("P6");
      filter_control_->setValue("--");
    }
  }
  osc_control_->setEnabled(oscAvailable);
  filter_control_->setEnabled(filterAvailable);

  const bool distortionEnabled = mini_acid_.is303DistortionEnabled(voice_index_);
  distortion_control_->setLabel("DST");
  distortion_control_->setValue(distortionEnabled ? "ON" : "OFF");
  distortion_control_->setToggle(distortionEnabled);

  const bool delayEnabled = mini_acid_.is303DelayEnabled(voice_index_);
  delay_control_->setLabel("DLY");
  delay_control_->setValue(delayEnabled ? "ON" : "OFF");
  delay_control_->setToggle(delayEnabled);

  // Both effects are per-voice post-engine stages in MiniAcid, so they are
  // available for every currently selectable synth engine.
  const bool onPhrase = mini_acid_.currentSequencedSource(voice_index_) ==
                        MiniAcid::SequencedSource::Phrase;
  preset_control_->setLabel("PRESET");
  const int preset = currentPresetIndex();
  preset_control_->setValue(!hasSoundPresets() ? "--" : preset < 0 ? "CUSTOM" :
      isDualOsc() ? kDualOscPresetNames[preset] :
      isTb303Engine() ? SoundQualityPresets::tb303[preset].name :
                       SoundQualityPresets::waveMorph[preset].name);
  preset_control_->setEnabled(hasSoundPresets());
  make_phrase_control_->setLabel("MAKE MELODY");
  make_phrase_control_->setValue("L/R");
  make_phrase_control_->setEnabled(!onPhrase);

  distortion_control_->setEnabled(true);
  delay_control_->setEnabled(true);

  if (!more_tab_) {
    layoutKnobs();
  } else {
    LabelValueComponent* rows[kMoreRowCount] = {
        engine_type_control_.get(),
        osc_control_.get(),
        filter_control_.get(),
        distortion_control_.get(),
        delay_control_.get(),
        preset_control_.get(),
        make_phrase_control_.get(),
    };
    for (int i = 0; i < kMoreRowCount; ++i) {
      rows[i]->setBoundaries(Rect{x0 + 4,
                                  content.y + kMoreRowY + i * (kMoreRowHeight + kMoreRowGap),
                                  width - 8,
                                  kMoreRowHeight});
    }
  }

  updateTabFocusability();
  if (focusedChild() && !focusedChild()->isFocusable()) {
    restoreFocusedSlot();
  }
}

void TB303ParamsPage::focusComponent(Component* component) {
  if (!component || !component->isFocusable()) return;
  const int limit = static_cast<int>(getChildren().size()) + 1;
  for (int i = 0; i < limit; ++i) {
    if (focusedChild() == component) return;
    focusNext();
  }
}

void TB303ParamsPage::rememberFocusedSlot() {
  Component* focused = focusedChild();
  Component* mainControls[4] = {
      cutoff_knob_.get(),
      resonance_knob_.get(),
      env_amount_knob_.get(),
      env_decay_knob_.get(),
  };
  Component* moreControls[kMoreRowCount] = {
      engine_type_control_.get(),
      osc_control_.get(),
      filter_control_.get(),
      distortion_control_.get(),
      delay_control_.get(),
      preset_control_.get(),
      make_phrase_control_.get(),
  };

  if (!more_tab_) {
    for (uint8_t i = 0; i < 4; ++i) {
      if (focused == mainControls[i]) {
        main_focus_slot_ = i;
        return;
      }
    }
    return;
  }

  for (uint8_t i = 0; i < kMoreRowCount; ++i) {
    if (focused == moreControls[i]) {
      more_focus_slot_ = i;
      return;
    }
  }
}

void TB303ParamsPage::restoreFocusedSlot() {
  Component* mainControls[4] = {
      cutoff_knob_.get(),
      resonance_knob_.get(),
      env_amount_knob_.get(),
      env_decay_knob_.get(),
  };
  Component* moreControls[kMoreRowCount] = {
      engine_type_control_.get(),
      osc_control_.get(),
      filter_control_.get(),
      distortion_control_.get(),
      delay_control_.get(),
      preset_control_.get(),
      make_phrase_control_.get(),
  };

  if (!more_tab_) {
    const uint8_t slot = std::min<uint8_t>(main_focus_slot_, 3);
    focusComponent(mainControls[slot]);
    return;
  }

  const uint8_t slot = std::min<uint8_t>(more_focus_slot_, kMoreRowCount - 1);
  Component* target = moreControls[slot];
  if (!target->isFocusable()) {
    target = nullptr;
    for (Component* candidate : moreControls) {
      if (candidate->isFocusable()) {
        target = candidate;
        break;
      }
    }
  }
  focusComponent(target);
}

void TB303ParamsPage::updateTabFocusability() {
  // Components exist only after setBoundaries() -> initComponents();
  // layoutComponents() applies the tab on every draw after that.
  if (!initialized_) return;
  const bool main = !more_tab_;
  cutoff_knob_->setFocusable(main);
  resonance_knob_->setFocusable(main);
  env_amount_knob_->setFocusable(main);
  env_decay_knob_->setFocusable(main);

  engine_type_control_->setFocusable(more_tab_ && engine_type_control_->enabled());
  osc_control_->setFocusable(more_tab_ && osc_control_->enabled());
  filter_control_->setFocusable(more_tab_ && filter_control_->enabled());
  distortion_control_->setFocusable(more_tab_ && distortion_control_->enabled());
  delay_control_->setFocusable(more_tab_ && delay_control_->enabled());
  preset_control_->setFocusable(more_tab_ && preset_control_->enabled());
  make_phrase_control_->setFocusable(more_tab_ &&
                                     make_phrase_control_->enabled());
}

void TB303ParamsPage::setActiveTab(bool more) {
  if (isDx()) return;
  if (!more) sound_open_=sound_naming_=false;
  if (more_tab_ == more) return;
  // 0.9.19 S1 (coredump 2026-10-10, StoreProhibited at 0x18): a recreated
  // Synth page restores its remembered MORE tab in restoreViewContinuity(),
  // before setBoundaries() has created any component. Only remember the tab.
  if (!initialized_) {
    more_tab_ = more;
    return;
  }
  rememberFocusedSlot();
  more_tab_ = more;
  updateTabFocusability();
  restoreFocusedSlot();
}

void TB303ParamsPage::drawMainSummary(IGfx& gfx, const Rect& content) {
  const auto p = UI::arrangementStyle();
  const int y = content.y + kMainSummaryY;
  const char* engine = engine_type_control_->value();
  char first[24], second[24];
  std::snprintf(first, sizeof(first), "%s", osc_control_->value());
  std::snprintf(second, sizeof(second), "%s", filter_control_->value());
  if (isTb303Engine()) {
    upperCase(first);
    upperCase(second);
    using WaveMark = UI::UiFooterModel::WaveMark;
    if (std::strcmp(first, "SAW") == 0) UI::publishKnobWave(WaveMark::Saw);
    if (std::strcmp(first, "SQR") == 0) UI::publishKnobWave(WaveMark::Square);
    if (std::strcmp(first, "PULSE") == 0) UI::publishKnobWave(WaveMark::Pulse);
  }

  // Keep the TB303 anchors stable, expanding for longer engine names and units.
  const int engineX = content.x + Layout::CONTENT_PAD_X;
  const int firstX = std::max(content.x + 46, engineX + gfx.textWidth(engine) + 6);
  const int secondX = std::max(content.x + 72, firstX + gfx.textWidth(first) + 6);
  const int modeX = std::max(content.x + 123, secondX + gfx.textWidth(second) + 6);
  gfx.setTextColor(p.text);
  gfx.drawText(engineX, y, engine);
  gfx.setTextColor(p.secondary);
  gfx.drawText(firstX, y, first);
  gfx.drawText(secondX, y, second);
  gfx.drawText(modeX, y, modeLabel(mini_acid_.grooveboxMode()));
}

void TB303ParamsPage::adjustFocusedElement(int direction, bool fine) {
  const int step = fine ? kKnobStepFine : kKnobStepCoarse;

  if (cutoff_knob_ && cutoff_knob_->isFocused()) {
    // DUAL OSC: this knob is its Preset (a list of 13): one preset per key, not a coarse step of 5
    cutoff_knob_->setValue(direction * (isDualOsc() ? 1 : step));
    return;
  }
  if (resonance_knob_ && resonance_knob_->isFocused()) {
    resonance_knob_->setValue(direction * step);
    return;
  }
  if (env_amount_knob_ && env_amount_knob_->isFocused()) {
    env_amount_knob_->setValue(direction * step);
    return;
  }
  if (env_decay_knob_ && env_decay_knob_->isFocused()) {
    env_decay_knob_->setValue(direction * step);
    return;
  }
  if (preset_control_ && preset_control_->isFocused()) {
    const int current = currentPresetIndex();
    const int n = presetCount();
    applyPreset(current < 0 ? (direction > 0 ? 0 : n - 1) : (current + direction + n) % n);
    return;
  }
  if (make_phrase_control_ && make_phrase_control_->isFocused()) {
    if (mini_acid_.hasUnsavedWorkingMelody(voice_index_)) {
      UI::showToast("ALT+R RETURN TO DRAFT", 1400);
      return;
    }
    // This is a Working edit. The parameter wrapper also marks the scene
    // persistent, which expires the runtime Undo receipt just created here.
    const bool made = PhraseSourceToggle::makePhrase(mini_acid_, audio_guard_, voice_index_);
    UI::showToast(made ? "MELODY MADE" : "MAKE MELODY FAILED", 1000);
    return;
  }
  if (engine_type_control_ && engine_type_control_->isFocused()) {
    cycleEngine(direction);
    return;
  }
  if (osc_control_ && osc_control_->isFocused()) {
    if (isTb303Engine()) {
      withAudioGuard([&]() {
        mini_acid_.adjust303Parameter(TB303ParamId::Oscillator, direction, voice_index_);
      });
    } else {
      adjustGenericParameter(4, direction, fine);
    }
    return;
  }
  if (filter_control_ && filter_control_->isFocused()) {
    if (isTb303Engine()) {
      withAudioGuard([&]() {
        mini_acid_.adjust303Parameter(TB303ParamId::FilterType, direction, voice_index_);
      });
    } else {
      adjustGenericParameter(5, direction, fine);
    }
    return;
  }
  if (distortion_control_ && distortion_control_->isFocused()) {
    const bool enabled = mini_acid_.is303DistortionEnabled(voice_index_);
    if ((direction > 0 && !enabled) || (direction < 0 && enabled)) {
      withAudioGuard([&]() { mini_acid_.toggleDistortion303(voice_index_); });
    }
    return;
  }
  if (delay_control_ && delay_control_->isFocused()) {
    const bool enabled = mini_acid_.is303DelayEnabled(voice_index_);
    if ((direction > 0 && !enabled) || (direction < 0 && enabled)) {
      withAudioGuard([&]() { mini_acid_.toggleDelay303(voice_index_); });
    }
  }
}

#include "tb303_sound.inc"

void TB303ParamsPage::draw(IGfx& gfx) {
  if (!initialized_) initComponents();

  UI::drawStandardHeader(gfx, mini_acid_, title_.c_str());
  const auto& content = Layout::CONTENT;
  const Rect contentRect{content.x, content.y, content.w, content.h};
  gfx.fillRect(content.x, content.y, content.w, content.h, UI::arrangementStyle().background);
  if (isDx()) {
    const auto p = UI::arrangementStyle();
    const int y = content.y + kMainSummaryY;
    gfx.setTextColor(p.synth(voice_index_));
    gfx.drawText(Layout::CONTENT_PAD_X, y, "TB303");
    gfx.setTextColor(p.text);
    const bool ready = mini_acid_.dxKnob(0) != nullptr;
    gfx.drawText(46, y, !ready ? "NO MEMORY" : mini_acid_.dxLocalEnabled() ? "LOCAL ON" : "LOCAL OFF");
    gfx.setTextColor(p.secondary);
    gfx.drawText(123, y, "ALT+O");
    if (ready) {
      layoutKnobs();
      Container::draw(gfx_);
    }
    UI::publishShellInfo("A/Z S/X D/C F/V", "TAB MIDI");
    UI::drawStandardFooter(gfx, "[L/R]FOCUS [U/D]VAL", "[CTRL]FINE");
    return;
  }
  if (sound_open_) { drawSoundBank(gfx); return; }
  layoutComponents();

  if (more_tab_) {
    UI::publishPanel(UI::Panel::More);
    const auto p = UI::arrangementStyle();
    const int y = content.y + 5;
    const int inset = Layout::CONTENT_PAD_X + 4;
    const bool melody = mini_acid_.currentSequencedSource(voice_index_) ==
                        MiniAcid::SequencedSource::Phrase;
    gfx.setTextColor(p.secondary);
    gfx.drawText(content.x + inset, y, "SOURCE");
    gfx.drawText(123, y, modeLabel(mini_acid_.grooveboxMode()));
    gfx.setTextColor(p.ink);
    gfx.drawText(50, y, melody ? "MELODY" : "STEPS");
    gfx.drawLine(content.x + inset, y + 10, content.x + content.w - inset - 1, y + 10, p.rule);
  } else {
    drawMainSummary(gfx, contentRect);
  }
  Container::draw(gfx_);

  if (!more_tab_) {
    if (isTb303Engine()) {
      const auto& glide = mini_acid_.sceneManager().currentScene().tbGlide[voice_index_];
      char status[32];
      std::snprintf(status,sizeof(status),"L GLIDE %s",glide.label());
      char time[20];
      std::snprintf(time,sizeof(time),"J/K %ums",unsigned(glide.ms));
      UI::publishShellInfo(status,time);
    } else UI::publishShellInfo(mini_acid_.is303DistortionEnabled(voice_index_) ? "DST ON" : "DST OFF",
                         mini_acid_.is303DelayEnabled(voice_index_) ? "DLY ON" : "DLY OFF");
    UI::drawStandardFooter(gfx,
                           "[TAB]M [L/R]FOCUS [U/D]VAL",
                           "HOLD:ACCEL [CTRL]FINE");
  } else {
    char synthInfo[64];
    std::snprintf(synthInfo, sizeof(synthInfo), "%s: %s",
                  voice_index_ == 0 ? "SYNTH-A" : "SYNTH-B", engine_type_control_->value());
    UI::publishShellInfo(synthInfo, "[S] SOUND");
    UI::drawStandardFooter(gfx,
                           "[TAB]N [U/D]ROW [L/R]CHANGE",
                           "[S]SOUND [ENT]LIST");
  }
  if (engine_popup_ && preset_popup_.isOpen()) {
    const auto options = availableSynthEngines(mini_acid_);
    std::vector<const char*> labels;
    labels.reserve(options.size());
    for (const auto& option : options) labels.push_back(option.c_str());
    preset_popup_.draw(gfx, labels.data());
  } else {
    const int n = presetCount();
    const char* labels[kDualOscPresetCount];
    for (int i = 0; i < n; ++i) labels[i] = isDualOsc() ? kDualOscPresetNames[i]
        : isTb303Engine() ? SoundQualityPresets::tb303[i].name : SoundQualityPresets::waveMorph[i].name;
    preset_popup_.draw(gfx, labels);
  }
}

const std::string& TB303ParamsPage::getTitle() const {
  return title_;
}

bool TB303ParamsPage::handleEvent(UIEvent& ui_event) {
  if (ui_event.event_type != GROOVEPUTER_KEY_DOWN) {
    return Container::handleEvent(ui_event);
  }

  if (sound_open_) return handleSoundBank(ui_event);
  if (more_tab_ && !preset_popup_.isOpen() && !ui_event.ctrl && !ui_event.alt && !ui_event.meta &&
      (ui_event.key=='s' || ui_event.key=='S')) {
    sound_open_=true;
    const int bound=mini_acid_.boundSound(voice_index_);
    if (bound>=0) sound_slot_=uint8_t(bound);
    return true;
  }
  if (preset_popup_.isOpen()) {
    const auto result = preset_popup_.handleEvent(ui_event);
    if (result == UI::SelectionPopupResult::Confirmed) {
      const int index = preset_popup_.selectedIndex();
      if (engine_popup_) {
        const auto options = availableSynthEngines(mini_acid_);
        if (index < static_cast<int>(options.size())) applyEngine(options[index]);
      } else {
        applyPreset(index);
      }
    }
    return true;
  }
  if (!ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
      (ui_event.key == '\n' || ui_event.key == '\r') &&
      engine_type_control_ && engine_type_control_->isFocused()) {
    openEnginePopup(); return true;
  }
  if (!isDx() && ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
      (ui_event.key == 'r' || ui_event.key == 'R' || ui_event.scancode == GROOVEPUTER_R)) {
    const auto result = PhraseSourceToggle::switchSource(mini_acid_, audio_guard_, voice_index_);
    if (result == PhraseSourceToggle::Result::Rejected) UI::showToast("MELODY FAILED", 1200);
    else if (result == PhraseSourceToggle::Result::MadePhrase) UI::showToast("MELODY <- STEPS", 1500);
    else UI::showToast(mini_acid_.currentSequencedSource(voice_index_) ==
                               MiniAcid::SequencedSource::Phrase
                           ? "SOURCE: MELODY" : "SOURCE: STEPS", 1000);
    return true;
  }
  if (!ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
      (ui_event.key == '\n' || ui_event.key == '\r') &&
      ((preset_control_ && preset_control_->isFocused()) ||
       (isDualOsc() && cutoff_knob_ && cutoff_knob_->isFocused()))) {
    openPresetPopup(); return true;
  }

  static UIInput::HoldAccelerator knobAccelerator;

  // Ctrl+R resets the focused continuous engine parameter without changing
  // TYPE, PRESET, waveform lists, post-engine toggles, or another synth voice.
  if (GroovePuterLiveControl::resetFocusedParameterChord(ui_event)) {
    knobAccelerator.reset();
    int parameterIndex = -1;
    if (!more_tab_) {
      if (cutoff_knob_ && cutoff_knob_->isFocused()) parameterIndex = 0;
      else if (resonance_knob_ && resonance_knob_->isFocused()) parameterIndex = 1;
      else if (env_amount_knob_ && env_amount_knob_->isFocused()) parameterIndex = 2;
      else if (env_decay_knob_ && env_decay_knob_->isFocused()) parameterIndex = 3;
    } else if (!isTb303Engine()) {
      if (osc_control_ && osc_control_->isFocused()) parameterIndex = 4;
      else if (filter_control_ && filter_control_->isFocused()) parameterIndex = 5;
    }
    if (isDx()) {
      const auto* knob = mini_acid_.dxKnob(parameterIndex);
      if (!knob) return true;
      const float before = knob->value();
      audio_guard_([&] { mini_acid_.resetDxKnob(parameterIndex); });
      if (knob->value() != before) GroovePuterState::markSceneMutated();
      UI::showToast("DX KNOB RESET", 800);
      return true;
    }
    if (parameterIndex < 0 ||
        parameterIndex >= mini_acid_.synthParameterCount(voice_index_)) {
      UI::showToast("RESET: CONTINUOUS KNOBS", 1000);
      return true;
    }
    const Parameter& parameter = mini_acid_.synthParameter(voice_index_, parameterIndex);
    if (parameter.hasOptions() || parameter.max() <= parameter.min()) {
      UI::showToast("RESET: CONTINUOUS KNOBS", 1000);
      return true;
    }
    char toast[32];
    std::snprintf(toast, sizeof(toast), "RESET: %s", parameter.label());
    bool changed = false;
    const auto reset = [&]() {
      changed = mini_acid_.resetSynthParameter(voice_index_, parameterIndex);
    };
    // The generic withAudioGuard wrapper marks even no-ops as dirty. For
    // this reset we publish a scene revision only if its actual value moved.
    if (audio_guard_) audio_guard_(reset);
    else reset();
    if (changed) GroovePuterState::markSceneMutated();
    UI::showToast(changed ? toast : "RESET: ALREADY DEFAULT", 1000);
    return true;
  }

  if (UIInput::isGlobalNav(ui_event)) return false;
  const int nav = UIInput::navCode(ui_event);
  const bool fine = ui_event.ctrl;
  if (more_tab_) {
    // MORE is a vertical list: Up/Down selects a row and Left/Right edits it.
    switch (nav) {
      case GROOVEPUTER_UP: knobAccelerator.reset(); focusPrev(); return true;
      case GROOVEPUTER_DOWN: knobAccelerator.reset(); focusNext(); return true;
      case GROOVEPUTER_LEFT: knobAccelerator.reset(); adjustFocusedElement(-1, fine); return true;
      case GROOVEPUTER_RIGHT: knobAccelerator.reset(); adjustFocusedElement(1, fine); return true;
      default: break;
    }
  } else {
    // MAIN is a horizontal row of knobs: Left/Right selects and Up/Down edits.
    switch (nav) {
      case GROOVEPUTER_LEFT: knobAccelerator.reset(); focusPrev(); return true;
      case GROOVEPUTER_RIGHT: knobAccelerator.reset(); focusNext(); return true;
      case GROOVEPUTER_UP: {
        const int multiplier = fine ? 1 : knobAccelerator.multiplier(1);
        if (fine) knobAccelerator.reset();
        adjustFocusedElement(multiplier, fine);
        return true;
      }
      case GROOVEPUTER_DOWN: {
        const int multiplier = fine ? 1 : knobAccelerator.multiplier(-1);
        if (fine) knobAccelerator.reset();
        adjustFocusedElement(-multiplier, fine);
        return true;
      }
      default: break;
    }
  }

  char key = ui_event.key;
  if (ui_event.ctrl) {
    const unsigned char value = static_cast<unsigned char>(key);
    if (value >= 1 && value <= 26)
      key = static_cast<char>('a' + value - 1);
  }
  knobAccelerator.reset();
  const char lowerKey = key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(key)))
      : 0;

  if (isDx()) {
    if (ui_event.alt || ui_event.meta) return false;
    return handleKnobKey(lowerKey, fine);
  }
  if (!ui_event.ctrl && !ui_event.alt && !ui_event.meta) {
    if (isTb303Engine() && (lowerKey == 'l' || lowerKey == 'j' || lowerKey == 'k')) {
      auto& glide = mini_acid_.sceneManager().currentScene().tbGlide[voice_index_];
      if (lowerKey == 'l') {
        if (ui_event.repeat) return true;
        withAudioGuard([&]() {
          glide.mode = LiveGlide::Mode((int(glide.mode)+1)%3);
          mini_acid_.clearLiveGlide(voice_index_);
        });
      } else {
        const int ms = std::clamp(int(glide.ms)+(lowerKey=='k' ? 25 : -25),0,1000);
        if (ms != glide.ms) withAudioGuard([&]() { glide.ms = uint16_t(ms); });
      }
      char message[42];
      std::snprintf(message,sizeof(message),"GLIDE %s %ums",glide.label(),unsigned(glide.ms));
      UI::showToast(message,750);
      return true;
    }
    if (key == '[' || key == '{') {
      cycleEngine(-1);
      return true;
    }
    if (key == ']' || key == '}') {
      cycleEngine(1);
      return true;
    }
  }

  if (ui_event.ctrl && !ui_event.alt && !ui_event.meta &&
      (lowerKey == 'a' || ui_event.scancode == GROOVEPUTER_A) &&
      !isTb303Engine()) {
    UI::showToast("FILTER RESET: TB303 ONLY", 1100);
    return true;
  }

  if (isTb303Engine() && ui_event.ctrl && !ui_event.alt && !ui_event.meta) {
    if (lowerKey == 'a' || ui_event.scancode == GROOVEPUTER_A) {
      withAudioGuard([&]() {
        mini_acid_.set303Parameter(TB303ParamId::Cutoff, 800.0f, voice_index_); mini_acid_.markSoundManual(voice_index_,0);
      });
      UI::showToast(voice_index_ == 0 ? "A FILTER 800Hz" : "B FILTER 800Hz", 1000);
      return true;
    }
    if (lowerKey == 'x' || ui_event.scancode == GROOVEPUTER_X) { withAudioGuard([&]() { mini_acid_.set303Parameter(TB303ParamId::Resonance, 0.0f, voice_index_); mini_acid_.markSoundManual(voice_index_,1); }); return true; }
    if (lowerKey == 'c' || ui_event.scancode == GROOVEPUTER_C) { withAudioGuard([&]() { mini_acid_.set303Parameter(TB303ParamId::EnvAmount, 400.0f, voice_index_); mini_acid_.markSoundManual(voice_index_,2); }); return true; }
    if (lowerKey == 'v' || ui_event.scancode == GROOVEPUTER_V) { withAudioGuard([&]() { mini_acid_.set303Parameter(TB303ParamId::EnvDecay, 420.0f, voice_index_); mini_acid_.markSoundManual(voice_index_,3); }); return true; }
  }

  if (!key) return Container::handleEvent(ui_event);

  if (ui_event.ctrl && !ui_event.alt && key >= '1' && key <= '2') {
    const int bankIndex = key - '1';
    withAudioGuard([&]() { mini_acid_.set303BankIndex(voice_index_, bankIndex); });
    UI::showToast(bankIndex == 0 ? "Bank: A" : "Bank: B", 800);
    return true;
  }

  const bool mainKnobKey = lowerKey == 'a' || lowerKey == 'z' ||
      lowerKey == 's' || lowerKey == 'x' ||
      lowerKey == 'd' || lowerKey == 'c' ||
      lowerKey == 'f' || lowerKey == 'v';
  if (more_tab_ && !ui_event.ctrl && !ui_event.alt && !ui_event.meta && mainKnobKey) {
    return true;
  }

  if (!ui_event.ctrl && !ui_event.meta) {
    const int patternIndex = qwertyToPatternIndex(lowerKey);
    if (patternIndex >= 0) {
      LOG_DEBUG_UI("Synth Pattern Select: %d", patternIndex);
      withAudioGuard([&]() { mini_acid_.set303PatternIndex(voice_index_, patternIndex); });
      char toast[32];
      std::snprintf(toast, sizeof(toast), "SYNTH %c -> Pat %d",
                    voice_index_ == 0 ? 'A' : 'B', patternIndex + 1);
      UI::showToast(toast, 800);
      return true;
    }
  }

  if (handleKnobKey(lowerKey, fine)) return true;
  switch (lowerKey) {
    case 't':
      if (isTb303Engine()) {
        withAudioGuard([&]() { mini_acid_.adjust303Parameter(TB303ParamId::Oscillator, 1, voice_index_); });
      } else {
        adjustGenericParameter(4, 1, fine);
      }
      return true;
    case 'g':
      if (isTb303Engine()) {
        withAudioGuard([&]() { mini_acid_.adjust303Parameter(TB303ParamId::Oscillator, -1, voice_index_); });
      } else {
        adjustGenericParameter(4, -1, fine);
      }
      return true;
    case 'y':
      if (isTb303Engine()) {
        withAudioGuard([&]() { mini_acid_.adjust303Parameter(TB303ParamId::FilterType, 1, voice_index_); });
      } else {
        adjustGenericParameter(5, 1, fine);
      }
      return true;

    case 'n':
      withAudioGuard([&]() { mini_acid_.toggleDistortion303(voice_index_); });
      return true;
    case 'm':
      withAudioGuard([&]() { mini_acid_.toggleDelay303(voice_index_); });
      return true;
    default:
      break;
  }

  return Container::handleEvent(ui_event);
}

bool TB303ParamsPage::handleKnobKey(char key, bool fine) {
  const int directKnobStep = fine ? kKnobStepFine : kKnobStepCoarse;
  switch (key) {
    case 'a': if (cutoff_knob_) cutoff_knob_->setValue(isDualOsc() ? 1 : directKnobStep); return true;
    case 'z': if (cutoff_knob_) cutoff_knob_->setValue(isDualOsc() ? -1 : -directKnobStep); return true;
    case 's': if (resonance_knob_) resonance_knob_->setValue(directKnobStep); return true;
    case 'x': if (resonance_knob_) resonance_knob_->setValue(-directKnobStep); return true;
    case 'd': if (env_amount_knob_) env_amount_knob_->setValue(directKnobStep); return true;
    case 'c': if (env_amount_knob_) env_amount_knob_->setValue(-directKnobStep); return true;
    case 'f': if (env_decay_knob_) env_decay_knob_->setValue(directKnobStep); return true;
    case 'v': if (env_decay_knob_) env_decay_knob_->setValue(-directKnobStep); return true;
    default: return false;
  }
}

bool TB303ParamsPage::hasSoundPresets() const {
  const auto name = mini_acid_.currentSynthEngineName(voice_index_);
  return name == "TB303" || name == "WAVEMORPH" || name == "DUAL OSC";
}
bool TB303ParamsPage::isDualOsc() const {
  return !isDx() && mini_acid_.currentSynthEngineName(voice_index_) == "DUAL OSC";
}
int TB303ParamsPage::presetCount() const {
  return isDualOsc() ? kDualOscPresetCount : 3;
}
int TB303ParamsPage::currentPresetIndex() const {
  // DUAL OSC: its Preset parameter (index 0) is always one of the 13, so there is no CUSTOM state
  if (isDualOsc()) return mini_acid_.synthParameter(voice_index_, 0).optionIndex();
  return mini_acid_.soundQualityPresetIndex(voice_index_);
}
void TB303ParamsPage::openPresetPopup() {
  if (!hasSoundPresets()) return;
  engine_popup_ = false;
  const int index = currentPresetIndex();
  preset_popup_.open(isDualOsc() ? "DUAL OSC PRESET" : "SOUND PRESET", presetCount(), index < 0 ? 0 : index);
}
void TB303ParamsPage::openEnginePopup() {
  const auto options = availableSynthEngines(mini_acid_);
  if (options.empty()) return;
  const int index = findEngineIndex(options, mini_acid_.currentSynthEngineName(voice_index_));
  engine_popup_ = true;
  preset_popup_.open("SYNTH TYPE", static_cast<uint8_t>(options.size()), index < 0 ? 0 : index);
}
void TB303ParamsPage::applyPreset(int index) {
  if (!hasSoundPresets()) return;
  if (isDualOsc()) {
    // the Preset parameter moves by steps of 1; the difference to the target index is the number of steps
    const int steps = index - currentPresetIndex();
    if (steps != 0) withAudioGuard([&]() { mini_acid_.adjustSynthParameter(voice_index_, 0, steps); });
    return;
  }
  withAudioGuard([&]() { mini_acid_.applySoundQualityPreset(voice_index_, index); });
}

void TB303ParamsPage::loadModePreset(int index) {
  withAudioGuard([&]() {
    mini_acid_.modeManager().apply303Preset(voice_index_, index);
    current_preset_index_ = index;
  });
}

std::unique_ptr<MultiPageHelpDialog> TB303ParamsPage::getHelpDialog() {
  return std::make_unique<MultiPageHelpDialog>(*this);
}

int TB303ParamsPage::getHelpFrameCount() const {
  return 1;
}

void TB303ParamsPage::drawHelpFrame(IGfx& gfx, int frameIndex, Rect bounds) const {
  if (bounds.w <= 0 || bounds.h <= 0) return;
  if (frameIndex == 0) {
    drawHelpPage303(gfx, bounds.x, bounds.y, bounds.w, bounds.h);
  }
}
