#pragma once

#include "../ui_core.h"
#include "../ui_input.h"
#include "help_dialog.h"
#include "src/state/scene_revision.h"

class Parameter;
namespace UI { struct SynthFocus; }

class TB303ParamsPage : public IPage, public IMultiHelpFramesProvider {
 public:
  TB303ParamsPage(IGfx& gfx, MiniAcid& mini_acid, AudioGuard audio_guard, int voiceIndex);
  void draw(IGfx& gfx) override;
  bool handleEvent(UIEvent& ui_event) override;
  const std::string& getTitle() const override;
  void onExit() override;
  void showMoreTab(bool more);
  bool showingMoreTab() const { return more_tab_; }
  bool chooserOpen() const { return sound_open_ || pending_index_ >= 0; }

  std::unique_ptr<MultiPageHelpDialog> getHelpDialog() override;
  int getHelpFrameCount() const override;
  void drawHelpFrame(IGfx& gfx, int frameIndex, Rect bounds) const override;

 private:
  enum MoreItem : uint8_t {
    Type, Extra1, Extra2, Distortion, Delay, Preset, MakeMelody, Sound, MoreCount
  };

  template <typename F>
  void withAudioGuard(F&& fn) {
    if (audio_guard_) audio_guard_(std::forward<F>(fn));
    else fn();
    GroovePuterState::markSceneMutated();
  }

  bool isDx() const { return voice_index_ == 2; }
  bool isTb303Engine() const;
  bool hasSoundPresets() const;
  bool isDualOsc() const;
  int presetCount() const;
  int currentPresetIndex() const;
  void applyPreset(int index);
  void applyEngine(const std::string& name);
  void previewChoice(int direction);
  void confirmMore();
  void openSoundBank();
  void drawSoundBank(IGfx& gfx);
  bool handleSoundBank(const UIEvent& event);

  const Parameter* parameter(int index) const;
  int focusedParameter() const;
  bool moreAvailable(int slot) const;
  void moveFocus(int direction);
  void adjustParameter(int index, int direction, bool fine);
  void adjustFocusedElement(int direction, bool fine);
  bool handleKnobKey(char key, bool fine);
  bool handlePointer(const UIEvent& event);
  void fillMore(UI::SynthFocus& view) const;

  MiniAcid& mini_acid_;
  AudioGuard audio_guard_;
  int voice_index_;
  bool sound_open_{}, sound_naming_{};
  char sound_label_[13]{};
  uint8_t sound_slot_{};
  bool more_tab_ = false;
  uint8_t main_focus_slot_ = 0;
  uint8_t more_focus_slot_ = Type;
  int pending_index_ = -1;
  std::string pending_engine_;
  UIInput::HoldAccelerator accelerator_;
  bool glide_info_ = false;
  bool dragging_ = false;
  int last_drag_y_ = 0;
  int drag_accum_ = 0;
  std::string title_;
};
