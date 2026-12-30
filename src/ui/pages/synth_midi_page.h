#pragma once

#include <cstdint>
#include <string>

#include "../ui_core.h"
#include "../ui_colors.h"
#include "../ui_utils.h"

// MIDI focus and automation are shared by A/B and the sequenced DX route.
// Browsing is local. Only edits and sweep commands reach the dispatcher.
class SynthMidiPage : public IPage {
 public:
  SynthMidiPage(IGfx& gfx, MiniAcid& mini_acid, AudioGuard audio_guard, int voiceIndex);
  void draw(IGfx& gfx) override;
  bool handleEvent(UIEvent& ui_event) override;
  const std::string& getTitle() const override;
  bool inDetail() const { return focus_ != 0 || dxView_ != DxView::Controls; }
  void closeDetail();

 private:
  enum class DxView { Controls, Output, Memory, Timing, Profile, Kit, Cores, Jobs, Clock };
  bool handleDxKey(const UIEvent& event);
  void drawDxOutput(IGfx& gfx);
  void drawSweep(IGfx& gfx, int controller, int value);
  int selectedController();
  int valueFor(int controller) const;
  void setValue(int controller, int value);
  void toggleSweep(int controller);

  MiniAcid& mini_acid_;
  AudioGuard audio_guard_;
  int voice_index_;
  std::string title_;
  DxView dxView_ = DxView::Controls;
  bool fromOutput_ = false;
  uint8_t focus_ = 0;       // 0 = CC, 1..3 = sweep shape, target and duration
  uint8_t target_ = 110;
  uint8_t profile_ = 0xff;
  int8_t selected_ = -1;    // follow the published selection until the first arrow
  int8_t requested_ = -1;   // latest edit while the dispatcher catches up
  int8_t requestedFor_ = -1;
};
