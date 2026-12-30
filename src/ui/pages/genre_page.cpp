#include "genre_page.h"
#include "take_grid.h"

#include "src/midi/midi_device_capabilities.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "genre_action_text.h"
#include "../double_text.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

#include "../axis_page_palette.h"
#include "../arrangement_style.h"
#include "../genre_tempo_text.h"
#include "../project_key.h"
#include "src/generation/migration/genre_harmony_selection.h"
#include "../layout_manager.h"
#include "../ui_common.h"
#include "../ui_input.h"
#include "../workflow_mode.h"
#include "../../generation/composition/generation_profile.h"
#include "../../generation/migration/quantized_generation_commit.h"
#include "../../generation/migration/strong_rhythm_live_bridge.h"
#include "src/state/generation_request_state.h"
#include "../../state/generation_shape_state.h"
#include "../../state/phrase_generation_request_state.h"
#include "synth_sequencer_page.h"
#include "../../state/scene_revision.h"
#include "../../generation/harmony/phrase_graph_route_builder.h"

namespace {
int wrapIndex(int value, int count) {
  if (count <= 0) return 0;
  while (value < 0) value += count;
  while (value >= count) value -= count;
  return value;
}

GenerativeMode sceneGenerativeMode(const GenreSettings& settings) {
  return static_cast<GenerativeMode>(
      std::clamp(static_cast<int>(settings.generativeMode), 0,
                 kGenerativeModeCount - 1));
}

GenreRecipeId sceneRecipe(const GenreSettings& settings) {
  return settings.recipe < GenreCatalog::recipeCount()
             ? static_cast<GenreRecipeId>(settings.recipe)
             : kBaseRecipeId;
}

GenreRecipeId normalizeRecipeForGenre(GenerativeMode genre,
                                      GenreRecipeId recipe) {
  return GroovePuterRhythm::isRecipeAvailable(genre, recipe)
             ? recipe
             : kBaseRecipeId;
}

// The RECIPE list as the page shows it: the genre-lab recipes first, then the others, each group in
// catalog order.
bool listedRecipeAt(GenerativeMode genre, uint8_t position, GenreRecipeId& out) {
  const uint8_t count = GroovePuterRhythm::availableRecipeCount(genre);
  for (const bool first : {true, false}) {
    for (uint8_t index = 0; index < count; ++index) {
      GenreRecipeId candidate = kBaseRecipeId;
      if (!GroovePuterRhythm::availableRecipeAt(genre, index, candidate) ||
          GenreCatalog::recipeListedFirst(candidate) != first) {
        continue;
      }
      if (position-- == 0) {
        out = candidate;
        return true;
      }
    }
  }
  return false;
}

int recipeChoiceIndex(GenerativeMode genre, GenreRecipeId recipe) {
  const uint8_t count = GroovePuterRhythm::availableRecipeCount(genre);
  for (uint8_t index = 0; index < count; ++index) {
    GenreRecipeId candidate = kBaseRecipeId;
    if (listedRecipeAt(genre, index, candidate) &&
        candidate == recipe) {
      return static_cast<int>(index);
    }
  }
  return 0;
}

const char* linkStateShort(MiniAcid& mini_acid) {
  const GenreSettings& settings = mini_acid.sceneManager().currentScene().genre;
  const GrooveboxMode mapped = GenreCatalog::grooveboxModeForRecipe(
      sceneRecipe(settings), sceneGenerativeMode(settings));
  return mapped == mini_acid.grooveboxMode() ? "GENRE" : "OVERRIDE";
}

GroovePuterHarmony::PhraseGraphRouteBuildStatus graphCapabilityFor(
    const GenreSettings& source, uint8_t scaleId) {
  GenreSettings graphSettings = source;
  graphSettings.harmonicStrategy = static_cast<uint8_t>(
      GroovePuterHarmony::HarmonicStrategy::Graph);
  if (GroovePuterRhythm::selectStrongRhythmRoute(graphSettings) ==
      GroovePuterRhythm::StrongRhythmRoute::Legacy) {
    return GroovePuterHarmony::PhraseGraphRouteBuildStatus::UnsupportedGenre;
  }
  return GroovePuterHarmony::graphRouteCapability(graphSettings, scaleId);
}

}  // namespace

GenrePage::GenrePage(IGfx& gfx, MiniAcid& mini_acid, AudioGuard audio_guard)
    : mini_acid_(mini_acid), audio_guard_(audio_guard) {
  (void)gfx;
  style_ = UI::currentStyle;
  updateFromEngine();
}

void GenrePage::openRecipePopup() {
  const int bar = TakeUi::grid.scopedBar();
  const auto& draft = TakeUi::grid.take_session_;
  const auto local = bar < 0 ? pendingSettings()
      : GeneratedPhraseSong::TakeRerollDetail::barGenre(draft.recipe.genre, draft.bars[bar]);
  const auto genre = static_cast<GenerativeMode>(local.generativeMode);
  recipePopupCount_ = GroovePuterRhythm::availableRecipeCount(genre);
  if (recipePopupCount_ == 0 || recipePopupCount_ > kMaxPopupItems) return;
  for (uint8_t i = 0; i < recipePopupCount_; ++i) {
    GenreRecipeId recipe = kBaseRecipeId;
    if (!listedRecipeAt(genre, i, recipe)) {
      recipePopupCount_ = i;
      break;
    }
    recipePopupRecipes_[i] = recipe;
    recipePopupLabels_[i] = GenreCatalog::recipeName(recipe);
  }
  const GenreRecipeId current = local.recipe;
  const int selected = recipeChoiceIndex(genre, current);
  if (selected < 0 || selected >= recipePopupCount_ ||
      !selectionPopup_.open("RECIPE SELECT", recipePopupCount_,
                            static_cast<uint8_t>(selected))) {
    return;
  }
  popupKind_ = PopupKind::Recipe;
}

void GenrePage::openScalePopup() {
  static constexpr const char* kScaleNames[] = {
      "NATURAL MINOR", "MAJOR", "DORIAN", "PHRYGIAN", "LYDIAN",
      "MIXOLYDIAN", "LOCRIAN", "PENTATONIC MAJOR",
      "PENTATONIC MINOR", "CHROMATIC"};
  static_assert(sizeof(kScaleNames) / sizeof(kScaleNames[0]) ==
                GroovePuterRhythm::kScaleTypeCount);
  for (uint8_t i = 0; i < GroovePuterRhythm::kScaleTypeCount; ++i) {
    scalePopupLabels_[i] = kScaleNames[i];
  }
  const auto& project = mini_acid_.sceneManager().currentScene().generatorParams;
  const uint8_t selected = static_cast<uint8_t>(project.scale);
  if (selectionPopup_.open("SCALE SELECT", GroovePuterRhythm::kScaleTypeCount,
                           selected < GroovePuterRhythm::kScaleTypeCount ? selected : 0)) {
    popupKind_ = PopupKind::Scale;
  }
}

void GenrePage::openHarmonyPopup() {
  harmonyPopupCount_ = 0;
  const uint8_t choices[] = {0, 2, 1}; // LEGACY, AUTO, explicit GRAPH
  const char* labels[] = {"LEGACY", "AUTO", "GRAPH"};
  const auto& project = mini_acid_.sceneManager().currentScene().generatorParams;
  for (uint8_t i = 0; i < 3; ++i) {
    if (choices[i] == 1 &&
        graphCapabilityFor(pendingSettings(), static_cast<uint8_t>(project.scale)) !=
            GroovePuterHarmony::PhraseGraphRouteBuildStatus::Ready) {
      continue;
    }
    harmonyPopupValues_[harmonyPopupCount_] = choices[i];
    harmonyPopupLabels_[harmonyPopupCount_] = labels[i];
    ++harmonyPopupCount_;
  }
  uint8_t selected = 0;
  for (uint8_t i = 0; i < harmonyPopupCount_; ++i) {
    if (harmonyPopupValues_[i] == pendingHarmonyStrategy_) {
      selected = i;
      break;
    }
  }
  if (harmonyPopupCount_ > 0 && selectionPopup_.open(
          "HARMONY SELECT", harmonyPopupCount_, selected)) {
    popupKind_ = PopupKind::Harmony;
  }
}

bool GenrePage::handleSelectionPopup(UIEvent& event) {
  if (!selectionPopup_.isOpen()) return false;
  const UI::SelectionPopupResult result = selectionPopup_.handleEvent(event);
  if (result == UI::SelectionPopupResult::Confirmed) {
    const uint8_t selected = selectionPopup_.selectedIndex();
    if (popupKind_ == PopupKind::Recipe && selected < recipePopupCount_) {
      if (TakeUi::grid.scopedBar() >= 0) setBarRecipe(recipePopupRecipes_[selected]);
      else {
        recipeIndex_ = static_cast<int>(recipePopupRecipes_[selected]);
        normalizePendingRhythm(true);
      }
    } else if (popupKind_ == PopupKind::Scale &&
               selected < GroovePuterRhythm::kScaleTypeCount) {
      setProjectKey(mini_acid_.sceneManager().currentScene().generatorParams.scaleRoot, selected);
    } else if (popupKind_ == PopupKind::Harmony && selected < harmonyPopupCount_) {
      pendingHarmonyStrategy_ = harmonyPopupValues_[selected];
      UI::showToast(pendingHarmonyStrategy_ == 2 ? "AUTO ON NEXT PHRASE"
                    : pendingHarmonyStrategy_ == 1 ? "GRAPH ON NEXT PHRASE"
                    : "LEGACY ON NEXT PHRASE", 1100);
    }
    popupKind_ = PopupKind::None;
  } else if (result == UI::SelectionPopupResult::Cancelled) {
    popupKind_ = PopupKind::None;
  }
  return true;
}

bool GenrePage::cycleProjectKeyRoot(int direction) {
  auto& project = mini_acid_.sceneManager().currentScene().generatorParams;
  const uint8_t next = ProjectKey::pitchClass(
      static_cast<int>(project.scaleRoot) + direction);
  return setProjectKey(next, static_cast<uint8_t>(project.scale));
}

bool GenrePage::setProjectKey(uint8_t root, uint8_t scale) {
  auto& project = mini_acid_.sceneManager().currentScene().generatorParams;
  auto& session = TakeUi::grid.take_session_;
  if (session.active) {
    // The key change keeps the transport running: no stop, no start, no MIDI
    // Start or Stop. transposeTakeDraft stages everything before it publishes.
    const auto status = TakeUi::prepareTakeEdit(mini_acid_, [&] {
      return GeneratedPhraseSong::transposeTakeDraft(mini_acid_, session, root, scale,
          [&](auto&& fn) { withAudioGuard(std::forward<decltype(fn)>(fn)); });
    });
    if (status != GeneratedPhraseSong::TakeRerollStatus::Applied) {
      UI::showToast(TakeUi::message(status), 1100);
      return true;
    }
  } else {
    withAudioGuard([&] {
      project.scaleRoot = root;
      project.scale = static_cast<ScaleType>(scale);
    });
    GroovePuterState::markSceneMutated();
  }
  char changedKey[24];
  ProjectKey::format(project.scaleRoot,
      static_cast<ProjectKey::ScaleTypeValue>(project.scale), changedKey,
      sizeof(changedKey));
  UI::showToast(changedKey, 1000);
  return true;
}

GenrePage::ApplyMode GenrePage::currentApplyMode() const {
  const auto& settings = mini_acid_.sceneManager().currentScene().genre;
  if (!settings.regenerateOnApply) return ApplyMode::ProfileOnly;
  if (settings.applyTempoOnApply) return ApplyMode::RegenerateTempo;
  return ApplyMode::Regenerate;
}

const char* GenrePage::applyModeName() const {
  switch (currentApplyMode()) {
    case ApplyMode::ProfileOnly: return "PROFILE ONLY";
    case ApplyMode::Regenerate: return "NEW STEPS";
    case ApplyMode::RegenerateTempo: return "NEW STEPS + TEMPO";
  }
  return "PROFILE ONLY";
}

void GenrePage::moveFocus(int delta) {
  constexpr int kCount = 6;
  focus_ = static_cast<FocusRow>(wrapIndex(static_cast<int>(focus_) + delta, kCount));
}

void GenrePage::shiftGenre(int delta) {
  genre_index_ = wrapIndex(genre_index_ + delta, kGenerativeModeCount);
  // A newly chosen genre starts on the first recipe of its list; the genre of the scene comes back
  // with the recipe it plays.
  const auto genre = static_cast<GenerativeMode>(genre_index_);
  const GenreSettings& active = mini_acid_.sceneManager().currentScene().genre;
  GenreRecipeId recipe = kBaseRecipeId;
  if (sceneGenerativeMode(active) == genre) recipe = sceneRecipe(active);
  else listedRecipeAt(genre, 0, recipe);
  recipeIndex_ = static_cast<int>(normalizeRecipeForGenre(genre, recipe));
  normalizePendingRhythm(true);
}

void GenrePage::cycleRecipeSelection(int delta) {
  const auto genre = static_cast<GenerativeMode>(
      std::clamp(genre_index_, 0, kGenerativeModeCount - 1));
  const uint8_t count = GroovePuterRhythm::availableRecipeCount(genre);
  const GenreRecipeId current = normalizeRecipeForGenre(
      genre, static_cast<GenreRecipeId>(recipeIndex_));
  const int currentIndex = recipeChoiceIndex(genre, current);
  GenreRecipeId next = kBaseRecipeId;
  if (listedRecipeAt(
          genre, static_cast<uint8_t>(wrapIndex(currentIndex + delta, count)),
          next)) {
    recipeIndex_ = static_cast<int>(next);
  }
  normalizePendingRhythm(true);
}

GenreSettings GenrePage::pendingSettings() const {
  GenreSettings settings = mini_acid_.sceneManager().currentScene().genre;
  settings.generativeMode = static_cast<uint8_t>(
      std::clamp(genre_index_, 0, kGenerativeModeCount - 1));
  settings.recipe = static_cast<uint8_t>(normalizeRecipeForGenre(
      static_cast<GenerativeMode>(settings.generativeMode),
      static_cast<GenreRecipeId>(recipeIndex_)));
  settings.morphTarget = 0;
  settings.morphAmount = 0;
  settings.rhythmSelectionMode = static_cast<uint8_t>(rhythmMode_);
  settings.rhythmArchetypeId = rhythmArchetypeId_;
  settings.harmonicAuto = pendingHarmonyStrategy_ == 2;
  settings.harmonicStrategy = pendingHarmonyStrategy_ == 1 ? 1 : 0;
  const auto selection = GroovePuterRhythm::resolveGenreHarmony(settings,
      static_cast<uint8_t>(mini_acid_.sceneManager().currentScene().generatorParams.scale));
  settings = selection.settings;
  if (!settings.harmonicAuto && settings.harmonicStrategy == 1 &&
      selection.graphCapability != GroovePuterHarmony::PhraseGraphRouteBuildStatus::Ready)
    settings.harmonicStrategy = 0; // preserve the existing pending fallback
  return settings;
}

bool GenrePage::normalizePendingRhythm(bool notify) {
  if (rhythmMode_ != GroovePuterRhythm::RhythmSelectionMode::Manual) {
    rhythmArchetypeId_ = GroovePuterRhythm::kNoArchetypeId;
    return false;
  }
  if (GroovePuterRhythm::isRhythmCompatible(
          pendingSettings(), rhythmArchetypeId_)) return false;
  rhythmMode_ = GroovePuterRhythm::RhythmSelectionMode::Auto;
  rhythmArchetypeId_ = GroovePuterRhythm::kNoArchetypeId;
  if (notify) UI::showToast("RHYTHM RESET TO AUTO", 1200);
  return true;
}

void GenrePage::cycleRhythmSelection(int delta) {
  const GenreSettings settings = pendingSettings();
  const uint8_t count = GroovePuterRhythm::compatibleRhythmCount(settings);
  if (count == 0) {
    rhythmMode_ = GroovePuterRhythm::RhythmSelectionMode::Auto;
    rhythmArchetypeId_ = GroovePuterRhythm::kNoArchetypeId;
    return;
  }
  int position = 0;
  if (rhythmMode_ == GroovePuterRhythm::RhythmSelectionMode::Manual) {
    for (uint8_t index = 0; index < count; ++index) {
      if (GroovePuterRhythm::compatibleRhythmId(settings, index) == rhythmArchetypeId_) {
        position = static_cast<int>(index) + 1;
        break;
      }
    }
  }
  position = wrapIndex(position + delta, static_cast<int>(count) + 1);
  if (position == 0) {
    rhythmMode_ = GroovePuterRhythm::RhythmSelectionMode::Auto;
    rhythmArchetypeId_ = GroovePuterRhythm::kNoArchetypeId;
  } else {
    rhythmMode_ = GroovePuterRhythm::RhythmSelectionMode::Manual;
    rhythmArchetypeId_ = GroovePuterRhythm::compatibleRhythmId(
        settings, static_cast<uint8_t>(position - 1));
  }
}

void GenrePage::cycleApplyMode(int delta) {
  const ApplyMode next = static_cast<ApplyMode>(
      wrapIndex(static_cast<int>(currentApplyMode()) + delta, 3));
  auto& settings = mini_acid_.sceneManager().currentScene().genre;
  settings.regenerateOnApply = next != ApplyMode::ProfileOnly;
  settings.applyTempoOnApply = next == ApplyMode::RegenerateTempo;
  if (!TakeUi::grid.take_session_.active) GroovePuterState::markSceneMutated();
}

void GenrePage::applyPreset(int index) {
  if (index < 0 || index >= kGenrePresetCount) return;
  const GenrePreset& preset = kGenrePresets[index];
  genre_index_ = static_cast<int>(preset.generative);
  recipeIndex_ = static_cast<int>(preset.recipe);
  UI::showToast(preset.name, 900);
  applyCurrent();
}

void GenrePage::applyCurrent(bool forceRegenerate) {
  const ApplyMode applyMode = currentApplyMode();
  const bool doRegenerate = forceRegenerate || applyMode != ApplyMode::ProfileOnly;
  const bool doApplyTempo = applyMode == ApplyMode::RegenerateTempo;

  const auto genre = static_cast<GenerativeMode>(genre_index_);
  const auto recipe = normalizeRecipeForGenre(
      genre, static_cast<GenreRecipeId>(recipeIndex_));
  recipeIndex_ = static_cast<int>(recipe);
  normalizePendingRhythm(true);
  const GrooveboxMode nextMode = GenreCatalog::grooveboxModeForRecipe(recipe, genre);
  auto& activeSettings = mini_acid_.sceneManager().currentScene().genre;

  GenreSettings requestedSettings = activeSettings;
  requestedSettings.generativeMode = static_cast<uint8_t>(genre_index_);
  requestedSettings.recipe = static_cast<uint8_t>(recipe);
  requestedSettings.morphTarget = 0;
  requestedSettings.morphAmount = 0;
  requestedSettings.rhythmSelectionMode = static_cast<uint8_t>(rhythmMode_);
  requestedSettings.rhythmArchetypeId = rhythmArchetypeId_;
  requestedSettings.harmonicStrategy = pendingSettings().harmonicStrategy;
  requestedSettings.harmonicAuto = pendingSettings().harmonicAuto;

  const bool changed = doRegenerate || mini_acid_.grooveboxMode() != nextMode ||
      activeSettings.generativeMode != requestedSettings.generativeMode ||
      activeSettings.recipe != requestedSettings.recipe ||
      activeSettings.morphTarget != requestedSettings.morphTarget ||
      activeSettings.morphAmount != requestedSettings.morphAmount ||
      activeSettings.rhythmSelectionMode != requestedSettings.rhythmSelectionMode ||
      activeSettings.rhythmArchetypeId != requestedSettings.rhythmArchetypeId ||
      activeSettings.harmonicStrategy != requestedSettings.harmonicStrategy ||
      activeSettings.harmonicAuto != requestedSettings.harmonicAuto;

  float requestedBpm = mini_acid_.bpm();
  if (doApplyTempo) {
    const GroovePuterRhythm::GenerationProfileView profile =
        GroovePuterRhythm::generationProfileFor(requestedSettings);
    if (profile.corridor.suggestedBpm > 0)
      requestedBpm = static_cast<float>(profile.corridor.suggestedBpm);
  }

  GroovePuterRhythm::QuantizedGenerationResult generationResult =
      GroovePuterRhythm::QuantizedGenerationResult::Failed;

  if (doRegenerate && mini_acid_.isPlaying()) {
    // PLAY preparation is scratch-only and deliberately does not acquire the
    // AudioMutationGate. AudioTask keeps rendering the current bar while the
    // complete next-bar candidate is built and atomically published.
    generationResult = GroovePuterRhythm::regenerateWithQuantizedCommit(
        mini_acid_, requestedSettings, nextMode, doApplyTempo, requestedBpm,
        GroovePuterState::generationKeepsDrums());
  } else {
    withAudioGuard([&]() {
      if (doRegenerate) {
        generationResult = GroovePuterRhythm::regenerateWithQuantizedCommit(
            mini_acid_, requestedSettings, nextMode, doApplyTempo, requestedBpm,
            GroovePuterState::generationKeepsDrums());
        return;
      }
      activeSettings = requestedSettings;
      mini_acid_.setGrooveboxMode(nextMode);
    });
  }

  if (changed && !doRegenerate) GroovePuterState::markSceneMutated();

  const char* resultLabel = applyModeName();
  if (doRegenerate) {
    switch (generationResult) {
      case GroovePuterRhythm::QuantizedGenerationResult::PendingNextBar:
        resultLabel = "STEPS -> NEXT BAR";
        break;
      case GroovePuterRhythm::QuantizedGenerationResult::CommittedNow:
        resultLabel = "NEW STEPS";
        break;
      case GroovePuterRhythm::QuantizedGenerationResult::AttemptUnavailable:
        resultLabel = "STEPS LIMIT";
        break;
      case GroovePuterRhythm::QuantizedGenerationResult::Busy:
        resultLabel = "STEPS BUSY";
        break;
      case GroovePuterRhythm::QuantizedGenerationResult::Failed:
      default:
        resultLabel = "STEPS FAILED";
        break;
    }
  }

  if (!doRegenerate ||
      generationResult == GroovePuterRhythm::QuantizedGenerationResult::CommittedNow ||
      generationResult == GroovePuterRhythm::QuantizedGenerationResult::PendingNextBar) {
    pendingHarmonyStrategy_ = requestedSettings.harmonicAuto ? 2 : requestedSettings.harmonicStrategy;
  }

  char toast[96];
  std::snprintf(toast, sizeof(toast), "%s / %s: %s",
                GenreCatalog::generativeModeName(genre),
                GenreCatalog::recipeName(recipe), resultLabel);
  UI::showToast(toast, 1600);
}

void GenrePage::updateFromEngine() {
  const GenreSettings& settings = mini_acid_.sceneManager().currentScene().genre;
  const GenerativeMode genre = sceneGenerativeMode(settings);
  genre_index_ = static_cast<int>(genre);
  recipeIndex_ = static_cast<int>(normalizeRecipeForGenre(genre, sceneRecipe(settings)));
  syncHarmonyFromScene(true);
  rhythmMode_ = settings.rhythmSelectionMode == static_cast<uint8_t>(
                    GroovePuterRhythm::RhythmSelectionMode::Manual)
                    ? GroovePuterRhythm::RhythmSelectionMode::Manual
                    : GroovePuterRhythm::RhythmSelectionMode::Auto;
  rhythmArchetypeId_ = settings.rhythmArchetypeId;
  rhythmFallbackPending_ = normalizePendingRhythm(false);
}

void GenrePage::syncHarmonyFromScene(bool force) {
  const uint8_t generation = SceneManager::replaceGeneration();
  if (!force && generation == sceneGeneration_) return;
  sceneGeneration_ = generation;
  const GenreSettings& settings = mini_acid_.sceneManager().currentScene().genre;
  pendingHarmonyStrategy_ = settings.harmonicAuto ? 2 : (settings.harmonicStrategy == 1 ? 1 : 0);
}

// GENRE/RECIPE stay pending across pages on purpose (see onExit); HARMONY does not.
void GenrePage::onEnter(int context) {
  syncHarmonyFromScene(true);
  auto& ui = TakeUi::grid;
  const bool jam = context >= TakeUi::kJamContext &&
                   context < TakeUi::kJamContext + Song::kMaxPositions;
  if (jam) context = context - TakeUi::kJamContext + 1;
  if (!ui.take_session_.active) {
    ui.fromSong = context > 0 && context <= Song::kMaxPositions;
    if (ui.fromSong) {
      ui.row = context - 1;
      GroovePuterState::selectTakeTarget();
      panel_ = Panel::Genre;
      focus_ = FocusRow::Genre;
      if (jam) {
        generateDraft();
        if (ui.take_session_.active) {
          ui.jam = true;
          withAudioGuard([&] { mini_acid_.start(); });
        }
        return;
      }
    }
  }
  if (TakeUi::grid.take_session_.active) {
    const auto& pending = TakeUi::grid.pending;
    genre_index_ = pending.generativeMode;
    recipeIndex_ = pending.recipe;
    pendingHarmonyStrategy_ = pending.harmonicAuto ? 2 : pending.harmonicStrategy;
    rhythmMode_ = static_cast<GroovePuterRhythm::RhythmSelectionMode>(pending.rhythmSelectionMode);
    rhythmArchetypeId_ = pending.rhythmArchetypeId;
  }
}

// Leaving with a GENRE/RECIPE choice that was never applied: every other page
// generates in the active genre, so say which one that is. Nothing is applied
// or discarded here; the choice stays pending on this page. An unapplied HARMONY
// choice is dropped (onEnter re-reads the scene), so it is named too.
void GenrePage::onExit() {
  if (TakeUi::grid.placing) return;
  if (TakeUi::grid.take_session_.active) { discardDraft(); return; }
  const GenreSettings& active = mini_acid_.sceneManager().currentScene().genre;
  const GenreSettings pending = pendingSettings();
  if (active.generativeMode == pending.generativeMode &&
      active.recipe == pending.recipe) {
    const auto strategy = [](const GenreSettings& settings) -> uint8_t {
      return settings.harmonicAuto ? 2 : (settings.harmonicStrategy == 1 ? 1 : 0);
    };
    static constexpr const char* kHarmonyNames[] = {"LEGACY", "GRAPH", "AUTO"};
    const uint8_t shown = strategy(pending);
    const uint8_t current = strategy(active);
    if (shown != current) {
      char toast[48];
      std::snprintf(toast, sizeof(toast), "H:%s NOT APPLIED: STILL %s",
                    kHarmonyNames[shown], kHarmonyNames[current]);
      UI::showToast(toast, 1600);
    }
    return;
  }
  char selected[20];
  char current[20];
  GenreTempoText::upperGenreName(pending, selected, sizeof(selected));
  GenreTempoText::upperGenreName(active, current, sizeof(current));
  char toast[64];
  if (active.generativeMode == pending.generativeMode) {
    std::snprintf(toast, sizeof(toast), "RECIPE NOT APPLIED: STILL %s",
                  GenreCatalog::recipeName(sceneRecipe(active)));
  } else {
    std::snprintf(toast, sizeof(toast), "%s NOT APPLIED: STILL %s", selected, current);
  }
  UI::showToast(toast, 1600);
}

// The pending GENRE/RECIPE/RHYTHM choice, without new steps: a Melody from G
// must follow what the page shows.
void GenrePage::applyPendingProfile() {
  const auto genre = static_cast<GenerativeMode>(genre_index_);
  const auto recipe = normalizeRecipeForGenre(
      genre, static_cast<GenreRecipeId>(recipeIndex_));
  recipeIndex_ = static_cast<int>(recipe);
  normalizePendingRhythm(true);
  const GenreSettings requested = pendingSettings();
  const GrooveboxMode nextMode = GenreCatalog::grooveboxModeForRecipe(recipe, genre);
  auto& active = mini_acid_.sceneManager().currentScene().genre;
  if (active.generativeMode == requested.generativeMode &&
      active.recipe == requested.recipe &&
      active.rhythmSelectionMode == requested.rhythmSelectionMode &&
      active.rhythmArchetypeId == requested.rhythmArchetypeId &&
      active.harmonicStrategy == requested.harmonicStrategy &&
      active.harmonicAuto == requested.harmonicAuto &&
      mini_acid_.grooveboxMode() == nextMode) {
    return;
  }
  withAudioGuard([&]() {
    active = requested;
    mini_acid_.setGrooveboxMode(nextMode);
  });
  if (!TakeUi::grid.take_session_.active) GroovePuterState::markSceneMutated();
}

#include "genre_page_take.inc"

bool GenrePage::generateFromG() {
  if (GroovePuterState::generationTarget() == GroovePuterState::GenerationTarget::Take)
    return generateDraft();
  if (GroovePuterState::generationTarget() ==
      GroovePuterState::GenerationTarget::Melody) {
    applyPendingProfile();
    return SynthSequencerPage::generateMelodyFor(
        mini_acid_, audio_guard_, GroovePuterState::melodyTargetVoice());
  }
  applyCurrent(true);
  return true;
}

bool GenrePage::handleGenPanelNav(int nav) {
  if (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN) {
    gen_focus_ = static_cast<GenRow>(
        wrapIndex(static_cast<int>(gen_focus_) + (nav == GROOVEPUTER_UP ? -1 : 1), 5));
    return true;
  }
  if (nav != GROOVEPUTER_LEFT && nav != GROOVEPUTER_RIGHT) return false;
  const int delta = nav == GROOVEPUTER_RIGHT ? 1 : -1;
  if (GroovePuterState::generationTarget() == GroovePuterState::GenerationTarget::Take &&
      gen_focus_ != GenRow::Target && gen_focus_ != GenRow::Lively) return true;
  switch (gen_focus_) {
    case GenRow::Target:
      if (TakeUi::grid.take_session_.active) UI::showToast("FINISH DRAFT FIRST", 900);
      else (void)GroovePuterState::cycleGenerationTarget(delta);
      break;
    case GenRow::Drums:
      if (GroovePuterState::generationTarget() ==
          GroovePuterState::GenerationTarget::Melody) {
        UI::showToast("MELODY KEEPS DRUMS", 900);
      } else {
        (void)GroovePuterState::toggleGenerationKeepsDrums();
      }
      break;
    case GenRow::Length: (void)GroovePuterState::cycleRequestedPhraseBars(delta); break;
    case GenRow::Lively: (void)GroovePuterState::cycleGenerationLiveliness(delta); break;
    case GenRow::Notes: (void)GroovePuterState::cycleGenerationNoteLength(delta); break;
  }
  return true;
}

void GenrePage::drawGenPanel(IGfx& gfx) {
  UI::publishPanel(UI::Panel::Gen);
  const AxisUI::Palette palette = AxisUI::paletteFor(style_);
  const IGfxColor axisColor = palette.genre;
  UI::drawStandardHeader(gfx, mini_acid_, "GENRE");
  LayoutManager::clearContent(gfx);
  const int x = Layout::COL_1;
  const int width = Layout::CONTENT.w - Layout::CONTENT_PAD_X * 2;
  AxisUI::drawAxisTag(gfx, x, LayoutManager::lineY(0), "GEN 2/3",
                      "HOW G GENERATES", axisColor, palette);

  const bool take = GroovePuterState::generationTarget() == GroovePuterState::GenerationTarget::Take;
  const bool melody = GroovePuterState::generationTarget() ==
                      GroovePuterState::GenerationTarget::Melody;
  const char synth = static_cast<char>('A' + GroovePuterState::melodyTargetVoice());
  const unsigned bars = GroovePuterState::requestedPhraseBars();
  char value[48];
  if (take)
    std::snprintf(value, sizeof(value), "TAKE");
  else if (melody) std::snprintf(value, sizeof(value), "MELODY %c", synth);
  else std::snprintf(value, sizeof(value), "STEPS");
  AxisUI::drawValueRow(gfx, x, LayoutManager::lineY(1), width, "TARGET", value,
                       gen_focus_ == GenRow::Target, axisColor, palette);
  const bool keepDrums = melody || GroovePuterState::generationKeepsDrums();
  AxisUI::drawValueRow(gfx, x, LayoutManager::lineY(2), width, "DRUMS",
                       take ? "GRID" : melody ? "KEEP (MELODY)" : keepDrums ? "KEEP" : "NEW",
                       gen_focus_ == GenRow::Drums, axisColor, palette);
  std::snprintf(value, sizeof(value), "%u BAR%s%s", bars, bars == 1 ? "" : "S",
                melody ? " REQUEST" : " (MELODY)");
  AxisUI::drawValueRow(gfx, x, LayoutManager::lineY(3), width, "LENGTH", take ? "4 BARS" : value,
                       gen_focus_ == GenRow::Length, axisColor, palette);
  AxisUI::drawValueRow(gfx, x, LayoutManager::lineY(4), width, "LIVELY",
                       GroovePuterState::generationLivelinessName(
                           GroovePuterState::generationLiveliness()),
                       gen_focus_ == GenRow::Lively, axisColor, palette);
  AxisUI::drawValueRow(gfx, x, LayoutManager::lineY(5), width, "NOTES",
                       take ? "-" : GroovePuterState::generationNoteLengthName(
                           GroovePuterState::generationNoteLength()),
                       gen_focus_ == GenRow::Notes, axisColor, palette);

  if (TakeUi::grid.settings) {
    std::snprintf(value, sizeof(value), "G: REROLL OPEN   ESC: GRID");
  } else {
    const auto selected = pendingSettings();
    const unsigned bpm = currentApplyMode() == ApplyMode::RegenerateTempo
        ? GenreTempoText::infoFor(selected, mini_acid_.bpm()).suggestedBpm : 0;
    std::snprintf(value, sizeof(value), "G: ");
    GenreActionText::formatAction(mini_acid_, bpm, value + 3, sizeof(value) - 3);
    if (GroovePuterRhythm::hasPendingQuantizedGeneration(mini_acid_))
      UI::publishShellInfo("QUEUED  NEXT BAR");
    else
      publishEnterHint(selected);
  }
  gfx.setTextColor(palette.text);
  gfx.drawText(x + 2, LayoutManager::lineY(6) + 1, value);
  UI::drawStandardFooter(gfx, TakeUi::grid.settings ? "TAB GENRE  ESC GRID" : "[TAB]FEEL U/D:FIELD L/R:CHANGE", "G:GENERATE");
}

void GenrePage::startSoundSend() {
  const auto profile = GroovePuterMidi::midiDeviceProfileRuntime().profile();
  if (!GroovePuterMidi::midiDeviceCapabilitiesForProfile(profile)
           .supportsStandardSoundPresets) {
    UI::showToast("SOUND: OFF FOR PROFILE", 1400);
    return;
  }
  const auto* preset = GenreSound::presetFor(static_cast<uint8_t>(genre_index_));
  if (preset == nullptr || !soundSender_.start(static_cast<uint8_t>(genre_index_), GroovePuterMidi::gCutoffControl)) {
    UI::showToast("SOUND: NO PRESET", 1200);
    return;
  }
  char message[48];
  std::snprintf(message, sizeof(message), "SOUND: %s", preset->name);
  UI::showToast(message, 1200);
}

void GenrePage::draw(IGfx& gfx) {
  if (TakeUi::grid.take_session_.active && !TakeUi::grid.settings) {
    UI::drawStandardHeader(gfx, mini_acid_, "GENRE");
    drawTakeGrid(gfx);
    return;
  }
  syncHarmonyFromScene(false);
  soundSender_.pump(GroovePuterMidi::gCutoffControl);  // one step per frame, after confirmation
  if (rhythmFallbackPending_) {
    UI::showToast("RHYTHM RESET TO AUTO", 1200);
    rhythmFallbackPending_ = false;
  }
  if (panel_ == Panel::Gen) {
    drawGenPanel(gfx);
    return;
  }
  UI::publishPanel(UI::Panel::Genre);
  if (TakeUi::grid.settings) drawTakeSettings(gfx);
  else drawProfile(gfx);
  if (popupKind_ == PopupKind::Recipe) {
    selectionPopup_.draw(gfx, recipePopupLabels_);
  } else if (popupKind_ == PopupKind::Scale) {
    selectionPopup_.draw(gfx, scalePopupLabels_);
  } else if (popupKind_ == PopupKind::Harmony) {
    selectionPopup_.draw(gfx, harmonyPopupLabels_);
  }
}

void GenrePage::drawProfile(IGfx& gfx) {
  using namespace GroovePuterState;
  const auto palette = AxisUI::paletteFor(style_);
  const auto& scene = mini_acid_.sceneManager().currentScene();
  const GenreSettings& active = scene.genre;
  const GenreSettings selected = pendingSettings();
  const auto genre = sceneGenerativeMode(selected);
  const auto recipe = sceneRecipe(selected);
  const auto tempo = GenreTempoText::infoFor(selected, mini_acid_.bpm());
  const bool outside = GenreTempoText::outside(tempo);
  const bool manual = selected.rhythmSelectionMode ==
      static_cast<uint8_t>(GroovePuterRhythm::RhythmSelectionMode::Manual);
  const bool changedGenre = genre != sceneGenerativeMode(active);
  const bool changedRecipe = recipe != sceneRecipe(active);
  const bool changedRhythm = selected.rhythmSelectionMode != active.rhythmSelectionMode ||
      (manual && selected.rhythmArchetypeId != active.rhythmArchetypeId);
  const bool changedHarmony = selected.harmonicAuto != active.harmonicAuto ||
      (!selected.harmonicAuto && selected.harmonicStrategy != active.harmonicStrategy);
  const bool editing = changedGenre || changedRecipe || changedRhythm || changedHarmony;
  const bool queued = GroovePuterRhythm::hasPendingQuantizedGeneration(mini_acid_);
  const auto mode = currentApplyMode();
  const bool plusTempo = mode == ApplyMode::RegenerateTempo && tempo.suggestedBpm;
  const bool keep = generationKeepsDrums();

  UI::drawStandardHeader(gfx, mini_acid_, "GENRE 1/3");
  LayoutManager::clearContent(gfx);
  gfx.setFont(GfxFont::kFont5x7);
  constexpr int x = Layout::COL_1;
  constexpr int width = Layout::CONTENT.w - 2 * Layout::CONTENT_PAD_X;
  constexpr int right = x + width - 4;
  constexpr int valueX = x + 64;
  constexpr int top = Layout::CONTENT.y;
  constexpr int actionY = Layout::PERFORMANCE_HUD.y - 11;
  auto text = [&](int left, int y, const char* message, IGfxColor color) {
    gfx.setTextColor(color);
    gfx.drawText(left, y, message);
  };
  auto hint = [&](int y, const char* message, IGfxColor color) {
    text(right - gfx.textWidth(message), y, message, color);
  };

  // A large title and a clamped position within the selected tempo corridor.
  const bool first = focus_ == FocusRow::Genre;
  const auto titleColor = first ? palette.background : palette.genre;
  const auto bpmColor = first ? palette.background : outside ? palette.warning : palette.text;
  gfx.fillRect(x, top, width, 20, first ? palette.genre : palette.selected);
  if (first) text(x + 3, top + 6, ">", titleColor);
  char name[24], value[72];
  GenreTempoText::upperGenreName(selected, name, sizeof(name));
  UI::drawDoubleText(gfx, x + 13, top + 3, name, titleColor);
  if (changedGenre)
    text(x + 13 + 2 * gfx.textWidth(name), top + 6, "*", first ? titleColor : palette.warning);
  if (tempo.fit != GenreTempoText::Fit::Unknown) {
    std::snprintf(value, sizeof(value), "%s%u-%u BPM", outside ? "! " : "",
                  unsigned(tempo.bpmMin), unsigned(tempo.bpmMax));
    hint(top + 3, value, bpmColor);
    const int span = std::max(1, int(tempo.bpmMax) - int(tempo.bpmMin));
    const int offset = std::clamp(tempo.bpm - tempo.bpmMin, 0, span);
    gfx.fillRect(right - 72, top + 14, 72, 1, first ? titleColor : palette.muted);
    gfx.fillRect(right - 72 + 70 * offset / span, top + 12, 2, 5, bpmColor);
  }

  auto row = [&](FocusRow field, const char* label, const char* fieldValue,
                 bool changed, const char* detail) {
    const int y = top + 12 + static_cast<int>(field) * Layout::LINE_HEIGHT;
    const bool focused = focus_ == field;
    const auto labelColor = focused ? palette.background : palette.muted;
    if (focused) {
      gfx.fillRect(x, y - 2, width, Layout::LINE_HEIGHT, palette.genre);
      text(x + 3, y, ">", labelColor);
    }
    const auto color = focused ? palette.background : changed ? palette.warning : palette.text;
    if (changed) text(valueX - 8, y, "*", color);
    text(x + 13, y, label, labelColor);
    if (*fieldValue) text(valueX, y, fieldValue, color);
    const int used = field == FocusRow::Depth ? 59 : gfx.textWidth(fieldValue);
    if (*detail && valueX + used + 5 <= right - gfx.textWidth(detail))
      hint(y, detail, labelColor);
    return y;
  };
  row(FocusRow::Variant, "RECIPE", GenreCatalog::recipeName(recipe), changedRecipe,
      focus_ == FocusRow::Variant ? "ENT LIST" : editing ? "* EDIT" : "SCENE");
  const char* rhythm = manual
      ? GroovePuterRhythm::rhythmSelectionName(selected.rhythmArchetypeId) : nullptr;
  row(FocusRow::Rhythm, "RHYTHM", rhythm ? rhythm : "Auto", changedRhythm,
      rhythm ? "MANUAL" : GenreActionText::autoRhythmHint(genre, recipe));
  const int styleY = row(FocusRow::Depth, "STYLE", "", false,
                         GenreActionText::styleHint(genre, recipe));
  const bool focused = focus_ == FocusRow::Depth;
  for (int i = 0; i < 3; ++i) {
    const auto level = static_cast<GroovePuterRhythm::RealizationLevel>(i);
    const bool chosen = level == currentGenerationLevel();
    const int left = valueX + 21 * i;
    if (chosen)
      gfx.fillRect(left - 2, styleY - 2, 17, 11, focused ? palette.background : palette.genre);
    const auto unselected = focused ? palette.background : palette.muted;
    const auto selectedText = focused ? palette.genre : palette.background;
    text(left, styleY, generationStyleName(level), chosen ? selectedText : unselected);
  }
  const auto& project = scene.generatorParams;
  std::snprintf(value, sizeof(value), "%s %s", ProjectKey::rootName(project.scaleRoot),
      ProjectKey::scaleShortName(static_cast<ProjectKey::ScaleTypeValue>(project.scale)));
  row(FocusRow::Key, "KEY", value, changedHarmony,
      selected.harmonicAuto ? "H:AUTO" : selected.harmonicStrategy == 1 ? "H:GRAPH" : "H:LEGACY");

  // Enter follows APPLY even for a MELODY or TAKE target. Only G follows TARGET.
  // Keep the external preset visible while the footer describes an edit or queue.
  const bool sound = hasSoundPreset(selected);
  if (plusTempo)
    std::snprintf(value, sizeof(value), "Steps %u BPM%s", unsigned(tempo.suggestedBpm),
                  sound ? "+SOUND" : "");
  else if (mode == ApplyMode::ProfileOnly)
    std::snprintf(value, sizeof(value), "%s", sound ? "Profile +SOUND" : "Profile only");
  else
    std::snprintf(value, sizeof(value), "New steps%s", sound ? " +SOUND" : "");
  row(FocusRow::Apply, "APPLY", value, false, mode != ApplyMode::ProfileOnly
      ? (keep ? "KEEP DR" : "ALL") : focus_ == FocusRow::Key ? "" : "M");

  gfx.fillRect(x, actionY, width, 11, palette.selected);
  gfx.fillRect(x, actionY, 14, 11, palette.genre);
  text(x + 4, actionY + 2, "G", palette.background);
  GenreActionText::formatAction(mini_acid_, plusTempo ? tempo.suggestedBpm : 0,
                                value, sizeof(value));
  text(x + 19, actionY + 2, value, palette.text);
  hint(actionY + 2, "TAB GEN", palette.genre);

  const char* enter = "ENT APPLY";
  if (focus_ == FocusRow::Key) enter = "ENT:SCALE H:HARM L/R:ROOT";
  if (focus_ == FocusRow::Variant) enter = "ENT LIST";
  UI::drawStandardFooter(gfx, "[TAB]GEN U/D:FIELD L/R:CHANGE", enter);
  if (queued) {
    UI::publishShellInfo("QUEUED  NEXT BAR");
  } else if (editing) {
    std::snprintf(value, sizeof(value), "SCENE %s / %s",
                  GenreCatalog::generativeModeName(sceneGenerativeMode(active)),
                  GenreCatalog::recipeName(sceneRecipe(active)));
    UI::publishShellInfo(value, focus_ == FocusRow::Variant ? "* EDIT" : nullptr);
  } else if (focus_ == FocusRow::Key || focus_ == FocusRow::Variant) {
    UI::publishShellInfo(focus_ == FocusRow::Key ? "L/R ROOT NOW  ENT SCALE  H HARMONY"
                                               : "L/R RECIPE   ENT LIST");
  } else if (outside && generationTarget() == GenerationTarget::Steps) {
    char tail[20];
    if (plusTempo)
      std::snprintf(tail, sizeof(tail), "G SETS %u", unsigned(tempo.suggestedBpm));
    else
      std::snprintf(tail, sizeof(tail), "M:+TEMPO");
    GenreTempoText::formatStatus(selected, tempo, tail, value, sizeof(value));
    UI::publishShellInfo(value);
  } else {
    publishEnterHint(selected);
  }
}

bool GenrePage::hasSoundPreset(const GenreSettings& selected) {
  return GroovePuterMidi::midiDeviceCapabilitiesForProfile(
      GroovePuterMidi::midiDeviceProfileRuntime().profile()).supportsStandardSoundPresets &&
      GenreSound::presetFor(selected.generativeMode) != nullptr;
}

void GenrePage::publishEnterHint(const GenreSettings& selected) const {
  const bool sound = hasSoundPreset(selected);
  const ApplyMode mode = currentApplyMode();
  const bool profile = mode == ApplyMode::ProfileOnly;
  const char* action = profile ? "PROFILE" : mode == ApplyMode::RegenerateTempo ? "STEPS+BPM" : "STEPS";
  const char* detail = profile ? "P:STYLE" :
      GroovePuterState::generationKeepsDrums() ? "KEEP DRUMS" : "DRUMS+A+B";
  char info[48];
  std::snprintf(info, sizeof(info), "ENT %s%s  %s", action, sound ? "+SOUND" : "", detail);
  UI::publishShellInfo(info, profile ? linkStateShort(mini_acid_) : nullptr);
}

void GenrePage::drawTakeSettings(IGfx& gfx) {
  const AxisUI::Palette palette = AxisUI::paletteFor(style_);
  const IGfxColor axisColor = palette.genre;
  const auto& ui = TakeUi::grid;
  const int bar = ui.scopedBar();
  const auto& common = ui.take_session_.recipe.genre;
  const auto overrides = bar >= 0 ? ui.take_session_.bars[bar] : GroovePuterMaterial::TakeBarSettings{};
  const GenreSettings selectedSettings = bar >= 0
      ? GeneratedPhraseSong::TakeRerollDetail::barGenre(common, overrides) : pendingSettings();
  const auto selectedRecipe = static_cast<GenreRecipeId>(selectedSettings.recipe);
  auto locked = palette;
  if (bar >= 0) locked.text = palette.muted;
  const auto sharedColor = bar >= 0 ? palette.muted : axisColor;
  char scope[24] = "TAKE ALL";
  if (bar >= 0) std::snprintf(scope, sizeof scope, "TAKE BAR %d", bar + 1);
  UI::drawStandardHeader(gfx, mini_acid_, scope);
  LayoutManager::clearContent(gfx);
  const int x = Layout::COL_1;
  const int width = Layout::CONTENT.w - Layout::CONTENT_PAD_X * 2;
  AxisUI::drawAxisTag(gfx, x, LayoutManager::lineY(0), scope,
                      bar >= 0 ? "= COMMON" : "WHAT G GENERATES", axisColor, palette);

  const GenreTempoText::Info tempo =
      GenreTempoText::infoFor(selectedSettings, mini_acid_.bpm());
  char genreValue[40];
  GenreTempoText::formatGenreRow(selectedSettings, tempo, genreValue,
                                 sizeof(genreValue));
  AxisUI::drawValueRow(gfx, x, LayoutManager::lineY(1), width, "GENRE",
      genreValue, focus_ == FocusRow::Genre, sharedColor, locked);

  char value[80];
  std::snprintf(value, sizeof(value), "%s", bar >= 0 && selectedRecipe == common.recipe
      ? "=" : GenreCatalog::recipeName(selectedRecipe));
  AxisUI::drawValueRow(gfx, x, LayoutManager::lineY(2), width, "RECIPE", value,
                       focus_ == FocusRow::Variant, axisColor, palette);

  const char* rhythmName = "AUTO";
  if (selectedSettings.rhythmSelectionMode == static_cast<uint8_t>(GroovePuterRhythm::RhythmSelectionMode::Manual)) {
    const char* selectedName = GroovePuterRhythm::rhythmSelectionName(selectedSettings.rhythmArchetypeId);
    rhythmName = selectedName == nullptr ? "AUTO" : selectedName;
  }
  AxisUI::drawValueRow(gfx, x, LayoutManager::lineY(3), width, "RHYTHM",
                       bar >= 0 && selectedSettings.rhythmSelectionMode == common.rhythmSelectionMode &&
                       selectedSettings.rhythmArchetypeId == common.rhythmArchetypeId ? "=" : rhythmName,
                       focus_ == FocusRow::Rhythm, axisColor, palette);

  AxisUI::drawValueRow(
      gfx, x, LayoutManager::lineY(4), width, "STYLE",
      bar >= 0 && (!overrides.level || overrides.level ==
          1 + static_cast<int>(GroovePuterState::currentGenerationLevel())) ? "=" :
      GroovePuterState::generationStyleName(
          overrides.level ? static_cast<GroovePuterRhythm::RealizationLevel>(overrides.level - 1)
                          : GroovePuterState::currentGenerationLevel()),
      focus_ == FocusRow::Depth, axisColor, palette);

  const auto& project = mini_acid_.sceneManager().currentScene().generatorParams;
  const GenreSettings& effective = selectedSettings;
  char keyValue[32];
  std::snprintf(keyValue, sizeof(keyValue), "%s %s  H:%s",
      ProjectKey::rootName(project.scaleRoot),
      ProjectKey::scaleShortName(static_cast<ProjectKey::ScaleTypeValue>(project.scale)),
      effective.harmonicAuto ? "AUTO" : effective.harmonicStrategy == 1 ? "GRAPH" : "LEGACY");
  AxisUI::drawValueRow(gfx, x, LayoutManager::lineY(5), width, "KEY",
      keyValue, focus_ == FocusRow::Key, sharedColor, locked);

  const auto lively = overrides.lively
      ? static_cast<GroovePuterState::GenerationLiveliness>(overrides.lively - 1)
      : GroovePuterState::generationLiveliness();
  AxisUI::drawValueRow(gfx, x, LayoutManager::lineY(6), width, "LIVELY",
      bar >= 0 && lively == GroovePuterState::generationLiveliness() ? "=" :
      GroovePuterState::generationLivelinessName(lively),
      focus_ == FocusRow::Apply, axisColor, palette);
  UI::publishShellInfo(bar >= 0 ? "GENRE + KEY LOCKED   = COMMON" : "KEY: ENT SCALE  H HARMONY");
  UI::drawStandardFooter(gfx, bar >= 0 ? "G ROLL BAR" : "G ROLL ALL", "TAB/ESC GRID");
}

bool GenrePage::handleEvent(UIEvent& event) {
  auto& draft = TakeUi::grid;
  if (draft.take_session_.active) {
    if ((event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
         event.app_event_type == GROOVEPUTER_APP_EVENT_UNDO) ||
        (event.event_type == GROOVEPUTER_KEY_DOWN && event.ctrl && event.key == 'z')) {
      discardDraft();
      return true;
    }
    if (event.event_type != GROOVEPUTER_KEY_DOWN) return false;
    if (!draft.settings) return handleTakeGridEvent(event);
    if (!selectionPopup_.isOpen() && draft.scopedBar() >= 0 &&
        (event.ctrl || event.alt || event.meta)) return false;
    if (!selectionPopup_.isOpen() && (event.key == 'n' || event.key == 'N' ||
        ((event.key == 'm' || event.key == ' ') && focus_ != FocusRow::Key))) return true;
    if (!selectionPopup_.isOpen() && !event.ctrl && !event.alt && !event.meta) {
      if (UIInput::isTab(event) || event.key == 27 || event.key == '`' ||
          event.scancode == GROOVEPUTER_ESCAPE) {
        draft.settings = false;
        return true;
      }
      const char key = static_cast<char>(std::tolower(static_cast<unsigned char>(event.key)));
      if (key == 'g' || event.scancode == GROOVEPUTER_G) return generateDraft();
      if (draft.scopedBar() >= 0) {
        if (UIInput::isUp(event) || UIInput::isDown(event)) moveFocus(UIInput::isUp(event) ? -1 : 1);
        else if (UIInput::isLeft(event) || UIInput::isRight(event))
          changeBarField(UIInput::isLeft(event) ? -1 : 1);
        else if (key == 'p' || event.scancode == GROOVEPUTER_P) {
          focus_ = FocusRow::Depth;
          changeBarField(1);
        } else if (UIInput::isConfirm(event) && focus_ == FocusRow::Variant) openRecipePopup();
        else if (key == 'h' || key == 'm' || UIInput::isConfirm(event))
          UI::showToast(focus_ == FocusRow::Key && key != 'h' ?
              "TAB ON ALL TO CHANGE KEY" : "TAB ON ALL TO CHANGE", 1000);
        else return false;
        return true;
      }
      if (UIInput::isConfirm(event) && (panel_ == Panel::Gen ||
          (focus_ != FocusRow::Variant && focus_ != FocusRow::Key))) return true;
    }
  }
  syncHarmonyFromScene(false);
  if (event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
      event.app_event_type == GROOVEPUTER_APP_EVENT_UNDO) {
    auto& owner = GroovePuterUndo::undoOwner();
    if (!owner.hasUndo() ||
        owner.kind() != GroovePuterUndo::UndoKind::Generation) {
      return false;
    }
    const bool redo = owner.nextIsRedo();
    GroovePuterUndo::UndoResult result = GroovePuterUndo::UndoResult::KindMismatch;
    withAudioGuard([&]() {
      result = GroovePuterRhythm::toggleLastQuantizedGeneration(mini_acid_);
    });
    if (result == GroovePuterUndo::UndoResult::Restored) {
      updateFromEngine();
      UI::showToast(redo ? "REDO: TAKE" : "UNDO: TAKE", 1000);
      return true;
    }
    if (result == GroovePuterUndo::UndoResult::ContextUnavailable) {
      UI::showToast(redo ? "REDO: STOP OR WAIT" : "UNDO: STOP OR WAIT", 1100);
      return true;
    }
    if (result == GroovePuterUndo::UndoResult::Expired) {
      UI::showToast("UNDO: EXPIRED", 900);
      return true;
    }
    return false;
  }
  if (event.event_type != GROOVEPUTER_KEY_DOWN) return false;
  if (handleSelectionPopup(event)) return true;

  if (!event.ctrl && !event.alt && !event.meta) {
    if (UIInput::isTab(event)) {
      if (panel_ == Panel::Genre) {
        panel_ = Panel::Gen;
      } else {
        panel_ = Panel::Genre;
        requestPageTransition(WorkflowPages::kFeel);
      }
      return true;
    }
    if (panel_ == Panel::Gen &&
        (event.key == 0x1B || event.scancode == GROOVEPUTER_ESCAPE)) {
      panel_ = Panel::Genre;
      return true;
    }
    if (event.key == '[' || event.key == ']') return true;
  }

  const int nav = UIInput::navCode(event);
  if (panel_ == Panel::Gen && handleGenPanelNav(nav)) return true;
  if (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN) {
    moveFocus(nav == GROOVEPUTER_UP ? -1 : 1);
    return true;
  }
  if (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT) {
    const int delta = nav == GROOVEPUTER_RIGHT ? 1 : -1;
    switch (focus_) {
      case FocusRow::Genre: shiftGenre(delta); return true;
      case FocusRow::Variant: cycleRecipeSelection(delta); return true;
      case FocusRow::Rhythm: cycleRhythmSelection(delta); return true;
      case FocusRow::Depth:
        (void)GroovePuterState::cycleGenerationLevel(delta);
        return true;
      case FocusRow::Key: (void)cycleProjectKeyRoot(delta); return true;
      case FocusRow::Apply:
        if (draft.settings) GroovePuterState::cycleGenerationLiveliness(delta);
        else cycleApplyMode(delta);
        return true;
    }
  }

  const char key = static_cast<char>(std::tolower(static_cast<unsigned char>(event.key)));
  const bool keyG = key == 'g' || event.scancode == GROOVEPUTER_G;
  const bool keyP = key == 'p' || event.scancode == GROOVEPUTER_P;
  if (panel_ == Panel::Genre && focus_ == FocusRow::Key &&
      !event.ctrl && !event.alt && !event.meta &&
      (key == 'h' || event.scancode == GROOVEPUTER_H)) {
    openHarmonyPopup();
    return true;
  }
  if (panel_ == Panel::Genre && focus_ == FocusRow::Key &&
      !event.ctrl && !event.alt &&
      !event.meta && key == 'm') {
    const auto& project = mini_acid_.sceneManager().currentScene().generatorParams;
    return setProjectKey(project.scaleRoot, ProjectKey::nextScale(
        static_cast<ProjectKey::ScaleTypeValue>(project.scale)));
  }

  // ENTER follows the APPLY selector. G follows the target selected on GEN.
  if (event.key == '\n' || event.key == '\r') {
    if (panel_ == Panel::Genre && focus_ == FocusRow::Variant) {
      openRecipePopup();
      return true;
    }
    if (panel_ == Panel::Genre && focus_ == FocusRow::Key) {
      openScalePopup();
      return true;
    }
    applyCurrent();
    startSoundSend();  // H8: the genre's sound, when profile supports standard presets
    return true;
  }
  if (keyG && !event.ctrl && !event.alt && !event.meta) {
    return generateFromG();
  }

  if (keyP && !event.ctrl && !event.alt && !event.meta) {
    const auto level = GroovePuterState::cycleGenerationLevel();
    UI::showToast(GroovePuterState::generationStyleName(level), 1200);
    return true;
  }

  if (panel_ == Panel::Genre && !event.ctrl && !event.alt && !event.meta &&
      key == 'n') {
    presetCursor_ = (presetCursor_ + 1) % kGenrePresetCount;
    applyPreset(presetCursor_);
    return true;
  }

  if (!event.ctrl && !event.alt && !event.meta &&
      (key == 'i' || key == 'o')) {
    UI::showToast("LEGACY SYNTH GEN OFF", 1200);
    return true;
  }

  if (event.key == ' ' && focus_ == FocusRow::Apply) {
    cycleApplyMode(1);
    return true;
  }
  if (key == 'm' && !event.ctrl && !event.alt && !event.meta) {
    cycleApplyMode(1);
    return true;
  }
  return false;
}
