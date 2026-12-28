#pragma once

#include "../../scene_storage.h"

namespace GroovePuterStorage {

// A backup stays next to the original so this also works when SDL keeps
// scene JSON outside the mock SD tree. Restore and Retire are idempotent.
template <class Files>
bool clearSceneFiles(Files& fs, SceneStorage::ClearPhase phase,
                     const std::string& main, const std::string& recovery,
                     bool recoveryOnly = false) {
  using Phase = SceneStorage::ClearPhase;
  const auto* written = recoveryOnly ? &recovery : &main;
  for (const auto* base : {&main, &recovery}) {
    if (recoveryOnly && base == &main) continue;
    for (const char* suffix : {"", ".bak", ".tmp"}) {
      const auto live = *base + suffix;
      const auto saved = live + ".gpclear";
      switch (phase) {
        case Phase::Stage:
          if (fs.exists(saved.c_str())) return false;
          if (fs.exists(live.c_str()) && !fs.rename(live.c_str(), saved.c_str())) return false;
          break;
        case Phase::DiscardNew:
          if (fs.exists(live.c_str()) && !fs.remove(live.c_str())) return false;
          break;
        case Phase::Restore:
          if (fs.exists(saved.c_str()) &&
              (fs.exists(live.c_str()) || !fs.rename(saved.c_str(), live.c_str()))) return false;
          break;
        case Phase::RetireSave:
          // Keep the same previous-generation fallback as commitTempFile.
          if (base == written && !*suffix && fs.exists(saved.c_str())) {
            const auto backup = *written + ".bak";
            if (!fs.rename(saved.c_str(), backup.c_str())) return false;
            break;
          }
          [[fallthrough]];
        case Phase::Retire:
          if (fs.exists(saved.c_str()) && !fs.remove(saved.c_str())) return false;
          break;
      }
    }
  }
  return true;
}

}  // namespace GroovePuterStorage
