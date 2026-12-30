#pragma once

#include "src/audio/audio_mutation_gate.h"
#include "src/dsp/generated_phrase_song.h"

// Page objects may be evicted during GENRE -> SONG -> GENRE on Cardputer.
// Keep only the compact handoff here. Notes stay in the engine's resident slots.
namespace TakeUi {
// Ordinary SONG -> GENRE uses positive row + 1. JAM uses a separate
// context range so it cannot auto-start when returning from placement.
constexpr int kJamContext = Song::kMaxPositions + 1;
struct Grid {
  bool jam = false;
  uint16_t placementMask() const {
    return jam ? take_session_.enabledCells() : take_kept_mask_;
  }
  bool take_confirm_exit_ = false;
  int scopedBar() const { return settings ? take_grid_col_ - 1 : -1; }
  uint8_t take_grid_row_ = 1;
  uint8_t take_grid_col_ = 1;
  uint16_t take_kept_mask_ = 0;
  GroovePuterMaterial::TakeRerollSession take_session_{};
  // OFF bars retain their notes until enabled again.
  struct { uint8_t root, scale; } disabledKey[4]{};
  bool settings = false;
  bool placing = false;
  bool fromSong = false;
  bool confirmOverwrite = false;
  bool savedSongMode = false;
  int row = 0;
  GenreSettings pending{};
};
inline Grid grid{};

template<class F>
auto prepareTakeEdit(MiniAcid& engine, F&& fn) {
  auto* gate = engine.audioMutationGate();
  return gate ? gate->prepareOutsideDispatch(fn) : fn();
}

inline const char* message(GeneratedPhraseSong::TakeRerollStatus status) {
  using S = GeneratedPhraseSong::TakeRerollStatus;
  switch (status) {
    case S::Applied: return "TAKE READY";
    case S::NoOpenCells: return "NO OPEN CELLS";
    case S::InactiveSession: return "NO DRAFT";
    case S::LegacyRoute: return "LEGACY ROUTE";
    case S::StaleUndo: return "TAKE UNDO STALE";
    case S::TargetChanged: return "TARGET CHANGED";
    case S::SharedSlot: return "SHARED SLOT";
    case S::ContextChanged: return "GEN SETTINGS CHANGED";
    case S::GraphStateUnavailable: return "GRAPH SD ERROR";
    case S::NoVariation: return "NOTHING TO CHANGE";
    case S::DrumsFixed: return "DRUMS FIXED BY RECIPE";
    case S::PreparationFailed: return "PREPARE FAILED";
    case S::CommitFailed: return "COMMIT FAILED";
    case S::FollowingRows: return "FOLLOWING ROWS IN USE";
    case S::TransposeFailed: return "CANNOT TRANSPOSE";
    case S::NoSlots: return "NEED 4 FREE SLOTS";
    case S::RowOccupied: return "ROWS IN USE";
    case S::RowRange: return "PAST SONG END";
    case S::IncompatibleRecipe: return "RECIPE OR RHYTHM CONFLICT";
    case S::StopFirst: return "STOP FIRST";
  }
  return "TAKE FAILED";
}

template<class Guard>
void discard(MiniAcid& engine, Guard&& guard) {
  if (engine.isPlaying()) engine.stop();
  GeneratedPhraseSong::discardTakeDraft(engine, grid.take_session_, guard);
  engine.setSongMode(grid.savedSongMode);
  grid = {};
}
}  // namespace TakeUi
