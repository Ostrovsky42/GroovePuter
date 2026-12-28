#pragma once

// The MIDI Player implementation keeps its accepted Stage 1A source intact
// and layers Stage 1B through a thin wrapper translation unit. Consumers must
// see the public method names; only smf_player_page.cpp is redirected to the
// legacy/base method names by smf_player_page.h.
#define GROOVEPUTER_SMF_PLAYER_WRAPPER_CONSUMER 1
#define GROOVEPUTER_SEQUENCER_HUB_WRAPPER_CONSUMER 1

#include <memory>

#include "ui_core.h"
#include "ui_config.h"
#include "ui_view_continuity.h"
#include "cassette_skin.h"
#include "global_help_overlay.h"
#include "global_midi_sync_overlay.h"
#include "workflow_mode.h"
#include "src/input/performance_instrument_types.h"
#include "workspace_launcher_overlay.h"
#include "src/performance/live_control_mix.h"
#include "src/performance/live_control_macros.h"
#include "src/platform/cardputer_midi_settings_session.h"
#include "src/state/ui_session_state.h"

class IAudioRecorder;
class PerformanceKeyboard;

class MiniAcidDisplay {
public:
  MiniAcidDisplay(IGfx& gfx, MiniAcid& mini_acid, PerformanceKeyboard& performance_keyboard);
  ~MiniAcidDisplay();
  void setAudioGuard(AudioGuard guard);
  void setAudioRecorder(IAudioRecorder* recorder);
  // Optional control-side overlay, composed before the frame is flushed.
  void update(void (*frameOverlay)() = nullptr);
  
  template <typename F>
  void withAudioGuard(F&& fn) {
      if (audio_guard_) audio_guard_(std::forward<F>(fn));
      else fn();
  }

  // Fn arrives in the UIEvent as `meta` on the Cardputer, and the emulator
  // has no hardware Fn to poll at all, so the modifier travels with the
  // caller instead of being read from a global keyboard state.
  void nextPage(bool workflowModifier = false);
  void previousPage(bool workflowModifier = false);
  void goToPage(int index);
  void togglePreviousPage();
  void dismissSplash();
  bool handleEvent(UIEvent event);
  bool dxEditorVisible() const { return dx_.open; }
  bool liveControlVisible() const { return liveControlVisible_; }
  // Called by the device adapter with physical, unmodified keys. Only keys
  // armed by a panel key-down can remain held; modifiers/focus loss release.
  bool reconcileLiveControlKeys(uint16_t digits, uint8_t punches, bool tilt);
  void closeLiveControl();
  int currentPageIndex() const { return page_index_; }
  // True when a held Alt+Up/Down should repeat: the current page scrolls with
  // it and no overlay takes the keys.
  bool repeatsAltVertical();
  void openPageHelp_();
  void syncProjectKey_();

private:
  // 1..0 / Fn+1..0 track mute (key map, SP12 swap, guard, undo or dirty mark).
  void toggleGlobalMute_(char key, bool showToast);
  void initMuteButtons(int x, int y, int w, int h);
  void initPageHint(int x, int y, int w);
  void drawMutesSection(int x, int y, int w, int h);
  int drawPageTitle(int x, int y, int w, const char* text);
  void drawSplashScreen();
  void drawDebugOverlay();
  bool translateToApplicationEvent(UIEvent& event);
  void applyPageBounds_();
  void syncVisualStyle_();
  
  // Lazy page loading
  static constexpr int kPageCount = UI::kPageCount;
private:
  std::unique_ptr<IPage> createPage_(int index);
  IPage* getPage_(int index); // Returns existing or creates on-demand
  void transitionToPage_(int index, int context = 0);
  void switchWorkflow_(int direction);

  // Lightweight on desktop; on Cardputer this restores schema-v1/v2 MIDI
  // transport controls before the first user event.
  GroovePuterPlatform::CardputerMidiSettingsBinding midi_settings_binding_;
  IGfx& gfx_;
  MiniAcid& mini_acid_;
  PerformanceKeyboard& performance_keyboard_;
  bool key_synced_ = false;
  uint8_t synced_key_root_ = 0;
  PerformanceScale synced_key_scale_ = PerformanceScale::Chromatic;
  int page_index_ = 0;
  bool first_draw_trace_pending_ = true;
  int previous_page_index_ = 0;  // For Backspace/` toggle
  Workspace active_workspace_ = Workspace::Groove;
  unsigned long splash_start_ms_ = 0;
  bool splash_active_ = true;
  bool help_dialog_visible_ = false;
  std::unique_ptr<MultiPageHelpDialog> help_dialog_;
  GlobalHelpOverlay global_help_overlay_;
  GlobalMidiSyncOverlay global_midi_sync_overlay_;
  WorkspaceLauncherOverlay workspace_launcher_;
  struct DxEditor {
    bool open = false, song = false, memory = false;
    int row = 0, cursor = 0, field = 0;
    uint8_t pitch = 60;
  } dx_;
  void toggleDxMute_();
  void handleDxEditor_(const UIEvent& event);
  void drawDxEditor_();
  bool liveControlVisible_{false};
  bool liveControlWasPlaying_{false};
  uint32_t liveControlStopCount_{0};
  bool liveSp12_{false};
  bool liveTiltHeld_{false};
  uint16_t liveHeldDigits_{0};
  uint8_t liveHeldPunches_{0};
  uint8_t liveMacroFocus_{0};
  GroovePuterPerformance::LiveControlMix liveMix_;
  GroovePuterPerformance::LiveControlMacros liveMacros_;
  GroovePuterPerformance::Macros::State liveMacroBase_{};
  void openLiveControl_();
  bool handleLiveControl_(const UIEvent& event);
  void applyLiveControl_();
  void drawLiveControl_();


  bool defer_frame_ = false;
  uint32_t resume_frame_at_ = 0;
  int retry_page_ = -1;
  uint32_t retry_page_at_ = 0;
  AudioGuard audio_guard_;
  IAudioRecorder* audio_recorder_ = nullptr;
  std::vector<std::unique_ptr<IPage>> pages_;
  UI::UiViewContinuityState ui_view_continuity_{};
  std::unique_ptr<IPage> help_page_;  // Separate help page for 'h' key
  Container mute_buttons_container_;
  bool mute_buttons_initialized_ = false;
  Container page_hint_container_;
  bool page_hint_initialized_ = false;
  
  // Cassette skin wrapper
  std::unique_ptr<CassetteSkin> skin_;
  HeaderState buildHeaderState() const;
  FooterState buildFooterState() const;
  
  void showToast(const char* msg, int durationMs = 1500);
  void updateCyclePulse_();
  void handlePaging_();
  void captureUiSession_();
  void scheduleUiSessionSave_();
  void servicePersistence_();

private:
  char toastMsg_[32] = {0};
  unsigned long toastEndTime_ = 0;
  void drawToast();
  uint32_t last_cycle_pulse_counter_ = 0;
  unsigned long cycle_pulse_until_ms_ = 0;
  unsigned long reset_pending_until_ms_ = 0;  // Ctrl+Alt+Bksp confirm window
  VisualStyle applied_visual_style_ = VisualStyle::MINIMAL;
  bool visual_style_initialized_ = false;
  GroovePuterState::UiSessionState ui_session_{};
  bool ui_session_loaded_ = false;
  bool ui_session_save_pending_ = false;
  unsigned long ui_session_save_due_ms_ = 0;
  uint32_t observed_scene_revision_ = 0;
  bool recovery_save_pending_ = false;
  bool recovery_failure_shown_ = false;
  unsigned long recovery_save_due_ms_ = 0;
  bool boot_seqtrak_checked_ = false;
};
