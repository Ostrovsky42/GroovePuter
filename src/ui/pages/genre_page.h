#pragma once

#include <cstdint>
#include <string>
#include <utility>

#include "../ui_core.h"
#include "../selection_popup.h"
#include "../ui_view_continuity.h"
#include "src/dsp/miniacid_engine.h"
#include "src/generation/composition/rhythm_selection.h"
#include "src/generation/tonal/scale_catalog.h"
#include "src/midi/genre_sound_preset.h"
#include "src/state/scene_revision.h"

class GenrePage : public IPage {
 public:
  GenrePage(IGfx& gfx, MiniAcid& mini_acid, AudioGuard audio_guard);

  void draw(IGfx& gfx) override;
  bool handleEvent(UIEvent& ui_event) override;
  const std::string& getTitle() const override { return title_; }
  void setVisualStyle(VisualStyle style) override { style_ = style; }
  void onEnter(int context) override;
  void onExit() override;
  bool recordTrackMute() override;

 private:
  void discardDraft();
  bool generateDraft();
  void setBarRecipe(GenreRecipeId recipe);
  void changeBarField(int delta);
  bool rollDraft(int bar);
  void drawTakeGrid(IGfx& gfx);
  bool handleTakeGridEvent(UIEvent& event);

  enum class FocusRow : uint8_t {
    Genre = 0,
    Variant,
    Rhythm,
    Depth,
    Key,
    Apply,
  };

  // GENRE 1/3 and GEN 2/3 share this page; Tab steps GENRE -> GEN -> FEEL.
  enum class Panel : uint8_t {
    Genre = 0,
    Gen,
  };

  enum class GenRow : uint8_t {
    Target = 0,
    Drums,
    Length,
    Lively,
    Notes,
  };

  enum class ApplyMode : uint8_t {
    ProfileOnly = 0,
    Regenerate,
    RegenerateTempo,
  };

  void captureViewContinuity(UI::UiViewContinuityState& state) const override {
    state.genreFocus = static_cast<uint8_t>(focus_);
  }

  void restoreViewContinuity(const UI::UiViewContinuityState& state) override {
    uint8_t focus = state.genreFocus;
    if (focus > static_cast<uint8_t>(FocusRow::Apply)) focus = 0;
    focus_ = static_cast<FocusRow>(focus);
  }

  void updateFromEngine();
  // HARMONY follows the scene: re-read on enter (force) and whenever the scene was
  // replaced under the page (PROJECT RESET, new project, project load), told by
  // SceneManager::replaceGeneration(). Otherwise an unapplied choice stays, also when
  // the page's own G/APPLY wrote the GRAPH->LEGACY fallback into the scene.
  void syncHarmonyFromScene(bool force);
  void moveFocus(int delta);
  void shiftGenre(int delta);
  void cycleRecipeSelection(int delta);
  void cycleRhythmSelection(int delta);
  bool normalizePendingRhythm(bool notify);
  void cycleApplyMode(int delta);
  void applyCurrent(bool forceRegenerate = false);
  // H8: SOUND send on ENTER (SEQTRAK profile): one controller step per frame.
  void startSoundSend();
  GenreSound::SoundSender soundSender_;
  void applyPreset(int index);
  void applyPendingProfile();
  bool generateFromG();
  static bool hasSoundPreset(const GenreSettings& selected);
  void publishEnterHint(const GenreSettings& selected) const;
  void drawProfile(IGfx& gfx);
  void drawTakeSettings(IGfx& gfx);
  void drawGenPanel(IGfx& gfx);
  bool handleGenPanelNav(int nav);
  void openRecipePopup();
  void openScalePopup();
  void openHarmonyPopup();
  bool setProjectKey(uint8_t root, uint8_t scale);
  bool cycleProjectKeyRoot(int direction = 1);
  bool handleSelectionPopup(UIEvent& event);

  ApplyMode currentApplyMode() const;
  const char* applyModeName() const;
  GenreSettings pendingSettings() const;

  template <typename F>
  void withAudioGuard(F&& fn) {
    if (audio_guard_) audio_guard_(std::forward<F>(fn));
    else fn();
  }

  MiniAcid& mini_acid_;
  AudioGuard audio_guard_;
  VisualStyle style_ = VisualStyle::MINIMAL;
  FocusRow focus_ = FocusRow::Genre;
  Panel panel_ = Panel::Genre;
  GenRow gen_focus_ = GenRow::Target;
  int genre_index_ = 0;
  int recipeIndex_ = 0;
  int presetCursor_ = -1;
  GroovePuterRhythm::RhythmSelectionMode rhythmMode_ =
      GroovePuterRhythm::RhythmSelectionMode::Auto;
  GroovePuterRhythm::RhythmArchetypeId rhythmArchetypeId_ =
      GroovePuterRhythm::kNoArchetypeId;
  uint8_t pendingHarmonyStrategy_ = 0;
  uint8_t sceneGeneration_ = 0;  // SceneManager::replaceGeneration() at the last sync
  bool rhythmFallbackPending_ = false;
  enum class PopupKind : uint8_t { None = 0, Recipe, Scale, Harmony };
  PopupKind popupKind_{PopupKind::None};
  UI::SelectionPopup selectionPopup_;
  static constexpr uint8_t kMaxPopupItems = 32;
  const char* recipePopupLabels_[kMaxPopupItems]{};
  GenreRecipeId recipePopupRecipes_[kMaxPopupItems]{};
  uint8_t recipePopupCount_{0};
  const char* scalePopupLabels_[GroovePuterRhythm::kScaleTypeCount]{};
  const char* harmonyPopupLabels_[3]{};
  uint8_t harmonyPopupValues_[3]{};
  uint8_t harmonyPopupCount_{0};
  std::string title_ = "GENRE";
};
