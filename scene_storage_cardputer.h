#pragma once

#include <string>
#include <vector>
#include "scene_storage.h"
#include "src/storage/data_root.h"

class SceneStorageCardputer : public SceneStorage {
public:
  SceneStorageCardputer() : isInitialized_(false), currentSceneName_(kDefaultSceneName) {}
  bool readScene(std::string& out) override;
  bool writeScene(const std::string& data) override;
  bool readScene(SceneManager& manager, const SceneSynthPreparation& prepare = {}, bool publishSelection = false) override;
  bool writeScene(const SceneManager& manager) override;
  bool writeSceneAuto(const SceneManager& manager) override;
  bool readSceneAuto(SceneManager& manager, const SceneSynthPreparation& prepare = {}, bool publishSelection = false) override;
  bool hasSceneAuto() const override;
  bool clearSceneAuto() override;
  bool clearSceneFiles(ClearPhase phase, bool recoveryOnly = false) override;
  void initializeStorage() override;
  void onBootReadFailed() override;
  std::vector<std::string> getAvailableSceneNames() const override;
  bool sceneNameTaken(const std::string& name) const override;
  std::string getCurrentSceneName() const override;
  bool setCurrentSceneName(const std::string& name) override;
  bool beginSceneLoad(const std::string& name) override;
  void restoreSceneSelection(const std::string& name) override;
  bool readCopyPointer(const char* suffix, std::string& name) const override;
  bool copySnapshotPresent(const std::string& name) const override;

private:
  static constexpr const char* kDefaultSceneName = "grooveputer_scene";
  static constexpr const char* kSceneNamePath =
      GROOVEPUTER_DATA_ROOT "/scenes/grooveputer_scene_name.txt";
  static constexpr const char* kScenesDirectory = GROOVEPUTER_DATA_ROOT "/scenes";
  static constexpr const char* kSceneExtension = ".json";
  static constexpr const char* kAutoSceneExtension = ".auto.json";

  std::string scenePathFor(const std::string& name) const;
  std::string autoScenePathFor(const std::string& name) const;
  std::string currentScenePath() const;
  std::string currentAutoScenePath() const;
  std::string normalizeSceneName(const std::string& name) const;
  void loadStoredSceneName();
  bool persistCurrentSceneName() const;
  template <typename Reader>
  bool finishSceneRead(Reader& reader, bool publishSelection) {
    if (!reader.validateRead()) return false;
    if (publishSelection && !persistCurrentSceneName()) return false;
    if (restorePointer_ && !reader.failed()) {
      if (publishSelection || persistCurrentSceneName()) restorePointer_ = false;
    }
    if (!reader.failed() && (readingBackup_ || publishSelection))
      recordRecovery(readingBackup_ ? "BACKUP" : nullptr);
    return !reader.failed();
  }

  bool isInitialized_;
  bool readingBackup_ = false;
  bool restorePointer_ = false;
  std::string currentSceneName_;

};
