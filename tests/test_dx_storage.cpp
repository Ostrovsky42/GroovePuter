#include <cassert>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <string>
#include "src/dsp/miniacid_engine.h"
#include "src/audio/pattern_paging.h"
#include "src/state/song_edit.h"
#include "src/phrase/phrase_song_insert.h"
#include "platform_sdl/scene_storage_sdl.h"

SerialMock Serial;
SDMock SD;

static std::string encode(const SceneManager& manager) {
  std::string out;
  assert(manager.writeSceneJson(out));
  return out;
}

int main() {
  namespace fs = std::filesystem;
  const auto previous = fs::current_path();
  const auto root = fs::temp_directory_path() /
      ("gp-dx-storage-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  assert(fs::create_directory(root));
  fs::current_path(root);
  SD.setRoot(root);
  SceneStorageSdl storage;
  assert(storage.setCurrentSceneName("DxSource"));
  MiniAcid engine(kSampleRate, &storage);
  engine.init();
  auto& manager = engine.sceneManager();
  auto& scene = manager.currentScene();
  manager.wipeToZero();
  const std::string legacy = encode(manager);
  assert(legacy.find("\"dx") == std::string::npos);
  // Local DX has a project tone of its own. Editing it while silent must
  // neither enable the voice nor change either of the two swappable synths.
  assert(!engine.dxLocalEnabled());
  assert(!engine.dxKnob(-1) && !engine.dxKnob(4));
  engine.adjustDxKnob(-1, 1);
  engine.resetDxKnob(4);
  for (int i = 0; i < 4; ++i) {
    const auto a = engine.synthParameter(0, i).value();
    const auto b = engine.synthParameter(1, i).value();
    assert(engine.dxKnob(i) && engine.dxKnob(i)->value() == Scene::kDefaultDxKnobs[i]);
    engine.adjustDxKnob(i, i + 1);
    assert(engine.dxKnob(i)->value() != Scene::kDefaultDxKnobs[i]);
    assert(engine.synthParameter(0, i).value() == a && engine.synthParameter(1, i).value() == b);
  }
  assert(!engine.dxLocalEnabled());
  const auto tone = scene.dxKnobs;
  const auto tuned = encode(manager);
  assert(tuned.find("\"dxk1\":[") != std::string::npos);
  for (int i = 0; i < 4; ++i) engine.resetDxKnob(i);
  assert(encode(manager) == legacy);
  assert(manager.loadScene(tuned) && scene.dxKnobs == tone);
  assert(manager.loadSceneJson(legacy.c_str()) && scene.dxKnobs == Scene::kDefaultDxKnobs);
  assert(manager.loadSceneJson(tuned.c_str()) && scene.dxKnobs == tone);
  assert(manager.loadScene(legacy) && scene.dxKnobs == Scene::kDefaultDxKnobs);
  for (const char* invalid : {"[800,0,400]", "[800,0,400,420,1]", "[800,1,400,420]",
                              "[800,true,400,420]", "null"}) {
    const auto bad = std::string("{\"dxk1\":") + invalid + "," + legacy.substr(1);
    assert(!manager.loadScene(bad) && !manager.loadSceneJson(bad.c_str()));
    assert(scene.dxKnobs == Scene::kDefaultDxKnobs);
  }
  scene.dx.selected = 15;
  scene.dx.muted = true;
  scene.dx.patterns[0].steps[0] = {1, 1, 1};
  scene.dx.patterns[15].steps[15] = {127, 127, 24};
  scene.dx.patterns[7].steps[5] = {0, 43, 9};
  scene.songs[0].positions[0].dx = 1;
  scene.songs[1].length = Song::kMaxPositions;
  scene.songs[1].positions[127].dx = 16;
  const DxTrack expected = scene.dx;
  const auto verify = [&] {
    assert(std::memcmp(&scene.dx, &expected, sizeof(expected)) == 0);
    assert(scene.songs[0].positions[0].dx == 1);
    assert(scene.songs[1].positions[127].dx == 16);
  };
  const std::string saved = encode(manager);
  assert(saved.find("\"dx1\":[") != std::string::npos);
  assert(manager.loadScene(legacy));
  assert(scene.dx.selected == 0 && !scene.dx.muted && !scene.dx.patterns[0].steps[0].note);
  assert(!scene.songs[0].positions[0].dx && !scene.songs[1].positions[127].dx);
  assert(manager.loadScene(saved));
  verify();
  assert(manager.loadSceneJson(saved.c_str()));
  verify();
  for (auto& pattern : scene.dx.patterns) {
    for (auto& step : pattern.steps) step = {127, 127, 24};
  }
  const auto dense = encode(manager);
  assert(manager.loadScene(dense) && encode(manager) == dense);
  assert(manager.loadScene(saved));
  verify();

  // Optional Melodies must round-trip through both parsers without replacing STEPS.
  scene.dxMelodies.slots[15] = std::make_shared<PhraseRuntime::RuntimeSynthEventBuffer>();
  auto& melody = *scene.dxMelodies.slots[15];
  melody.lengthTicks = 768;
  melody.count = 1;
  melody.events[0] = {400, 192, 72, 91};
  scene.dxMelodies.enabled = 1u << 15;
  const auto withMelody = encode(manager);
  assert(manager.loadScene(saved) && !scene.dxMelodyActive());
  assert(manager.loadScene(withMelody) && scene.dxMelodyActive());
  assert(scene.dxMelodies.slots[15]->events[0].startTick == 400);
  assert(manager.loadSceneJson(withMelody.c_str()) && scene.dxMelodyActive());
  assert(scene.dxMelodies.slots[15]->lengthTicks == 768);
  const auto encodedAgain = encode(manager);
  const auto dxRecord = [](const std::string& json) {
    const auto start = json.find("\"dxm1\":[");
    return json.substr(start, json.find(']', start) - start + 1);
  };
  assert(dxRecord(encodedAgain) == dxRecord(withMelody));
  verify();
  auto brokenMelody = withMelody;
  brokenMelody[brokenMelody.find("\"dxm1\":[\"") + 12] = 'X';
  assert(!manager.loadScene(brokenMelody) && !manager.loadSceneJson(brokenMelody.c_str()));
  assert(manager.loadScene(saved));
  // A broken DX event must fail before publishing any part of the scene.
  const auto begin = saved.find("\"dx1\":[") + 6;
  const auto end = saved.find(']', begin) + 1;
  for (const auto* invalid : {"[16,0]", "[0,2]", "[0,0,0,60,1]", "[0,0,256,60,100,18]",
                              "[0,0,0,128,100,18]", "[0,0,0,60,0,18]", "[0,0,0,60,100,25]",
                              "[0,0,0,60,100,0]", "[0,0,0,true,100,18]", "null",
                              "[0,0,0,60,100,18,0,61,100,18]"}) {
    std::string bad = saved;
    bad.replace(begin, end - begin, invalid);
    assert(!manager.loadScene(bad));
    assert(!manager.loadSceneJson(bad.c_str()));
    verify();
  }
  std::string badRow = saved;
  badRow.replace(badRow.find("\"dx\":16"), 7, "\"dx\":17");
  assert(!manager.loadScene(badRow));
  verify();

  for (int i = 0; i < 4; ++i) engine.adjustDxKnob(i, i + 1);
  assert(engine.saveSceneAs("DxSource"));
  for (int i = 0; i < 4; ++i) engine.resetDxKnob(i);
  assert(engine.saveSceneAs("DxCopy"));
  scene.dx.patterns[15].steps[15].note = 41;
  scene.songs[0].positions[0].dx = 2;
  assert(engine.saveSceneAs("DxCopy"));
  assert(engine.loadSceneByName("DxSource"));
  for (int i = 0; i < 4; ++i) assert(engine.dxKnob(i)->value() == tone[i]);
  assert(!engine.dxLocalEnabled());
  verify();
  assert(PatternPagingService::savePage(1, scene));
  assert(PatternPagingService::loadPage(1, scene));
  verify();
  engine.setDxLocalEnabled(true);
  assert(engine.loadSceneByName("DxCopy"));
  assert(engine.dxLocalEnabled());
  for (int i = 0; i < 4; ++i) assert(engine.dxKnob(i)->value() == Scene::kDefaultDxKnobs[i]);
  assert(scene.dx.patterns[15].steps[15].note == 41);
  assert(scene.songs[0].positions[0].dx == 2);

  manager.setActiveSongSlot(0);
  manager.insertSongRow(0);
  assert(!manager.song().positions[0].dx && manager.song().positions[1].dx == 2);
  manager.deleteSongRow(0);
  assert(manager.song().positions[0].dx == 2 && !manager.song().positions[1].dx);
  auto& song = manager.editSong();
  GroovePuterUndo::SongEdit::insertRow(song, 0);
  assert(!song.positions[0].dx && song.positions[1].dx == 2);
  GroovePuterUndo::SongEdit::deleteRow(song, 0);
  assert(song.positions[0].dx == 2 && !song.positions[1].dx);
  assert(PhraseCore::logicalSongLengthForInsert(song) == 1);
  manager.mergeSongs();
  assert(manager.song().length == 128 && manager.song().positions[127].dx == 16);
  manager.wipeToZero();
  assert(!scene.dx.patterns[15].steps[15].note && !scene.songs[0].positions[0].dx);
  scene.dx.patterns[0].steps[0].note = 44;
  manager.loadDefaultScene();
  assert(!scene.dx.patterns[0].steps[0].note);
  fs::current_path(previous);
  fs::remove_all(root);
}
