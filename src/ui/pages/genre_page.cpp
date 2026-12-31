#include "genre_page.h"
#include "../generation_access.h"
#include "take_grid.h"

#include "src/midi/midi_device_capabilities.h"
#include "src/midi/midi_device_profile_runtime.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

#include "generation_rows.h"
#include "genre_action_text.h"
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

bool hasSoundPreset(const GenreSettings& selected) {
  return GroovePuterMidi::midiDeviceCapabilitiesForProfile(
      GroovePuterMidi::midiDeviceProfileRuntime().profile()).supportsStandardSoundPresets &&
      GenreSound::presetFor(selected.generativeMode) != nullptr;
}

// Both panels describe the same G request, even when Enter would apply a
// different action. Leave the transport strip below this row to the shell.
void drawGenerationAction(IGfx& gfx, const UI::ArrangementStyle& palette,
                          const MiniAcid& engine, unsigned bpm, int y, const char* next) {
  char action[48];
  GenreActionText::formatAction(engine, bpm, action, sizeof(action));
  gfx.drawLine(GenerationRows::kLeft - 1, y - 2, GenerationRows::kRight - 1, y - 2, palette.rule);
  gfx.setTextColor(palette.ink);
  gfx.drawText(GenerationRows::kLeft, y, "G");
  gfx.setTextColor(palette.text);
  gfx.drawText(GenerationRows::kLeft + 14, y, action);
  gfx.setTextColor(palette.secondary);
  gfx.drawText(GenerationRows::kRight - gfx.textWidth(next), y, next);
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
  if (!GroovePuterState::legacyGenerationAllowed()) {
    // An old project can request regeneration on Enter. Only an explicit
    // mode change may replace that saved choice with Profile Only.
    auto& settings = mini_acid_.sceneManager().currentScene().genre;
    if (settings.regenerateOnApply) {
      settings.regenerateOnApply = settings.applyTempoOnApply = false;
      GroovePuterState::markSceneMutated();
      UI::showToast("PROFILE ONLY", 1000);
    } else UI::rejectLegacyGeneration();
    return;
  }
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
  if (doRegenerate && UI::rejectLegacyGeneration()) return;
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
  if (context > 0 && UI::rejectLegacyGeneration()) return;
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
  if (UI::rejectLegacyGeneration()) return true;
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
  if (!GroovePuterState::legacyGenerationAllowed()) {
    if (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN) {
      gen_focus_ = gen_focus_ == GenRow::Target ? GenRow::Length : GenRow::Target;
    } else if (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT) {
      if (gen_focus_ == GenRow::Target) GroovePuterState::toggleMelodyTargetVoice();
      else GroovePuterState::cycleRequestedPhraseBars(nav == GROOVEPUTER_RIGHT ? 1 : -1);
    } else return false;
    return true;
  }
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
  const auto palette = UI::arrangementStyle();
  if (!GroovePuterState::legacyGenerationAllowed()) {
    GenerationRows::strip(gfx, palette, UI::Panel::Gen, "INPUT 2/3", "MANUAL INPUT");
    GenerationRows::field(gfx, palette, 0, "TARGET",
        GroovePuterState::melodyTargetVoice() ? "SYNTH B" : "SYNTH A",
        gen_focus_ == GenRow::Target);
    const unsigned bars = GroovePuterState::requestedPhraseBars();
    char length[16];
    std::snprintf(length, sizeof(length), "%u BAR%s", bars, bars == 1 ? "" : "S");
    GenerationRows::field(gfx, palette, 1, "GRAB LENGTH", length, gen_focus_ == GenRow::Length);
    gfx.setTextColor(palette.secondary);
    gfx.drawText(GenerationRows::kLeft, GenerationRows::rowY(3), "MIDI GRAB: DEFAULT DESTINATION");
    gfx.drawText(GenerationRows::kLeft, GenerationRows::rowY(4), UI::kGenerationOffMessage);
    UI::publishShellInfo("U/D FIELD  L/R CHANGE", "TAB FEEL");
    UI::drawStandardFooter(gfx, "TAB FEEL  ESC GENRE", "L/R CHANGE");
    return;
  }
  GenerationRows::strip(gfx, palette, UI::Panel::Gen, "GEN 2/3", "HOW G GENERATES");
  const auto target = GroovePuterState::generationTarget();
  const bool take = target == GroovePuterState::GenerationTarget::Take;
  const bool melody = target == GroovePuterState::GenerationTarget::Melody;
  const bool keepDrums = melody || GroovePuterState::generationKeepsDrums();
  const char synth = static_cast<char>('A' + GroovePuterState::melodyTargetVoice());
  const unsigned bars = take ? 4 : GroovePuterState::requestedPhraseBars();
  const auto field = [&](GenRow row, const char* label, const char* value,
                         bool editable = true, const char* detail = nullptr) {
    GenerationRows::field(gfx, palette, static_cast<int>(row), label, value,
                          gen_focus_ == row, editable, detail);
  };
  char value[48];
  if (melody) std::snprintf(value, sizeof(value), "MELODY %c", synth);
  field(GenRow::Target, "TARGET", melody ? value : take ? "TAKE" : "STEPS",
        true, !take && !melody ? "1 BAR" : nullptr);
  field(GenRow::Drums, "DRUMS", take ? "GRID" : keepDrums ? "KEEP" : "NEW",
        !take && !melody, take || melody ? "FIXED" : nullptr);
  std::snprintf(value, sizeof(value), "%u BAR%s", bars, bars == 1 ? "" : "S");
  field(GenRow::Length, "LENGTH", value, !take,
        take ? "FIXED" : melody ? "REQUEST" : "MELODY");
  field(GenRow::Lively, "LIVELY", GroovePuterState::generationLivelinessName(
      GroovePuterState::generationLiveliness()));
  field(GenRow::Notes, "NOTES", take ? "-" : GroovePuterState::generationNoteLengthName(
      GroovePuterState::generationNoteLength()), !take, take || melody ? nullptr : "MELODY");

  const auto selected = pendingSettings();
  const unsigned bpm = currentApplyMode() == ApplyMode::RegenerateTempo
      ? GenreTempoText::infoFor(selected, mini_acid_.bpm()).suggestedBpm : 0;
  drawGenerationAction(gfx, palette, mini_acid_, bpm, GenerationRows::rowY(5), "TAB FEEL");
  if (GroovePuterRhythm::hasPendingQuantizedGeneration(mini_acid_))
    UI::publishShellInfo("QUEUED  NEXT BAR");
  else
    publishEnterHint(selected);
  UI::drawStandardFooter(gfx, "[TAB]FEEL U/D:FIELD L/R:CHANGE", "G:GENERATE ESC:GENRE");
}

void GenrePage::publishEnterHint(const GenreSettings& selected) const {
  const ApplyMode mode = currentApplyMode();
  const bool profile = mode == ApplyMode::ProfileOnly;
  const char* action = profile ? "PROFILE" : mode == ApplyMode::RegenerateTempo ? "STEPS+BPM" : "STEPS";
  const char* detail = profile ? "P:STYLE" :
      GroovePuterState::generationKeepsDrums() ? "KEEP DRUMS" : "DRUMS+A+B";
  char info[48];
  std::snprintf(info, sizeof(info), "ENT %s%s  %s", action, hasSoundPreset(selected) ? "+SOUND" : "", detail);
  UI::publishShellInfo(info, profile ? linkStateShort(mini_acid_) : nullptr);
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
  const auto palette = UI::arrangementStyle();
  UI::publishPanel(UI::Panel::Genre);
  const auto& ui = TakeUi::grid;
  const int bar = ui.scopedBar();
  const auto& common = ui.take_session_.recipe.genre;
  const auto overrides = bar >= 0 ? ui.take_session_.bars[bar] : GroovePuterMaterial::TakeBarSettings{};
  const GenreSettings selectedSettings = bar >= 0
      ? GeneratedPhraseSong::TakeRerollDetail::barGenre(common, overrides) : pendingSettings();
  const auto selectedGenre = sceneGenerativeMode(selectedSettings);
  const auto selectedRecipe = sceneRecipe(selectedSettings);
  const GenreSettings& settings = mini_acid_.sceneManager().currentScene().genre;
  const auto activeGenre = sceneGenerativeMode(settings);
  const auto activeRecipe = sceneRecipe(settings);
  const GenreTempoText::Info tempo = GenreTempoText::infoFor(selectedSettings, mini_acid_.bpm());
  char value[80];
  if (ui.settings) {
    if (bar >= 0) std::snprintf(value, sizeof(value), "TAKE BAR %d", bar + 1);
    GenerationRows::strip(gfx, palette, UI::Panel::Default, bar >= 0 ? value : "TAKE ALL",
                          bar >= 0 ? "= COMMON" : "TAB GRID");
  } else {
    std::snprintf(value, sizeof(value), "SUGGESTED %u", static_cast<unsigned>(tempo.suggestedBpm));
    GenerationRows::strip(gfx, palette, UI::Panel::Genre, "GENRE 1/3",
                          GroovePuterState::legacyGenerationAllowed() ? "WHAT G GENERATES" : "PROFILE / KEY",
                          tempo.suggestedBpm ? value : nullptr);
  }
  // Six profile fields and the action fit at 11 px. TAKE keeps its usual spacing.
  const int pitch = ui.settings ? GenerationRows::kPitch : 11;
  const auto field = [&](FocusRow row, const char* label, const char* text,
                         bool editable = true, const char* detail = nullptr) {
    GenerationRows::field(gfx, palette, static_cast<int>(row), label, text,
                          focus_ == row, editable, detail, pitch);
  };
  GenreTempoText::formatGenreRow(selectedSettings, tempo, value, sizeof(value));
  field(FocusRow::Genre, "GENRE", value, bar < 0);
  if (GenreTempoText::outside(tempo)) {
    gfx.setTextColor(palette.warning);
    gfx.drawText(GenerationRows::kValue - 23, GenerationRows::rowY(0, pitch), "!");
  }
  const bool recipeDrums = GroovePuterState::legacyGenerationAllowed() &&
                           GenreCatalog::recipeListedFirst(selectedRecipe) &&
                           GenreActionText::generatesDrums();
  field(FocusRow::Variant, "RECIPE", bar >= 0 && selectedRecipe == common.recipe
      ? "=" : GenreCatalog::recipeName(selectedRecipe), true,
      focus_ == FocusRow::Variant ? "ENT LIST" :
      recipeDrums ? "OWN DRUMS" : nullptr);

  const char* rhythmName = "AUTO";
  const bool manual = selectedSettings.rhythmSelectionMode ==
      static_cast<uint8_t>(GroovePuterRhythm::RhythmSelectionMode::Manual);
  if (manual) {
    const char* selectedName = GroovePuterRhythm::rhythmSelectionName(selectedSettings.rhythmArchetypeId);
    if (selectedName) {
      std::snprintf(value, sizeof(value), "%s", selectedName);
      for (char* c = value; *c; ++c)
        *c = *c == '_' ? ' ' : static_cast<char>(std::toupper(static_cast<unsigned char>(*c)));
      rhythmName = value;
    }
  }
  const bool commonRhythm = bar >= 0 &&
      selectedSettings.rhythmSelectionMode == common.rhythmSelectionMode &&
      selectedSettings.rhythmArchetypeId == common.rhythmArchetypeId;
  field(FocusRow::Rhythm, "RHYTHM", commonRhythm ? "=" : rhythmName, true,
        ui.settings ? nullptr : manual ? "MANUAL" :
        GenreActionText::autoRhythmHint(selectedGenre, selectedRecipe));
  const bool inheritedLevel = bar >= 0 && (!overrides.level || overrides.level ==
      1 + static_cast<int>(GroovePuterState::currentGenerationLevel()));
  const auto level = overrides.level
      ? static_cast<GroovePuterRhythm::RealizationLevel>(overrides.level - 1)
      : GroovePuterState::currentGenerationLevel();
  field(FocusRow::Depth, "STYLE", inheritedLevel ? "=" : GroovePuterState::generationStyleName(level),
        true, ui.settings ? nullptr : GenreActionText::styleHint(selectedGenre, selectedRecipe));
  const auto& project = mini_acid_.sceneManager().currentScene().generatorParams;
  std::snprintf(value, sizeof(value), "%s %s  H:%s",
      ProjectKey::rootName(project.scaleRoot),
      ProjectKey::scaleShortName(static_cast<ProjectKey::ScaleTypeValue>(project.scale)),
      selectedSettings.harmonicAuto ? "AUTO" : selectedSettings.harmonicStrategy == 1 ? "GRAPH" : "LEGACY");
  field(FocusRow::Key, "KEY", value, bar < 0);

  if (ui.settings) {
    const auto lively = overrides.lively
        ? static_cast<GroovePuterState::GenerationLiveliness>(overrides.lively - 1)
        : GroovePuterState::generationLiveliness();
    field(FocusRow::Apply, "LIVELY",
        bar >= 0 && lively == GroovePuterState::generationLiveliness() ? "=" :
        GroovePuterState::generationLivelinessName(lively));
    UI::publishShellInfo(bar >= 0 ? "GENRE + KEY LOCKED   = COMMON" : "KEY: ENT SCALE  H HARMONY");
    UI::drawStandardFooter(gfx, bar >= 0 ? "G ROLL BAR" : "G ROLL ALL", "TAB/ESC GRID");
  } else {
    const auto mode = currentApplyMode();
    const unsigned bpm = mode == ApplyMode::RegenerateTempo ? tempo.suggestedBpm : 0;
    const char* sound = hasSoundPreset(selectedSettings) ? " +SOUND" : "";
    if (bpm) std::snprintf(value, sizeof(value), "STEPS %u BPM%s", bpm, sound);
    else std::snprintf(value, sizeof(value), "%s%s", applyModeName(), sound);
    const bool allowed = GroovePuterState::legacyGenerationAllowed();
    const bool blocked = !allowed && mode != ApplyMode::ProfileOnly;
    field(FocusRow::Apply, "APPLY", blocked ? "GEN OFF - M PROFILE" : value,
          allowed || blocked);
    if (allowed && mode != ApplyMode::ProfileOnly) {
      gfx.setTextColor(palette.secondary);
      gfx.drawText(GenerationRows::kLeft + 42, GenerationRows::rowY(5, pitch),
                   GroovePuterState::generationKeepsDrums() ? "KEEP DR" : "ALL");
    }
    if (allowed) {
      drawGenerationAction(gfx, palette, mini_acid_, bpm, GenerationRows::rowY(6, pitch), "TAB GEN");
    } else {
      gfx.setTextColor(palette.secondary);
      gfx.drawText(GenerationRows::kLeft, GenerationRows::rowY(6, pitch), UI::kGenerationOffMessage);
      gfx.drawText(GenerationRows::kRight - gfx.textWidth("TAB INPUT"), GenerationRows::rowY(6, pitch), "TAB INPUT");
    }

    // Only pending choices get a marker. Key root and scale change immediately.
    const bool changedRhythm = selectedSettings.rhythmSelectionMode != settings.rhythmSelectionMode ||
        (manual && selectedSettings.rhythmArchetypeId != settings.rhythmArchetypeId);
    const bool changedHarmony = selectedSettings.harmonicAuto != settings.harmonicAuto ||
        (!selectedSettings.harmonicAuto && selectedSettings.harmonicStrategy != settings.harmonicStrategy);
    const bool editing = activeGenre != selectedGenre || activeRecipe != selectedRecipe ||
                         changedRhythm || changedHarmony;
    if (editing) {
      gfx.setTextColor(palette.warning);
      const auto mark = [&](FocusRow row) {
        gfx.drawText(GenerationRows::kValue - 12, GenerationRows::rowY(static_cast<int>(row), pitch), "*");
      };
      if (activeGenre != selectedGenre) mark(FocusRow::Genre);
      if (activeRecipe != selectedRecipe) mark(FocusRow::Variant);
      if (changedRhythm) mark(FocusRow::Rhythm);
      if (changedHarmony) mark(FocusRow::Key);
    }
    if (!allowed) {
      if (focus_ == FocusRow::Key) UI::publishShellInfo("L/R ROOT  ENT SCALE", "M NEXT");
      else if (focus_ == FocusRow::Variant) UI::publishShellInfo("ENTER RECIPES", "L/R STEP");
      else if (blocked) UI::publishShellInfo("M SET PROFILE ONLY", "GEN OFF");
      else UI::publishShellInfo(hasSoundPreset(selectedSettings) ? "ENT PROFILE +SOUND" : "ENT PROFILE", "TAB INPUT");
    } else if (GroovePuterRhythm::hasPendingQuantizedGeneration(mini_acid_)) {
      UI::publishShellInfo("QUEUED  NEXT BAR", GenreCatalog::generativeModeName(activeGenre));
    } else if (editing) {
      std::snprintf(value, sizeof(value), "SCENE %s / %s",
                    GenreCatalog::generativeModeName(activeGenre), GenreCatalog::recipeName(activeRecipe));
      UI::publishShellInfo(value, "* EDIT");
    } else if (focus_ == FocusRow::Key) {
      UI::publishShellInfo("L/R ROOT  ENT SCALE  H HARM", "N PRESET");
    } else if (focus_ == FocusRow::Variant) {
      UI::publishShellInfo("ENTER RECIPES", "L/R STEP");
    } else if (focus_ == FocusRow::Apply) {
      UI::publishShellInfo(hasSoundPreset(selectedSettings) ? "ENT APPLY +SOUND" : "ENT APPLY", "M MODE");
    } else if (focus_ == FocusRow::Rhythm && recipeDrums) {
      UI::publishShellInfo("DRUMS COME FROM RECIPE");
    } else if (GroovePuterState::generationTarget() == GroovePuterState::GenerationTarget::Steps &&
               GenreTempoText::outside(tempo)) {
      char tail[24];
      if (currentApplyMode() == ApplyMode::RegenerateTempo) {
        std::snprintf(tail, sizeof(tail), "G SETS %u", static_cast<unsigned>(tempo.suggestedBpm));
      } else {
        std::snprintf(tail, sizeof(tail), "M:+TEMPO");
      }
      GenreTempoText::formatStatus(selectedSettings, tempo, tail, value, sizeof(value));
      if (gfx.textWidth(value) > Layout::FOOTER.w - 2 * Layout::CONTENT_PAD_X) {
        std::snprintf(value, sizeof(value), "%d BPM (%u-%u) %s", tempo.bpm,
                      static_cast<unsigned>(tempo.bpmMin), static_cast<unsigned>(tempo.bpmMax), tail);
      }
      UI::publishShellInfo(value);
    } else {
      publishEnterHint(selectedSettings);
    }
    if (!allowed) {
      UI::drawStandardFooter(gfx, "TAB INPUT  U/D FIELD", "L/R CHANGE");
    } else UI::drawStandardFooter(gfx, "[TAB]GEN U/D:FIELD L/R:CHANGE",
        focus_ == FocusRow::Key ? "ENT:SCALE H:HARM L/R:ROOT"
        : focus_ == FocusRow::Variant ? "ENTER:LIST L/R:STEP"
        : focus_ == FocusRow::Depth ? "L/R:STYLE P:STYLE"
                                    : "ENTER:APPLY G:GENERATE");
  }
  if (popupKind_ == PopupKind::Recipe) {
    selectionPopup_.draw(gfx, recipePopupLabels_);
  } else if (popupKind_ == PopupKind::Scale) {
    selectionPopup_.draw(gfx, scalePopupLabels_);
  } else if (popupKind_ == PopupKind::Harmony) {
    selectionPopup_.draw(gfx, harmonyPopupLabels_);
  }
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
    if ((panel_ == Panel::Gen || currentApplyMode() != ApplyMode::ProfileOnly) &&
        UI::rejectLegacyGeneration()) return true;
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
    if (currentApplyMode() != ApplyMode::ProfileOnly && UI::rejectLegacyGeneration()) return true;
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
