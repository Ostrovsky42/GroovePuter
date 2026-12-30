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
#include "../components/synth_focus.h"
#include "src/output/output_ownership.h"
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
#include <string>
#include <vector>

#include "../layout_manager.h"
#include "../screen_geometry.h"

namespace {
inline constexpr int kKnobStepCoarse = 5;
inline constexpr int kKnobStepFine = 1;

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

void upperCase(char* text) {
  for (; *text; ++text) {
    *text = static_cast<char>(std::toupper(static_cast<unsigned char>(*text)));
  }
}


const std::vector<std::string>& engineOptions(const MiniAcid& engine) {
  // The catalog depends on the build flags only. Avoid a vector per redraw.
  static const auto options = engine.getAvailableSynthEngines();
  return options;
}

int engineIndex(const MiniAcid& engine, int voice) {
  const auto& options = engineOptions(engine);
  auto it = std::find(options.begin(), options.end(), engine.currentSynthEngineName(voice));
  return it == options.end() ? -1 : int(it - options.begin());
}

int choiceLevel(int index, int count) {
  return index < 0 || count < 2 ? -1 : 1000 * index / (count - 1);
}

void fillParameter(UI::SynthFocus& view, int slot, const Parameter* parameter,
                   const char* label = nullptr) {
  const char* name = label ? label : parameter ? parameter->label() : nullptr;
  std::snprintf(view.labels[slot], sizeof(view.labels[slot]), "%s", name ? name : "--");
  upperCase(view.labels[slot]);
  if (!parameter) {
    std::strcpy(view.values[slot], "--");
    return;
  }
  formatParameterValue(*parameter, view.values[slot], sizeof(view.values[slot]));
  if (view.selected == slot) view.level = int(parameter->normalized() * 1000.f + 0.5f);
}
}  // namespace

TB303ParamsPage::TB303ParamsPage(IGfx&,
                                 MiniAcid& mini_acid,
                                 AudioGuard audio_guard,
                                 int voice_index)
    : mini_acid_(mini_acid),
      audio_guard_(audio_guard),
      voice_index_(voice_index) {
  title_ = isDx() ? "DX LOCAL" : (voice_index_ == 0) ? "SYNTH A PARAMS" : "SYNTH B PARAMS";
}

void TB303ParamsPage::onExit() {
  pending_index_ = -1;
  sound_open_ = sound_naming_ = dragging_ = glide_info_ = false;
  accelerator_.reset();
}

void TB303ParamsPage::showMoreTab(bool more) {
  onExit();
  more_tab_ = more && !isDx();
  if (more_tab_ && !moreAvailable(more_focus_slot_)) more_focus_slot_ = Type;
}

bool TB303ParamsPage::isTb303Engine() const {
  return isDx() || mini_acid_.currentSynthEngineName(voice_index_) == "TB303";
}

void TB303ParamsPage::applyEngine(const std::string& selected) {
  if (selected == mini_acid_.currentSynthEngineName(voice_index_)) return;
  withAudioGuard([&]() { mini_acid_.setSynthEngine(voice_index_, selected); });

  char toast[32];
  std::snprintf(toast, sizeof(toast), "SYNTH %c: %s",
                voice_index_ == 0 ? 'A' : 'B', selected.c_str());
  UI::showToast(toast, 800);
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

const Parameter* TB303ParamsPage::parameter(int index) const {
  if (index < 0) return nullptr;
  if (isDx()) return mini_acid_.dxKnob(index);
  if (index >= 4 && isTb303Engine()) {
    return &mini_acid_.parameter303(index == 4 ? TB303ParamId::Oscillator
                                               : TB303ParamId::FilterType, voice_index_);
  }
  return index < mini_acid_.synthParameterCount(voice_index_)
      ? &mini_acid_.synthParameter(voice_index_, index) : nullptr;
}

int TB303ParamsPage::focusedParameter() const {
  if (!more_tab_) return main_focus_slot_;
  if (more_focus_slot_ == Extra1) return 4;
  if (more_focus_slot_ == Extra2) return 5;
  return -1;
}

bool TB303ParamsPage::moreAvailable(int slot) const {
  switch (slot) {
    case Extra1: return parameter(4);
    case Extra2: return parameter(5);
    case Preset: return hasSoundPresets();
    case MakeMelody:
      return mini_acid_.currentSequencedSource(voice_index_) != MiniAcid::SequencedSource::Phrase;
    default: return true;
  }
}

void TB303ParamsPage::moveFocus(int direction) {
  pending_index_ = -1;
  accelerator_.reset();
  if (more_tab_) {
    do {
      more_focus_slot_ = (more_focus_slot_ + direction + MoreCount) % MoreCount;
    } while (!moreAvailable(more_focus_slot_));
  } else {
    main_focus_slot_ = (main_focus_slot_ + direction + 4) % 4;
  }
}

void TB303ParamsPage::adjustParameter(int index, int direction, bool fine) {
  const auto* control = parameter(index);
  if (!control) return;
  // Options, including the DUAL OSC preset, advance one item per press.
  const int step = fine || control->hasOptions() ? kKnobStepFine : kKnobStepCoarse;
  if (isDx()) {
    const float before = control->value();
    const auto apply = [&] { mini_acid_.adjustDxKnob(index, direction * step); };
    if (audio_guard_) audio_guard_(apply);
    else apply();
    if (before != control->value()) GroovePuterState::markSceneMutated();
  } else if (index >= 4 && isTb303Engine()) {
    const auto id = index == 4 ? TB303ParamId::Oscillator : TB303ParamId::FilterType;
    withAudioGuard([&] { mini_acid_.adjust303Parameter(id, direction, voice_index_); });
  } else {
    withAudioGuard([&] { mini_acid_.adjustSynthParameter(voice_index_, index, direction * step); });
  }
}

void TB303ParamsPage::previewChoice(int direction) {
  const bool type = more_focus_slot_ == Type;
  const int count = type ? int(engineOptions(mini_acid_).size()) : presetCount();
  if (!count || !moreAvailable(more_focus_slot_)) return;
  if (pending_index_ < 0) {
    pending_engine_ = mini_acid_.currentSynthEngineName(voice_index_);
    pending_index_ = type ? engineIndex(mini_acid_, voice_index_) : currentPresetIndex();
  }
  // CUSTOM has no index. Its first step selects the nearest end of the list.
  pending_index_ = pending_index_ < 0 ? (direction < 0 ? count - 1 : 0)
                                     : (pending_index_ + direction + count) % count;
}

void TB303ParamsPage::adjustFocusedElement(int direction, bool fine) {
  const int index = focusedParameter();
  if (index >= 0) {
    const auto* control = parameter(index);
    if (!fine && control && !control->hasOptions()) direction *= accelerator_.multiplier(direction);
    else accelerator_.reset();
    adjustParameter(index, direction, fine);
    return;
  }
  switch (more_focus_slot_) {
    case Type:
    case Preset:
      previewChoice(direction);
      break;
    case Distortion:
      if (mini_acid_.is303DistortionEnabled(voice_index_) != (direction > 0))
        withAudioGuard([&] { mini_acid_.toggleDistortion303(voice_index_); });
      break;
    case Delay:
      if (mini_acid_.is303DelayEnabled(voice_index_) != (direction > 0))
        withAudioGuard([&] { mini_acid_.toggleDelay303(voice_index_); });
      break;
    default: break;  // Actions require Enter.
  }
}

void TB303ParamsPage::openSoundBank() {
  sound_open_ = true;
  const int bound = mini_acid_.boundSound(voice_index_);
  if (bound >= 0) sound_slot_ = uint8_t(bound);
}

void TB303ParamsPage::confirmMore() {
  if (more_focus_slot_ == Type || more_focus_slot_ == Preset) {
    if (pending_index_ < 0) {
      previewChoice(0);
      return;
    }
    const int index = pending_index_;
    pending_index_ = -1;
    // A song or scene change must not apply a stale preset to another engine.
    if (pending_engine_ != mini_acid_.currentSynthEngineName(voice_index_)) return;
    if (more_focus_slot_ == Type) applyEngine(engineOptions(mini_acid_)[index]);
    else applyPreset(index);
  } else if (more_focus_slot_ == Sound) {
    openSoundBank();
  } else if (more_focus_slot_ == MakeMelody && moreAvailable(MakeMelody)) {
    if (mini_acid_.hasUnsavedWorkingMelody(voice_index_)) {
      UI::showToast("ALT+R RETURN TO DRAFT", 1400);
      return;
    }
    // This is a Working edit. A scene revision would expire its Undo receipt.
    const bool made = PhraseSourceToggle::makePhrase(mini_acid_, audio_guard_, voice_index_);
    UI::showToast(made ? "MELODY MADE" : "MAKE MELODY FAILED", 1000);
    if (made) moveFocus(1);
  }
}

#include "tb303_sound.inc"

void TB303ParamsPage::fillMore(UI::SynthFocus& view) const {
  const int group = more_focus_slot_ / 4;
  view.selected = more_focus_slot_ % 4;
  const bool melody = mini_acid_.currentSequencedSource(voice_index_) == MiniAcid::SequencedSource::Phrase;
  std::snprintf(view.status, sizeof(view.status), "%s  %d/2  ESC BACK",
                melody ? "MELODY" : "STEPS", group + 1);
  auto field = [&](int slot, const char* label, const char* value, int level = -1) {
    std::snprintf(view.labels[slot], sizeof(view.labels[slot]), "%s", label);
    std::snprintf(view.values[slot], sizeof(view.values[slot]), "%s", value);
    if (slot == view.selected) view.level = level;
  };
  if (group == 0) {
    const auto& options = engineOptions(mini_acid_);
    const int type = pending_index_ >= 0 ? pending_index_ : engineIndex(mini_acid_, voice_index_);
    field(0, "TYPE", type >= 0 ? options[type].c_str() : "--", choiceLevel(type, options.size()));
    const bool tb303 = isTb303Engine();
    fillParameter(view, 1, parameter(4), tb303 ? "OSC" : nullptr);
    fillParameter(view, 2, parameter(5), tb303 ? "FILTER" : nullptr);
    const bool distortion = mini_acid_.is303DistortionEnabled(voice_index_);
    field(3, "DISTORT", distortion ? "ON" : "OFF", distortion ? 1000 : 0);
  } else {
    const bool delay = mini_acid_.is303DelayEnabled(voice_index_);
    field(0, "DELAY", delay ? "ON" : "OFF", delay ? 1000 : 0);
    if (hasSoundPresets()) {
      const int preset = pending_index_ >= 0 ? pending_index_ : currentPresetIndex();
      const char* name = preset < 0 ? "CUSTOM" : isDualOsc() ? kDualOscPresetNames[preset]
          : isTb303Engine() ? SoundQualityPresets::tb303[preset].name
                           : SoundQualityPresets::waveMorph[preset].name;
      field(1, "PRESET", name, choiceLevel(preset, presetCount()));
    } else {
      field(1, "PRESET", "--");
    }
    field(2, "MELODY", moreAvailable(MakeMelody) ? "MAKE" : "--");
    field(3, "SOUND", "BANK");
  }

  if (pending_index_ >= 0) {
    std::strcpy(view.status, "PENDING");
    view.help = "U/D VALUE  ESC CANCEL";
    view.hint = "ENT APPLY";
  } else if (more_focus_slot_ == MakeMelody || more_focus_slot_ == Sound) {
    view.help = "L/R SELECT";
    view.hint = more_focus_slot_ == Sound ? "ENT OPEN" : "ENT MAKE";
  } else if (UI::isHintOverlayActive()) {
    view.help = "S SOUND  ALT+R SOURCE";
    view.hint = "ESC BACK";
  } else if (more_focus_slot_ == Type || more_focus_slot_ == Preset) {
    view.hint = "ENT EDIT";
  } else if (more_focus_slot_ == Delay || more_focus_slot_ == Distortion) {
    view.hint = "S SOUND";
  }
}

void TB303ParamsPage::draw(IGfx& gfx) {
  UI::drawStandardHeader(gfx, mini_acid_, title_.c_str());
  const auto& content = Layout::CONTENT;
  gfx.fillRect(content.x, content.y, content.w, content.h, UI::arrangementStyle().background);
  if (sound_open_) { drawSoundBank(gfx); return; }

  UI::SynthFocus view;
  const std::string engine = isDx() ? "TB303" : mini_acid_.currentSynthEngineName(voice_index_);
  std::snprintf(view.title, sizeof(view.title), "%s  %s", more_tab_ ? "MORE" : "LOCAL", engine.c_str());
  char glideMode[24], glideTime[16];
  if (more_tab_) {
    if (pending_index_ >= 0 && pending_engine_ != engine) pending_index_ = -1;
    if (!moreAvailable(more_focus_slot_)) more_focus_slot_ = Type;
    fillMore(view);
  } else {
    view.selected = main_focus_slot_;
    for (int i = 0; i < 4; ++i) fillParameter(view, i, parameter(i));
    if (isDx()) {
      std::strcpy(view.status, !parameter(0) ? "NO MEMORY" :
                  mini_acid_.dxLocalEnabled() ? "ON  ALT+O" : "OFF  ALT+O");
    } else {
      using namespace GroovePuterOutput;
      const Track track = voice_index_ == 0 ? Track::SynthA : Track::SynthB;
      if (mode(track) == Mode::Midi) std::strcpy(view.status, "OFF  ALT+O");
      else std::snprintf(view.status, sizeof(view.status), "%c%d  ENT MORE",
                         'A' + mini_acid_.current303BankIndex(voice_index_),
                         mini_acid_.current303PatternIndex(voice_index_) + 1);
    }

    if (UI::isHintOverlayActive()) {
      view.help = "A/Z  S/X  D/C  F/V";
      view.hint = isDx() ? "ALT+O" : "ENT MORE";
    } else if (glide_info_ && !isDx() && isTb303Engine()) {
      const auto& glide = mini_acid_.sceneManager().currentScene().tbGlide[voice_index_];
      std::snprintf(glideMode, sizeof(glideMode), "L GLIDE %s", glide.label());
      std::snprintf(glideTime, sizeof(glideTime), "J/K %ums", unsigned(glide.ms));
      view.help = glideMode;
      view.hint = glideTime;
    }
  }
  UI::drawSynthFocus(gfx, voice_index_, view);
}

const std::string& TB303ParamsPage::getTitle() const {
  return title_;
}

bool TB303ParamsPage::handlePointer(const UIEvent& e) {
  if (e.event_type == GROOVEPUTER_MOUSE_UP && dragging_) {
    dragging_ = false;
    return true;
  }
  if (e.event_type == GROOVEPUTER_MOUSE_DRAG && dragging_) {
    drag_accum_ += e.dy ? e.dy : e.y - last_drag_y_;
    last_drag_y_ = e.y;
    while (std::abs(drag_accum_) >= 4) {
      const int direction = drag_accum_ < 0 ? 1 : -1;
      adjustFocusedElement(direction, true);
      drag_accum_ += direction * 4;
    }
    return true;
  }
  const bool scroll = e.event_type == GROOVEPUTER_MOUSE_SCROLL && e.wheel_dy;
  if (!scroll && (e.event_type != GROOVEPUTER_MOUSE_DOWN || e.button != MOUSE_BUTTON_LEFT))
    return false;
  if (e.x < 0 || e.x >= Layout::SCREEN_W || e.y < 30 || e.y >= Layout::PERFORMANCE_HUD.y)
    return false;
  if (e.y < 56) {
    const int slot = 4 * e.x / Layout::SCREEN_W;
    if (more_tab_) {
      const int item = (more_focus_slot_ / 4) * 4 + slot;
      if (!moreAvailable(item)) return true;
      if (item != more_focus_slot_) pending_index_ = -1;
      more_focus_slot_ = item;
    } else main_focus_slot_ = slot;
  }
  glide_info_ = false;
  if (scroll) adjustFocusedElement(e.wheel_dy > 0 ? 1 : -1, true);
  else {
    dragging_ = true;
    drag_accum_ = 0;
    last_drag_y_ = e.y;
  }
  return true;
}

bool TB303ParamsPage::handleEvent(UIEvent& ui_event) {
  if (ui_event.event_type != GROOVEPUTER_KEY_DOWN)
    return !sound_open_ && handlePointer(ui_event);
  if (sound_open_) return handleSoundBank(ui_event);
  glide_info_ = dragging_ = false;
  if (pending_index_ >= 0 && pending_engine_ != mini_acid_.currentSynthEngineName(voice_index_)) {
    pending_index_ = -1;
    return true;
  }
  if (pending_index_ >= 0 && (UIInput::isBack(ui_event) || ui_event.key == 127 ||
      ui_event.key == 96 || ui_event.scancode == GROOVEPUTER_ESCAPE)) {
    pending_index_ = -1;
    return true;
  }
  if (UIInput::isGlobalNav(ui_event)) return false;
  const int nav = UIInput::navCode(ui_event);
  const bool fine = ui_event.ctrl;
  if (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT) {
    moveFocus(nav == GROOVEPUTER_RIGHT ? 1 : -1);
    return true;
  }
  if (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN) {
    if (!ui_event.repeat) accelerator_.reset();
    adjustFocusedElement(nav == GROOVEPUTER_UP ? 1 : -1, fine);
    return true;
  }
  accelerator_.reset();
  if (more_tab_ && !ui_event.ctrl && !ui_event.alt && !ui_event.meta &&
      UIInput::isConfirm(ui_event)) {
    if (!ui_event.repeat) confirmMore();
    return true;
  }
  if (pending_index_ >= 0) return true;
  if (more_tab_ && !ui_event.ctrl && !ui_event.alt && !ui_event.meta &&
      (ui_event.key == 's' || ui_event.key == 'S')) {
    if (!ui_event.repeat) openSoundBank();
    return true;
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
  if (ui_event.alt || ui_event.meta) return false;
  if (GroovePuterLiveControl::resetFocusedParameterChord(ui_event)) {
    const int parameterIndex = focusedParameter();
    const auto* p = parameter(parameterIndex);
    if (!p || p->hasOptions() || p->max() <= p->min()) {
      UI::showToast("RESET: CONTINUOUS KNOBS", 1000);
      return true;
    }
    char toast[32];
    std::snprintf(toast, sizeof(toast), "RESET: %s", p->label());
    bool changed = false;
    const auto reset = [&] {
      if (isDx()) {
        const float before = p->value();
        mini_acid_.resetDxKnob(parameterIndex);
        changed = p->value() != before;
      } else changed = mini_acid_.resetSynthParameter(voice_index_, parameterIndex);
    };
    if (audio_guard_) audio_guard_(reset);
    else reset();
    if (changed) GroovePuterState::markSceneMutated();
    UI::showToast(changed ? toast : "RESET: ALREADY DEFAULT", 1000);
    return true;
  }

  char key = ui_event.key;
  if (ui_event.ctrl) {
    const unsigned char value = static_cast<unsigned char>(key);
    if (value >= 1 && value <= 26)
      key = static_cast<char>('a' + value - 1);
  }
  const char lowerKey = key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(key)))
      : 0;

  if (isDx()) {
    if (ui_event.alt || ui_event.meta) return false;
    return handleKnobKey(lowerKey, fine);
  }
  if (!ui_event.ctrl && !ui_event.alt && !ui_event.meta) {
    if (isTb303Engine() && (lowerKey == 'l' || lowerKey == 'j' || lowerKey == 'k')) {
      glide_info_ = true;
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

  if (!key) return false;

  if (ui_event.ctrl && !ui_event.alt && key >= '1' && key <= '2') {
    const int bankIndex = key - '1';
    withAudioGuard([&]() { mini_acid_.set303BankIndex(voice_index_, bankIndex); });
    UI::showToast(bankIndex == 0 ? "Bank: A" : "Bank: B", 800);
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
    case 't': adjustParameter(4, 1, fine); return true;
    case 'g': adjustParameter(4, -1, fine); return true;
    case 'y': adjustParameter(5, 1, fine); return true;
    case 'n':
      withAudioGuard([&]() { mini_acid_.toggleDistortion303(voice_index_); });
      return true;
    case 'm':
      withAudioGuard([&]() { mini_acid_.toggleDelay303(voice_index_); });
      return true;
    default:
      break;
  }

  return false;
}

bool TB303ParamsPage::handleKnobKey(char key, bool fine) {
  constexpr char keys[] = "azsxdcfv";
  const char* hit = key ? std::strchr(keys, key) : nullptr;
  if (!hit) return false;
  if (more_tab_) return true;
  const int offset = int(hit - keys);
  main_focus_slot_ = offset / 2;
  adjustParameter(main_focus_slot_, offset % 2 ? -1 : 1, fine);
  return true;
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
