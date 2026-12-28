#include "scene_storage_sdl.h"

#include <fstream>
#include <iterator>
#include <sstream>
#include <cstring>
#ifndef __EMSCRIPTEN__
#include <filesystem>
#endif

#include "scenes.h"
#include "../src/audio/pattern_paging.h"
#include "../src/storage/clear_scene_files.h"
#include "arduino_compat.h"
#include "../src/output/output_scene_persistence.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>

EM_JS(int, wasm_read_scene, (const char* key, char* out, int maxLen), {
  const storageKey = UTF8ToString(key);
  try {
    const data = localStorage.getItem(storageKey);
    if (data === null) return -1;
    const len = lengthBytesUTF8(data) + 1;
    if (!out) return len;
    if (len > maxLen) return -2;
    stringToUTF8(data, out, maxLen);
    return len - 1;
  } catch (e) {
    return -3;
  }
});

EM_JS(int, wasm_write_scene, (const char* key, const char* data), {
  const storageKey = UTF8ToString(key);
  try {
    const value = UTF8ToString(data);
    localStorage.setItem(storageKey, value);
    return 1;
  } catch (e) {
    return 0;
  }
});

EM_JS(int, wasm_remove_scene, (const char* key), {
  const storageKey = UTF8ToString(key);
  try {
    localStorage.removeItem(storageKey);
    return localStorage.getItem(storageKey) === null ? 1 : 0;
  } catch (e) {
    return 0;
  }
});

EM_JS(int, wasm_read_current_scene_name, (char* out, int maxLen), {
  const key = 'grooveputer:scene:current';
  try {
    const data = localStorage.getItem(key);
    if (data === null) return -1;
    const len = lengthBytesUTF8(data) + 1;
    if (!out) return len;
    if (len > maxLen) return -2;
    stringToUTF8(data, out, maxLen);
    return len - 1;
  } catch (e) {
    return -3;
  }
});

EM_JS(int, wasm_write_current_scene_name, (const char* name), {
  const key = 'grooveputer:scene:current';
  try {
    const value = UTF8ToString(name);
    localStorage.setItem(key, value);
    return 1;
  } catch (e) {
    return 0;
  }
});

EM_JS(int, wasm_scene_name_taken, (const char* base), {
  const name = UTF8ToString(base).toLowerCase();
  const key = 'grooveputer:scene:' + name;
  try {
    for (let i = 0; i < localStorage.length; ++i) {
      const entry = localStorage.key(i)?.toLowerCase();
      if (entry === key || entry === key + ':auto' ||
          (name === 'grooveputer_scene' &&
           (entry === 'grooveputer:scene' || entry === 'grooveputer:scene:auto'))) {
        return 1;
      }
    }
    return 0;
  } catch (e) {
    return 1;
  }
});

EM_JS(int, wasm_list_scene_names, (char* out, int maxLen), {
  const names = [];
  const prefix = 'grooveputer:scene';
  for (let i = 0; i < localStorage.length; ++i) {
    const key = localStorage.key(i);
    if (!key || !key.startsWith(prefix)) continue;
    if (key === prefix) {
      names.push('grooveputer_scene');
    } else if (key.startsWith(prefix + ':')) {
      const suffix = key.substring(prefix.length + 1);
      if (suffix === 'current' || suffix.endsWith(':auto')) continue;
      names.push(suffix);
    }
  }
  const joined = names.join('\\n');
  const len = lengthBytesUTF8(joined) + 1;
  if (!out) return len;
  if (len > maxLen) return -1;
  stringToUTF8(joined, out, maxLen);
  return names.length;
});
#endif

SceneStorageSdl::SceneStorageSdl() : currentSceneName_(kDefaultSceneName) {}

namespace {
#ifndef __EMSCRIPTEN__
bool filePresentOrInaccessible(const std::string& path) {
  std::error_code error;
  return std::filesystem::exists(path, error) || error;
}
#endif
}  // namespace

void SceneStorageSdl::initializeStorage() {
  if (recoveryBlocked_) return;
  loadStoredSceneName();
  recoveryBlocked_ = !PatternPagingService::recoverAtBoot(*this);
}

void SceneStorageSdl::onBootReadFailed() {
  if (recoveryBlocked_) return;
#ifdef __EMSCRIPTEN__
  recoveryBlocked_ = (!stagedFirstName_ && wasm_read_current_scene_name(nullptr, 0) != -1) ||
                     wasm_scene_name_taken(currentSceneName_.c_str()) != 0;
#else
  recoveryBlocked_ = (!stagedFirstName_ && filePresentOrInaccessible(kSceneNameFile)) ||
                     filePresentOrInaccessible(std::string(kSceneNameFile) + ".bak") ||
                     filePresentOrInaccessible(sceneFilePath()) ||
                     filePresentOrInaccessible(sceneFilePath() + ".bak") ||
                     filePresentOrInaccessible(autoSceneFilePath()) ||
                     filePresentOrInaccessible(autoSceneFilePath() + ".bak");
#endif
}

std::string SceneStorageSdl::normalizeSceneName(const std::string& name) const {
  std::string cleaned = name;
  if (cleaned.empty()) cleaned = kDefaultSceneName;
  if (cleaned.size() >= std::strlen(kSceneExtension) &&
      cleaned.compare(cleaned.size() - std::strlen(kSceneExtension),
                      std::strlen(kSceneExtension), kSceneExtension) == 0) {
    cleaned.resize(cleaned.size() - std::strlen(kSceneExtension));
  }
  if (cleaned.empty()) cleaned = kDefaultSceneName;
  return cleaned;
}

std::string SceneStorageSdl::sceneFilePath() const {
  std::string path = normalizeSceneName(currentSceneName_);
  path += kSceneExtension;
  return path;
}

std::string SceneStorageSdl::autoSceneFilePath() const {
  return normalizeSceneName(currentSceneName_) + kAutoSceneExtension;
}

std::string SceneStorageSdl::autoSceneKeyForStorage() const {
  return sceneKeyForStorage(currentSceneName_) + ":auto";
}

bool SceneStorageSdl::readCopyPointer(const char* suffix, std::string& name) const {
  name.clear();
#ifdef __EMSCRIPTEN__
  if (*suffix) return true;
  const int size = wasm_read_current_scene_name(nullptr, 0);
  if (size == -1) return true;
  if (size <= 1 || size > 256) return false;
  name.resize(size);
  if (wasm_read_current_scene_name(&name[0], size) != size - 1) return false;
  name.pop_back();
#else
  const auto path = std::string(kSceneNameFile) + suffix;
  if (!filePresentOrInaccessible(path)) return true;
  std::error_code error;
  const auto size = std::filesystem::file_size(path, error);
  if (error || !size || size > 256) return false;
  std::ifstream file(path, std::ios::binary);
  name.resize(size);
  if (!file.read(&name[0], size)) return false;
  if (name.back() == '\n') name.pop_back();
#endif
  return !name.empty();
}

bool SceneStorageSdl::copySnapshotPresent(const std::string& name) const {
#ifdef __EMSCRIPTEN__
  return wasm_read_scene(sceneKeyForStorage(name).c_str(), nullptr, 0) != -1;
#else
  return filePresentOrInaccessible(name + kSceneExtension);
#endif
}

void SceneStorageSdl::loadStoredSceneName() {
#ifdef __EMSCRIPTEN__
  int length = wasm_read_current_scene_name(nullptr, 0);
  if (length <= 0) return;
  std::string buffer;
  buffer.resize(static_cast<size_t>(length));
  int written = wasm_read_current_scene_name(buffer.data(), length);
  if (written > 0) {
    buffer.resize(static_cast<size_t>(written));
    currentSceneName_ = normalizeSceneName(buffer);
  }
#else
  std::ifstream file(kSceneNameFile, std::ios::in);
  std::string storedName;
  if (file.is_open()) std::getline(file, storedName);
  if (storedName.empty()) {
    file.close();
    file.clear();
    file.open(std::string(kSceneNameFile) + ".bak", std::ios::in);
    if (file.is_open()) std::getline(file, storedName);
    if (!storedName.empty()) recordRecovery("BACKUP");
  }
  if (!storedName.empty()) {
    currentSceneName_ = normalizeSceneName(storedName);
    restorePointer_ = !filePresentOrInaccessible(kSceneNameFile);
  }
#endif
}

bool SceneStorageSdl::persistCurrentSceneName() const {
#ifdef __EMSCRIPTEN__
  return wasm_write_current_scene_name(currentSceneName_.c_str()) > 0;
#else
  namespace fs = std::filesystem;
  const fs::path path(kSceneNameFile);
  const fs::path tempPath = path.string() + ".tmp";
  const fs::path backupPath = path.string() + ".bak";
  std::error_code error;
  fs::remove(tempPath, error);
  error.clear();
  std::ofstream file(tempPath, std::ios::out | std::ios::trunc);
  if (!file.is_open()) return false;
  file << currentSceneName_;
  file.flush();
  const bool wrote = file.good();
  file.close();
  if (!wrote || file.fail()) {
    fs::remove(tempPath, error);
    return false;
  }
  const bool hadPointer = fs::exists(path, error) && !error;
  if (hadPointer && !fs::is_regular_file(path, error)) {
    fs::remove(tempPath, error);
    return false;
  }
  if (hadPointer) {
    fs::remove(backupPath, error);
    error.clear();
    fs::rename(path, backupPath, error);
    if (error) {
      std::error_code cleanupError;
      fs::remove(tempPath, cleanupError);
      return false;
    }
  }
  fs::rename(tempPath, path, error);
  if (error) {
    if (hadPointer) {
      std::error_code restoreError;
      fs::rename(backupPath, path, restoreError);
    }
    std::error_code cleanupError;
    fs::remove(tempPath, cleanupError);
    return false;
  }
  return true;
#endif
}

std::string SceneStorageSdl::sceneKeyForStorage(const std::string& name) const {
  static constexpr const char* kLegacyKey = "grooveputer:scene";
  static constexpr const char* kKeyPrefix = "grooveputer:scene:";
  if (name.empty() || name == kDefaultSceneName) return kLegacyKey;
  return std::string(kKeyPrefix) + name;
}

bool SceneStorageSdl::readScene(std::string& out) {
  if (recoveryBlocked_) return false;
#ifdef __EMSCRIPTEN__
  std::string key = sceneKeyForStorage(currentSceneName_);
  int length = wasm_read_scene(key.c_str(), nullptr, 0);
  if (length <= 0) return false;
  std::string buffer;
  buffer.resize(static_cast<size_t>(length));
  int written = wasm_read_scene(key.c_str(), buffer.data(), length);
  if (written <= 0) return false;
  buffer.resize(static_cast<size_t>(written));
  out = buffer;
  return true;
#else
  std::error_code ec;
  if (!std::filesystem::is_regular_file(sceneFilePath(), ec)) return false;
  std::ifstream file(sceneFilePath(), std::ios::in);
  if (!file.is_open()) return false;

  out.assign((std::istreambuf_iterator<char>(file)),
             std::istreambuf_iterator<char>());
  return !out.empty();
#endif
}

bool SceneStorageSdl::writeScene(const SceneManager& manager) {
  std::string base;
  if (!manager.writeSceneJson(base)) return false;
  std::string persisted;
  if (!GroovePuterOutput::injectOutputModesIntoScene(base, persisted)) {
    return false;
  }
  if (manager.isBlankSceneCandidate()) return writeSceneData(persisted, true);
  return writeScene(persisted);
}

bool SceneStorageSdl::readScene(SceneManager& manager, const SceneSynthPreparation& prepare, bool publishSelection) {
  std::string serialized;
  if (!readScene(serialized)) return false;
  GroovePuterOutput::PersistedOutputModes outputModes{};
  if (!GroovePuterOutput::captureOutputModesFromScene(serialized, outputModes)) {
    return false;
  }
  const bool loaded = manager.loadScene(serialized, true,
      [&]() { return finishSceneRead(outputModes, publishSelection); }, prepare);
  if (loaded && publishSelection) recordRecovery(nullptr);
  return loaded;
}

bool SceneStorageSdl::writeScene(const std::string& data) {
  return writeSceneData(data, false);
}

bool SceneStorageSdl::writeSceneData(const std::string& data, bool newProject) {
  if (recoveryBlocked_) return false;
#ifdef __EMSCRIPTEN__
  const std::string key = sceneKeyForStorage(currentSceneName_);
  if (wasm_write_scene(key.c_str(), data.c_str()) <= 0) return false;
  if (clearingCurrent_ || persistCurrentSceneName()) return true;
  if (newProject) wasm_remove_scene(key.c_str());
#else
  const std::string path = sceneFilePath();
  std::ofstream file(path, std::ios::out | std::ios::trunc);
  if (!file.is_open()) return false;
  file << data;
  file.close();
  if (!file.fail() && (clearingCurrent_ || persistCurrentSceneName())) return true;

  // Only an admitted New owns the file outright, even after a short write.
  if (newProject) {
    std::error_code error;
    std::filesystem::remove(path, error);
  }
#endif
  return false;
}

std::vector<std::string> SceneStorageSdl::findSceneNamesOnDisk() const {
#ifdef __EMSCRIPTEN__
  return {};
#else
  std::vector<std::string> names;
  namespace fs = std::filesystem;
  std::error_code ec;
  for (const auto& entry : fs::directory_iterator(fs::current_path(), ec)) {
    if (ec) break;
    if (!entry.is_regular_file()) continue;
    const fs::path& path = entry.path();
    const std::string filename = path.filename().string();
    const size_t autoLen = std::strlen(kAutoSceneExtension);
    if (filename.size() >= autoLen &&
        filename.compare(filename.size() - autoLen, autoLen,
                         kAutoSceneExtension) == 0) {
      continue;
    }
    if (path.extension() == kSceneExtension) {
      names.push_back(path.stem().string());
    }
  }
  return names;
#endif
}

std::vector<std::string> SceneStorageSdl::findSceneNamesLocalStorage() const {
#ifdef __EMSCRIPTEN__
  std::vector<std::string> names;
  int length = wasm_list_scene_names(nullptr, 0);
  if (length <= 0) return names;
  std::string buffer;
  buffer.resize(static_cast<size_t>(length));
  int count = wasm_list_scene_names(buffer.data(), length);
  if (count < 0) return names;

  std::stringstream stream(buffer);
  std::string line;
  while (std::getline(stream, line)) {
    if (!line.empty()) names.push_back(normalizeSceneName(line));
  }
  return names;
#else
  return {};
#endif
}

// The host file system may be case-sensitive; the device's FAT is not. Compare the
// file names of the working directory case-insensitively, uncapped, and include the
// backup and auto files so a name that exists only as a .bak is still taken.
bool SceneStorageSdl::sceneNameTaken(const std::string& name) const {
  if (recoveryBlocked_) return true;
  const std::string base = normalizeSceneName(name);
  if (sameSceneName(base, currentSceneName_) ||
      PatternPagingService::projectSidecarsExist(base)) return true;
#ifdef __EMSCRIPTEN__
  return wasm_scene_name_taken(base.c_str()) != 0;
#else
  const std::string taken[] = {
      base + kSceneExtension,
      base + kSceneExtension + ".bak",
      base + kSceneExtension + ".tmp",
      base + kAutoSceneExtension,
      base + kAutoSceneExtension + ".bak",
      base + kAutoSceneExtension + ".tmp",
  };
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::directory_iterator end;
  for (fs::directory_iterator it(fs::current_path(), ec); !ec && it != end;
       it.increment(ec)) {
    const std::string filename = it->path().filename().string();
    for (const std::string& candidate : taken) {
      if (sameSceneName(filename, candidate)) return true;
    }
  }
  return static_cast<bool>(ec);
#endif
}

std::vector<std::string> SceneStorageSdl::getAvailableSceneNames() const {
#ifdef __EMSCRIPTEN__
  std::vector<std::string> names = findSceneNamesLocalStorage();
#else
  std::vector<std::string> names = findSceneNamesOnDisk();
#endif
  if (names.empty()) names.push_back(currentSceneName_);
  return names;
}

std::string SceneStorageSdl::getCurrentSceneName() const {
  return currentSceneName_;
}

bool SceneStorageSdl::setCurrentSceneName(const std::string& name) {
  if (recoveryBlocked_) return false;
  // An explicit first selection in this process can precede any scene data.
  // A fresh process reading the same pointer must require a valid file.
#ifdef __EMSCRIPTEN__
  stagedFirstName_ = wasm_read_current_scene_name(nullptr, 0) == -1;
#else
  stagedFirstName_ = !filePresentOrInaccessible(kSceneNameFile);
#endif
  const std::string normalized = normalizeSceneName(name);
  const std::string previous = currentSceneName_;
  if (normalized == previous) {
    return PatternPagingService::setProjectName(previous) &&
           persistCurrentSceneName();
  }

  currentSceneName_ = normalized;
  if (!PatternPagingService::setProjectName(currentSceneName_) ||
      !persistCurrentSceneName()) {
    currentSceneName_ = previous;
    PatternPagingService::setProjectName(previous);
    persistCurrentSceneName();
    return false;
  }
  return true;
}

bool SceneStorageSdl::beginSceneLoad(const std::string& name) {
  if (!PatternPagingService::finishPendingCopy(*this)) return false;
  const std::string previous = currentSceneName_;
  currentSceneName_ = normalizeSceneName(name);
  if (!PatternPagingService::recoverClear(*this) ||
      !PatternPagingService::setProjectName(currentSceneName_)) {
    currentSceneName_ = previous;
    PatternPagingService::restoreProjectNameInMemory(previous);
    return false;
  }
  return true;
}

void SceneStorageSdl::restoreSceneSelection(const std::string& name) {
  if (recoveryBlocked_) return;
  currentSceneName_ = normalizeSceneName(name);
  PatternPagingService::restoreProjectNameInMemory(currentSceneName_);
}

bool SceneStorageSdl::writeSceneAuto(const SceneManager& manager) {
  if (recoveryBlocked_) return false;
  std::string base;
  if (!manager.writeSceneJson(base)) return false;
  std::string serialized;
  if (!GroovePuterOutput::injectOutputModesIntoScene(base, serialized)) {
    return false;
  }
#ifdef __EMSCRIPTEN__
  const std::string key = autoSceneKeyForStorage();
  return wasm_write_scene(key.c_str(), serialized.c_str()) > 0;
#else
  std::ofstream file(autoSceneFilePath(), std::ios::out | std::ios::trunc);
  if (!file.is_open()) return false;
  file << serialized;
  file.close();
  return !file.fail();
#endif
}

bool SceneStorageSdl::readSceneAuto(SceneManager& manager, const SceneSynthPreparation& prepare, bool publishSelection) {
  if (recoveryBlocked_) return false;
  std::string serialized;
#ifdef __EMSCRIPTEN__
  const std::string key = autoSceneKeyForStorage();
  const int length = wasm_read_scene(key.c_str(), nullptr, 0);
  if (length <= 0) return false;
  serialized.resize(static_cast<size_t>(length));
  const int written = wasm_read_scene(key.c_str(), serialized.data(), length);
  if (written <= 0) return false;
  serialized.resize(static_cast<size_t>(written));
#else
  std::error_code ec;
  if (!std::filesystem::is_regular_file(autoSceneFilePath(), ec)) return false;
  std::ifstream file(autoSceneFilePath(), std::ios::in);
  if (!file.is_open()) return false;
  serialized.assign(std::istreambuf_iterator<char>(file),
                    std::istreambuf_iterator<char>());
#endif
  if (serialized.empty()) return false;
  GroovePuterOutput::PersistedOutputModes outputModes{};
  if (!GroovePuterOutput::captureOutputModesFromScene(serialized, outputModes)) {
    return false;
  }
  const bool loaded = manager.loadScene(serialized, true,
      [&]() { return finishSceneRead(outputModes, publishSelection); }, prepare);
  if (loaded && publishSelection) recordRecovery(nullptr);
  return loaded;
}

bool SceneStorageSdl::hasSceneAuto() const {
  if (recoveryBlocked_) return false;
#ifdef __EMSCRIPTEN__
  const std::string key = autoSceneKeyForStorage();
  return wasm_read_scene(key.c_str(), nullptr, 0) > 0;
#else
  return std::filesystem::exists(autoSceneFilePath());
#endif
}

bool SceneStorageSdl::clearSceneFiles(ClearPhase phase, bool recoveryOnly) {
  if (recoveryBlocked_) return false;
#ifdef __EMSCRIPTEN__
  // LocalStorage has no rename. Retain both snapshots until the SD stage
  // succeeds, then either restore the original values or drop the copies.
  const auto recovery = autoSceneKeyForStorage();
  for (const auto& key : {sceneKeyForStorage(currentSceneName_), recovery}) {
    if (recoveryOnly && key != recovery) continue;
    const auto saved = "gp-clear:" + key;
    if (phase == ClearPhase::Retire || phase == ClearPhase::RetireSave) {
      if (wasm_remove_scene(saved.c_str()) <= 0) return false;
      continue;
    }
    if (phase == ClearPhase::DiscardNew) {
      if (wasm_remove_scene(key.c_str()) <= 0) return false;
      continue;
    }
    const bool stage = phase == ClearPhase::Stage;
    const auto& from = stage ? key : saved;
    const auto& to = stage ? saved : key;
    const int size = wasm_read_scene(from.c_str(), nullptr, 0);
    if (size <= 0) continue;
    std::vector<char> value(size);
    if (wasm_read_scene(from.c_str(), value.data(), size) < 0 ||
        wasm_write_scene(to.c_str(), value.data()) <= 0 ||
        wasm_remove_scene(from.c_str()) <= 0) return false;
  }
  return true;
#else
  SDMock files;  // native SDL scene files are relative to the working directory
  return GroovePuterStorage::clearSceneFiles(
      files, phase, sceneFilePath(), autoSceneFilePath(), recoveryOnly);
#endif
}

bool SceneStorageSdl::clearSceneAuto() {
  if (recoveryBlocked_) return false;
#ifdef __EMSCRIPTEN__
  const std::string key = autoSceneKeyForStorage();
  return wasm_remove_scene(key.c_str()) > 0;
#else
  std::error_code error;
  std::filesystem::remove(autoSceneFilePath(), error);
  return !error && !std::filesystem::exists(autoSceneFilePath());
#endif
}
