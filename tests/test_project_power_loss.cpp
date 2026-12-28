// Interrupt actual filesystem promotions without returning to the caller or
// unwinding the engine. Each invocation has its own empty process state.
#include <cassert>
#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <fcntl.h>
#include <unistd.h>
#include "song_cell_source_common.h"
#include "scene_storage_cardputer.h"

SerialMock Serial;
SDMock SD;
namespace GroovePuterPlatform {
bool cardputerSdMounted() { return true; }
bool ensureCardputerSdMounted() { return true; }
}

namespace {
namespace fs = std::filesystem;
const char* cut = nullptr;
bool refuseDone = false;
void checkpoint(const char* phase) {
  if (cut && std::strcmp(cut, phase) == 0) std::_Exit(86);
}
bool ends(const char* path, const char* suffix) {
  const auto n = std::strlen(path), m = std::strlen(suffix);
  return n >= m && std::strcmp(path + n - m, suffix) == 0;
}
} // namespace

// The host SD adapter and SDL both use std::filesystem::rename. Observe its
// successful POSIX rename, including the gap while only the old pointer exists.
extern "C" int rename(const char* from, const char* to) noexcept {
  if (refuseDone && ends(to, "/clear.done")) {
    errno = EIO;
    return -1;
  }
  const int result = ::renameat(AT_FDCWD, from, AT_FDCWD, to);
  if (!result && cut) {
    if (ends(to, "/save-as.pending")) checkpoint("intent");
    if (ends(to, ".json.gpclear")) checkpoint("stage");
    if (ends(to, "/clear.writing")) checkpoint("writing");
    if (ends(to, "/clear.hold")) checkpoint("restoring");
    if (ends(to, "/page_00.gpp") && ends(from, ".tmp")) checkpoint("page");
    if (ends(to, "grooveputer_scene_name.txt.bak")) checkpoint("pointer-gap");
    if (ends(to, "grooveputer_scene_name.txt")) checkpoint("pointer");
    if (ends(to, "/clear.done")) checkpoint("done");
  }
  return result;
}

namespace {
template <class Backend>
struct Storage : Backend {
  bool clearSceneFiles(SceneStorage::ClearPhase phase, bool recoveryOnly = false) override {
    const bool ok = Backend::clearSceneFiles(phase, recoveryOnly);
    using Phase = SceneStorage::ClearPhase;
    if (ok && (phase == Phase::Retire || phase == Phase::RetireSave)) checkpoint("cleanup");
    return ok;
  }
};

void seed(MiniAcid& engine, const char* name, int bpm, int note) {
  assert(engine.createNewSceneWithName(name));
  engine.setSongMode(false);
  auto& scene = engine.sceneManager().currentScene();
  auto& cell = scene.synthABanks[0].patterns[0].steps[0].note;
  cell = note + 2;
  assert(PatternPagingService::savePage(2, scene));
  cell = note;
  scene.dx.selected = 14;
  scene.dx.patterns[14].steps[15].note = note + 2;
  scene.songs[0].positions[0].dx = 15;
  assert(PatternPagingService::savePage(0, scene));
  cellsrc::acceptMelody(engine, 3, cellsrc::makeMelody(note + 5));
  engine.set303PatternIndex(0, 0);
  engine.setBpm(bpm);
  assert(engine.saveSceneToStorage());
}

void check(MiniAcid& engine, int bpm, int resident, int base) {
  assert(engine.projectBpm() == bpm);
  auto& scene = engine.sceneManager().currentScene();
  auto& cell = scene.synthABanks[0].patterns[0].steps[0].note;
  assert(cell == resident);
  assert(scene.dx.selected == 14 && scene.songs[0].positions[0].dx == 15);
  assert(scene.dx.patterns[14].steps[15].note == resident + 2);
  assert(PatternPagingService::loadPage(2, scene));
  assert(cell == base + 2);
  assert(scene.dx.patterns[14].steps[15].note == resident + 2);
  assert(PatternPagingService::loadPage(0, scene));
  assert(cell == resident);
  assert(engine.isMelodySlot(0, 0, 3));
  cellsrc::Buffer melody{};
  assert(MelodyPromotion::loadMaterial(MelodyPromotion::defaultFileSystem(),
      PatternPagingService::currentProjectName(), {0, 3}, melody));
  assert(MelodyPromotion::sameMelody(melody, cellsrc::makeMelody(base + 5)));
}

template <class Backend>
void run(const std::string& action, const std::string& operation, const char* phase) {
  Storage<Backend> storage;
  if (action == "staged") storage.setCurrentSceneName("staged");
  MiniAcid engine(kSampleRate, &storage);
  const fs::path pending("grooveputer/save-as.pending");
  const bool damaged = action == "bad-crc" || action == "unreadable";
  if (damaged) {
    fs::rename(pending, "saved-intent");
    if (action == "bad-crc") {
      std::ifstream original("saved-intent", std::ios::binary);
      std::string record(std::istreambuf_iterator<char>(original), {});
      assert(record.size() > 5);
      record[0] ^= 1;
      std::ofstream(pending, std::ios::binary) << record;
    } else {
      fs::create_directory(pending);
    }
  }
  if (action == "interrupt-recovery")
    cut = !std::strcmp(phase, "pointer") ? "done" : "restoring";
  engine.init();
  assert(action != "interrupt-recovery");
  engine.setSongMode(false);
  if (damaged || action == "broken") {
    assert(storage.recoveryBlocked() && !storage.recoverySource());
    assert(!engine.savedProjectAvailable() && !engine.lastSceneLoadRecoveredAutosave());
    // Even after the card is repaired the fallback scene in RAM is unsafe.
    if (damaged) {
      fs::remove(pending);
      fs::rename("saved-intent", pending);
    }
    std::string serialized;
    assert(!storage.readScene(serialized));
    assert(!storage.readScene(engine.sceneManager()));
    assert(!storage.readSceneAuto(engine.sceneManager()));
    assert(!storage.writeScene("{}"));
    assert(!engine.saveSceneToStorage());
    assert(!engine.autoSaveSceneRecovery());
    assert(!engine.saveSceneAs("spare"));
    assert(!engine.loadSceneByName("neighbor"));
    assert(!engine.createNewSceneWithName("spare"));
    assert(!PatternPagingService::loadPage(0, engine.sceneManager().currentScene()));
    assert(!PatternPagingService::savePage(0, engine.sceneManager().currentScene()));
    assert(!PatternPagingService::removePage(0));
    if (damaged) assert(fs::exists(pending));
    return;
  }
  assert(!storage.recoveryBlocked());
  if (action == "first-cut") {
    assert(!engine.savedProjectAvailable());
    engine.setBpm(137);
    cut = phase;
    engine.saveSceneAs("target");
    assert(false && "first Save As did not reach cut point");
  }
  if (action == "first-boot") {
    const bool published = !std::strcmp(phase, "pointer");
    assert(engine.savedProjectAvailable() == published);
    assert(storage.getCurrentSceneName() == (published ? "target" : "grooveputer_scene"));
    if (published) assert(engine.projectBpm() == 137);
    assert(!fs::exists(pending));
    return;
  }
  if (action == "empty" || action == "staged") {
    if (action == "staged") assert(storage.getCurrentSceneName() == "staged");
    assert(!engine.savedProjectAvailable());
    assert(engine.saveSceneToStorage());
    return;
  }
  if (action == "valid") {
    assert(storage.getCurrentSceneName() == "source");
    assert(engine.lastSceneLoadRecoveredAutosave() == (operation == "auto"));
    check(engine, 100, 42, 42);
    return;
  }
  const bool replace = operation == "replace";
  const bool copy = operation == "copy" || replace;
  const bool autosave = operation == "auto";
  if (action == "seed") {
    seed(engine, "neighbor", 114, 65);
    seed(engine, "source", 100, 42);
    return;
  }
  if (action == "cut" || action == "retry") {
    if (replace) {
      seed(engine, "target", 105, 50);
      assert(engine.loadSceneByName("source"));
    }
    assert(storage.getCurrentSceneName() == "source");
    check(engine, 100, 42, 42);
    engine.setBpm(137);
    engine.sceneManager().currentScene().synthABanks[0].patterns[0].steps[0].note = 61;
    engine.sceneManager().currentScene().dx.patterns[14].steps[15].note = 63;
    if (action == "retry") {
      assert(!engine.saveSceneAs("source.json"));
      assert(storage.getCurrentSceneName() == "source");
      refuseDone = true;
      assert(engine.saveSceneAs("target"));  // pointer already published
      assert(!engine.saveSceneToStorage());
      assert(!engine.loadSceneByName("neighbor"));
      assert(storage.getCurrentSceneName() == "target");
      assert(fs::exists("grooveputer/patterns/target/clear.writing"));
      const auto scenes = fs::is_directory("grooveputer/scenes") ?
                          fs::path("grooveputer/scenes") : fs::path(".");
      std::ifstream pointer(scenes / "grooveputer_scene_name.txt");
      std::string name;
      assert(pointer >> name && name == "target");
      refuseDone = false;
      if (operation == "save") assert(engine.saveSceneToStorage());
      else assert(engine.loadSceneByName("neighbor"));
      assert(!storage.recoverySource());
      assert(engine.loadSceneByName("target"));
      check(engine, 137, 61, 42);
      assert(engine.loadSceneByName("source"));
      check(engine, 100, 42, 42);
      return;
    }
    cut = phase;
    // Exercise the storage transaction with a pre-existing destination even
    // when the user-facing Save As refuses occupied names.
    if (replace) {
      engine.syncSceneStateToManager();
      storage.restoreSceneSelection("target");
      PatternPagingService::saveProject(storage, engine.sceneManager(), 0, "source");
    } else if (copy) engine.saveSceneAs("target");
    else if (autosave) engine.autoSaveSceneRecovery();
    else engine.saveSceneToStorage();
    std::fprintf(stderr, "Cut point %s was not reached\n", phase);
    std::exit(2);
  }
  const bool committed = !std::strcmp(phase, "done") || !std::strcmp(phase, "cleanup") ||
                         (copy && !std::strcmp(phase, "pointer"));
  assert(storage.getCurrentSceneName() == (copy && committed ? "target" : "source"));
  assert(PatternPagingService::currentProjectName() == storage.getCurrentSceneName());
  assert(engine.lastSceneLoadRecoveredAutosave() == (autosave && committed));
  check(engine, committed ? 137 : 100, committed ? 61 : 42, 42);
  if (copy && !committed) assert(engine.sceneNameTaken("target") == replace);
  assert(!fs::exists("grooveputer/save-as.pending"));
  for (const auto& entry : fs::recursive_directory_iterator(".")) {
    const auto leaf = entry.path().filename().string();
    assert(leaf.rfind("clear.", 0) != 0 && !ends(leaf.c_str(), ".gpclear"));
  }
  // Boot one must not republish the pointer or repair anything via Save.
  if (action == "boot1") {
    const char* recovery = copy ? (committed ? "SAVE AS" : "ORIGINAL") :
                                 (committed ? "SAVED" : "PREV SAVE");
    assert(storage.recoverySource() && !std::strcmp(storage.recoverySource(), recovery));
    return;
  }
  assert(action == "boot2");
  assert(!storage.recoverySource());
  if (copy && !committed) {
    if (replace) {
      assert(engine.loadSceneByName("target"));
      check(engine, 105, 50, 50);
    } else {
      assert(engine.saveSceneAs("target"));
    }
  }
  assert(engine.saveSceneToStorage());
  assert(!storage.recoverySource());
  if (copy) {
    assert(engine.loadSceneByName("source"));
    check(engine, 100, 42, 42);
    assert(engine.loadSceneByName("target"));
    if (replace && !committed) check(engine, 105, 50, 50);
    else check(engine, committed ? 137 : 100, committed ? 61 : 42, 42);
  }
  assert(engine.loadSceneByName("neighbor"));
  check(engine, 114, 65, 65);
}
}  // namespace

int main(int argc, char** argv) {
  assert(argc == 5);
  SD.setRoot(fs::current_path());
  if (std::strcmp(argv[1], "card") == 0) run<SceneStorageCardputer>(argv[2], argv[3], argv[4]);
  else run<SceneStorageSdl>(argv[2], argv[3], argv[4]);
}
