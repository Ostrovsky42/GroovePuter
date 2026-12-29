#include <cassert>
#include <filesystem>
#include <string>
#define private public
#include "scenes.h"  // Also exercise the private document writer.
#undef private
#include "src/dsp/miniacid_engine.h"
#include "platform_sdl/scene_storage_sdl.h"

SerialMock Serial;
SDMock SD;

namespace {
using GroovePuterMidi::SongExportMap;
using GroovePuterMidi::validSongExportMap;

// A, B, DX, then the eight channel/note pairs in drum voice order.
constexpr char kMap[] = R"("smf1":"0F0305000001170222042D06380743084E097F")";

std::string withMap(const std::string& scene, const std::string& member) {
  return scene.substr(0, scene.size() - 1) + ',' + member + '}';
}

void checkMap(const SongExportMap& map) {
  assert(validSongExportMap(map));
  assert(map.synthAChannel == 15 && map.synthBChannel == 3 && map.dxChannel == 5);
  constexpr int channels[] = {0, 1, 2, 4, 6, 7, 8, 9};
  constexpr int notes[] = {0, 23, 34, 45, 56, 67, 78, 127};
  for (size_t i = 0; i < map.drums.size(); ++i) {
    assert(map.drums[i].enabled);
    assert(map.drums[i].channel == channels[i] && map.drums[i].note == notes[i]);
  }
}

void checkDxOnly(const Scene& scene) {
  assert(scene.activeSongSlot == 1);
  assert(scene.songs[0].positions[0].dx == 1);
  assert(scene.songs[1].positions[0].dx == 16);
  const auto& event = scene.dx.patterns[15].steps[15];
  assert(event.note == 127 && event.velocity == 83 && event.gate == 24);
  for (const auto& song : scene.songs) {
    assert(song.length == 1);
    for (auto pattern : song.positions[0].patterns) assert(pattern == -1);
  }
}

void checkExplicitSilence(MiniAcid& engine, const SongExportMap& map) {
  auto& manager = engine.sceneManager();
  auto& scene = manager.currentScene();
  manager.wipeToZero();
  scene.songExportMap = map;
  // These selected patterns contain notes, but neither SONG references them.
  scene.synthABanks[0].patterns[0].steps[0].note = 61;
  scene.synthBBanks[0].patterns[0].steps[0].note = 49;
  scene.drumBanks[0].patterns[0].voices[0].steps[0].hit = 1;
  const auto saved = manager.dumpCurrentScene();
  assert(engine.saveSceneAs("MapSilent"));
  const auto checkSilent = [&] {
    checkMap(scene.songExportMap);
    assert(scene.synthABanks[0].patterns[0].steps[0].note == 61);
    assert(scene.synthBBanks[0].patterns[0].steps[0].note == 49);
    assert(scene.drumBanks[0].patterns[0].voices[0].steps[0].hit);
    for (const auto& song : scene.songs) {
      assert(song.length == 1 && !song.positions[0].dx);
      for (auto pattern : song.positions[0].patterns) assert(pattern == -1);
    }
  };
  assert(manager.loadSceneJson(saved));
  checkSilent();
  assert(engine.loadSceneByName("MapLegacy"));
  assert(engine.loadSceneByName("MapSilent"));
  checkSilent();

  ArduinoJson::JsonDocument noSongs;
  assert(!ArduinoJson::deserializeJson(noSongs, saved));
  noSongs.remove("songs");
  for (bool mapped : {true, false}) {
    if (!mapped) noSongs.remove("smf1");
    std::string json;
    ArduinoJson::serializeJson(noSongs, json);
    for (bool evented : {true, false}) {
      assert(evented ? manager.loadScene(json) : manager.loadSceneJson(json));
      assert(scene.songExportMap.assigned == mapped);
      for (int track = 0; track < 3; ++track) assert(scene.songs[0].positions[0].patterns[track] == 0);
    }
  }
}

void checkMalformed(SceneManager& manager, const std::string& legacy) {
  const auto generation = manager.replaceGeneration();
  for (const char* value : {"null", "false", "0", "[]", "{}", R"("")",
           R"("0F0305000001170222042D06380743084E09")",
           R"("0F0305000001170222042D06380743084E097F00")",
           R"("0F0305000001170222042D06380743084E097Z")",
           R"("100305000001170222042D06380743084E097F")",
           R"("0F1005000001170222042D06380743084E097F")",
           R"("0F0310000001170222042D06380743084E097F")",
           R"("0F0305000001170222042D06380743084E107F")",
           R"("0F0305000001170222042D06380743084E0980")"}) {
    const auto bad = withMap(legacy, std::string("\"smf1\":") + value);
    assert(!manager.loadScene(bad));
    assert(!manager.loadSceneJson(bad));
    assert(manager.replaceGeneration() == generation);
    checkMap(manager.currentScene().songExportMap);
    checkDxOnly(manager.currentScene());
  }
  assert(!manager.loadScene(withMap(withMap(legacy, kMap), kMap)));
  checkMap(manager.currentScene().songExportMap);
}
}  // namespace

int main() {
  SD.setRoot(std::filesystem::current_path());
  SceneStorageSdl storage;
  assert(storage.setCurrentSceneName("MapLegacy"));
  MiniAcid engine(kSampleRate, &storage);
  engine.init();
  auto& manager = engine.sceneManager();
  auto& scene = manager.currentScene();
  manager.loadDefaultScene();
  const auto legacy = manager.dumpCurrentScene();
  assert(legacy.find("\"smf1\"") == std::string::npos);
  assert(legacy.find("\"dx") == std::string::npos);
  assert(!validSongExportMap(scene.songExportMap));
  assert(engine.saveSceneAs("MapLegacy"));

  const auto mapped = withMap(legacy, kMap);
  assert(manager.loadScene(mapped));
  assert(manager.dumpCurrentScene().find(kMap) != std::string::npos);
  checkMap(scene.songExportMap);
  const auto map = scene.songExportMap;
  checkExplicitSilence(engine, map);
  manager.wipeToZero();
  assert(!scene.songExportMap.assigned);
  // A project with only a DX reference in the second song still has song data.
  scene.songs[1].positions[0].dx = 16;
  assert(manager.loadScene(manager.dumpCurrentScene()));
  assert(!scene.songExportMap.assigned && scene.songs[1].positions[0].dx == 16);
  for (auto pattern : scene.songs[0].positions[0].patterns) assert(pattern == -1);
  scene.drumBanks[0].patterns[0].voices[0].steps[0].hit = 1;
  scene.synthABanks[0].patterns[0].steps[0].ghost = 1;
  scene.songs[0].positions[0].dx = 1;
  scene.dx.patterns[15].steps[15] = {127, 83, 24};
  manager.setActiveSongSlot(1);
  scene.songExportMap = map;
  for (auto& drum : scene.songExportMap.drums) drum.enabled = false;
  const auto streamed = manager.dumpCurrentScene();
  assert(streamed.find(kMap) != std::string::npos);
  ArduinoJson::JsonDocument doc;
  assert(manager.buildSceneDocument(doc));
  std::string document;
  ArduinoJson::serializeJson(doc, document);
  assert(document.find(kMap) != std::string::npos);
  const std::string* inputs[] = {&streamed, &document};
  for (const auto* json : inputs) {
    for (bool evented : {true, false}) {
      manager.wipeToZero();
      assert(evented ? manager.loadScene(*json) : manager.loadSceneJson(*json));
      checkMap(scene.songExportMap);
      checkDxOnly(scene);
      assert(scene.drumBanks[0].patterns[0].voices[0].steps[0].hit);
      assert(scene.synthABanks[0].patterns[0].steps[0].ghost);
      assert(evented ? manager.loadScene(legacy) : manager.loadSceneJson(legacy));
      assert(!scene.songExportMap.assigned);
      assert(!scene.songs[0].positions[0].dx && !scene.songs[1].positions[0].dx);
      for (const auto& song : scene.songs) assert(song.positions[0].patterns[0] == 0);
    }
  }

  assert(manager.loadScene(streamed));
  checkMalformed(manager, legacy);
  scene.songExportMap.dxChannel = scene.songExportMap.synthAChannel;
  assert(validSongExportMap(scene.songExportMap));  // Conflicts are an export decision.
  scene.songExportMap.drums[0] = {false, 16, 60};
  assert(!validSongExportMap(scene.songExportMap));
  std::string invalid;
  assert(!manager.writeSceneJson(invalid));
  assert(!manager.buildSceneDocument(doc));
  scene.songExportMap = map;

  assert(engine.saveSceneAs("MapSource"));
  scene.songExportMap.dxChannel = 12;
  scene.songs[1].positions[0].dx = 2;
  assert(engine.saveSceneAs("MapCopy"));
  assert(engine.loadSceneByName("MapSource"));
  checkMap(scene.songExportMap);
  checkDxOnly(scene);
  manager.setPage(1);
  assert(manager.currentPageIndex() == 1);
  checkMap(scene.songExportMap);
  checkDxOnly(scene);
  scene.songExportMap.dxChannel = 14;
  manager.setPage(0);
  assert(manager.currentPageIndex() == 0 && scene.songExportMap.dxChannel == 14);
  checkDxOnly(scene);
  manager.setActiveSongSlot(0);
  assert(scene.songExportMap.dxChannel == 14 && manager.song().positions[0].dx == 1);
  assert(engine.loadSceneByName("MapCopy"));
  assert(scene.songExportMap.dxChannel == 12 && scene.songs[1].positions[0].dx == 2);
  assert(engine.loadSceneByName("MapLegacy"));
  assert(!scene.songExportMap.assigned && !scene.songs[1].positions[0].dx);

  scene.songExportMap = map;
  auto blank = SceneManager::prepareBlankScene();
  assert(!blank.currentScene().songExportMap.assigned);
  checkMap(scene.songExportMap);
  manager.publishBlankScene(std::move(blank));
  assert(!scene.songExportMap.assigned);
  scene.songExportMap = map;
  manager.loadDefaultScene();
  assert(!scene.songExportMap.assigned);
}
