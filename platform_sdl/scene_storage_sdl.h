#pragma once

#include <string>
#include <vector>
#include "../scene_storage.h"

class SceneStorageSdl : public SceneStorage {
public:
  SceneStorageSdl();
  bool readScene(std::string& out) override;
  bool writeScene(const std::string& data) override;
  bool writeScene(const SceneManager& manager) override;
  bool readScene(SceneManager& manager, const SceneSynthPreparation& prepare = {}, bool publishSelection = false) override;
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
  static constexpr const char* kSceneNameFile = "grooveputer_scene_name.txt";
  static constexpr const char* kSceneExtension = ".json";
  static constexpr const char* kAutoSceneExtension = ".auto.json";

  std::string normalizeSceneName(const std::string& name) const;
  std::string sceneFilePath() const;
  std::string autoSceneFilePath() const;
  std::string autoSceneKeyForStorage() const;
  void loadStoredSceneName();
  bool persistCurrentSceneName() const;
  bool writeSceneData(const std::string& data, bool newProject);
  template <typename ReadState>
  bool finishSceneRead(ReadState& readState, bool publishSelection) {
    if (publishSelection && !persistCurrentSceneName()) return false;
    if (restorePointer_ && (publishSelection || persistCurrentSceneName())) restorePointer_ = false;
    return readState.commit();
  }
  std::vector<std::string> findSceneNamesOnDisk() const;
  std::vector<std::string> findSceneNamesLocalStorage() const;
  std::string sceneKeyForStorage(const std::string& name) const;

  std::string currentSceneName_;
  bool restorePointer_ = false;
  bool stagedFirstName_ = false;
};
