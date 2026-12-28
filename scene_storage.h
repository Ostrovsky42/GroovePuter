#pragma once
#ifndef SCENE_STORAGE_H
#define SCENE_STORAGE_H

#include <string>
#include <functional>
#include <cstdint>
#include <vector>
#include <cctype>

class SceneManager;
struct Scene;
// Temporary load preparation; selected resident slots A/B come from parsed JSON.
using SceneSynthPreparation = std::function<bool(const Scene&, uint8_t, uint8_t)>;

// Abstract interface for loading and saving scene JSON blobs.
class SceneStorage {
public:
  // A Clear is a single transaction across the scene, recovery snapshot
  // and pattern pages. The paging journal owns the order of these phases.
  enum class ClearPhase { Stage, DiscardNew, Restore, Retire, RetireSave };
  // An autosave transaction owns only the recovery JSON and its siblings.
  virtual bool clearSceneFiles(ClearPhase, bool /*recoveryOnly*/ = false) { return false; }
  // Clearing in place must not rotate the boot pointer or its backup.
  bool writeClearedScene(const SceneManager& blank) {
    struct Scope {
      bool& flag;
      ~Scope() { flag = false; }
    } reset{clearingCurrent_};
    clearingCurrent_ = true;
    return writeScene(blank);
  }

  virtual ~SceneStorage() = default;
  virtual void initializeStorage() = 0;

  // Returns true on success and fills 'out' with the serialized scene JSON.
  virtual bool readScene(std::string& out) = 0;

  // Returns true on success after writing the provided JSON string.
  // it should also always write to a general, to persist the name of the current scene being opened.
  virtual bool writeScene(const std::string& data) = 0;
  virtual bool readScene(SceneManager& manager, const SceneSynthPreparation& prepare = {}, bool publishSelection = false) = 0;
  virtual bool writeScene(const SceneManager& manager) = 0;
  
  // Auto-save variants (saves to *.auto.json)
  virtual bool writeSceneAuto(const SceneManager& manager) = 0;
  // Reads only the recovery snapshot. The caller owns fallback to the main scene.
  virtual bool readSceneAuto(SceneManager& manager, const SceneSynthPreparation& prepare = {}, bool publishSelection = false) = 0;
  virtual bool hasSceneAuto() const = 0;
  virtual bool clearSceneAuto() = 0;

  // return the scenes currently found on the storage
  virtual std::vector<std::string> getAvailableSceneNames() const = 0;
  // True when a NEW project under `name` would reuse an existing project's files:
  // the name in any letter case, or only as a backup or auto file. New must refuse
  // it, because creating a project clears and rewrites that namespace. The default
  // compares case-insensitively against the listing; storages override it to look
  // at the files themselves (FAT names are case-insensitive, the listing is capped).
  virtual bool sceneNameTaken(const std::string& name) const {
    for (const std::string& existing : getAvailableSceneNames()) {
      if (sameSceneName(existing, name)) return true;
    }
    return false;
  }
  // return the name of the current scene
  virtual std::string getCurrentSceneName() const = 0;
  // set the name of the current scene.
  virtual bool setCurrentSceneName(const std::string& name) = 0;
  // Load selection admits/migrates a namespace but defers the durable boot pointer.
  virtual bool beginSceneLoad(const std::string& name) = 0;
  // Select a namespace in RAM only, for failure rollback or a staged New.
  virtual void restoreSceneSelection(const std::string& name) = 0;

  // Read one exact pointer file without fallback or name normalization.
  // A missing file succeeds with an empty name. A damaged file fails.
  virtual bool readCopyPointer(const char* suffix, std::string& name) const = 0;
  // During clear.writing any live destination JSON belongs to the new copy.
  virtual bool copySnapshotPresent(const std::string& name) const = 0;

  // A boot recovery notice lasts until the next explicit successful load/save.
  virtual const char* recoverySource() const { return recoveryBlocked_ ? nullptr : recoverySource_; }
  bool recoveryBlocked() const { return recoveryBlocked_; }
  void recordRecovery(const char* source) { recoverySource_ = source; }
  // Only after both autosave and manual reads fail. An empty first boot is
  // writable, a failed read of a previously selected project is not.
  virtual void onBootReadFailed() {}

  static bool sameSceneName(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
      if (std::tolower(static_cast<unsigned char>(a[i])) !=
          std::tolower(static_cast<unsigned char>(b[i]))) return false;
    }
    return true;
  }

protected:
  bool clearingCurrent_ = false;
  // A fallback scene after failed journal recovery must never be saved over
  // either project, even if the SD card becomes readable again mid-session.
  bool recoveryBlocked_ = false;
  const char* recoverySource_ = nullptr;
};

#endif // SCENE_STORAGE_H
