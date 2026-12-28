#include <bits/stdc++.h>
#define private public
#include "src/dsp/miniacid_engine.h"
#undef private
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"

SerialMock Serial;
SDMock SD;

struct ClearStorage final : SceneStorageSdl {
  struct Interrupted {};
  bool refuseStage = false;
  bool refuseScene = false;
  bool refuseCleanup = false;
  bool interruptAfterWrite = false;
  bool interruptAfterCommit = false;
  bool writeScene(const SceneManager& scene) override {
    if (refuseScene || !SceneStorageSdl::writeScene(scene)) return false;
    if (interruptAfterWrite) throw Interrupted{};
    return true;
  }
  bool clearSceneFiles(ClearPhase phase, bool recoveryOnly = false) override {
    if (interruptAfterCommit && phase == ClearPhase::Retire) throw Interrupted{};
    if (!SceneStorageSdl::clearSceneFiles(phase, recoveryOnly)) return false;
    return phase != ClearPhase::Stage || !refuseStage;
  }
  bool clearSceneAuto() override {
    return !refuseCleanup && SceneStorageSdl::clearSceneAuto();
  }
};

static std::map<std::string, std::string> projectFiles(
    const std::filesystem::path& directory) {
  std::map<std::string, std::string> files;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(directory)) {
    if (!entry.is_regular_file()) continue;
    std::ifstream input(entry.path(), std::ios::binary);
    files[entry.path().lexically_relative(directory).string()] =
        std::string(std::istreambuf_iterator<char>(input), {});
  }
  return files;
}

int main(int argc, char** argv) {
  namespace fs = std::filesystem;
  const bool clearSameProject = argc > 1 && std::string(argv[1]) == "clear";
  const auto root = fs::temp_directory_path() /
      ("gp-g6-new-reset-" + std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()));
  fs::create_directories(root);
  fs::current_path(root);
  SD.setRoot(root);

  ClearStorage storage;
  assert(storage.setCurrentSceneName("source"));
  MiniAcid engine(kSampleRate, &storage);
  engine.init();
  engine.setSongMode(false);
  // Include selected and nonselected material, in both voices.
  for (int slot : {0, 3}) {
    for (int voice = 0; voice < 2; ++voice) {
      engine.set303PatternIndex(voice, slot);
      PhraseRuntime::RuntimeSynthEventBuffer melody{};
      melody.lengthTicks = 8 * PhraseRuntime::kTicksPerBar;
      melody.count = 8;
      for (int bar = 0; bar < 8; ++bar) {
        auto& event = melody.events[bar];
        event.startTick = bar * PhraseRuntime::kTicksPerBar;
        event.durationSubticks = 48 * PhraseRuntime::kSubticksPerTick;
        event.note = 40 + voice * 12 + slot + bar;
        event.velocity = 100;
        event.probability = 100;
      }
      engine.workingMaterial_[voice].storeMelody(melody);
      assert(engine.acceptMaterialWorking(voice) == MiniAcid::AcceptResult::Accepted);
    }
  }
  assert(engine.saveSceneToStorage());
  assert(engine.loadSceneByName("source"));
  for (auto& bank : engine.sceneManager().currentScene().drumBanks) {
    for (auto& pattern : bank.patterns) {
      pattern.groove.swing = 0.48f;
      pattern.groove.humanize = 0.35f;
      pattern.lanes[0].targetParam = DRUM_AUTOMATION_REVERB_MIX;
      pattern.lanes[0].nodes[0].value = 0.88f;
      pattern.lanes[0].nodeCount = 1;
    }
  }
  const auto sourceFiles = projectFiles(root / "grooveputer" / "projects" / "source");

  if (clearSameProject) {
    assert(sourceFiles.size() == 4);
    assert(engine.autoSaveSceneRecovery());
    const auto dir = root / "grooveputer" / "patterns" / "source";
    // A copy of page 0 would reference missing page-2 melody payloads.
    Scene other{};
    other.synthABanks[0].patterns[1].steps[0].note = 67;
    assert(PatternPagingService::savePage(2, other));
    assert(PatternPagingService::loadPage(0, engine.sceneManager().currentScene()));
    std::ofstream(dir / "hgs_s01_test.bin") << "harmony";
    std::ofstream(dir / "keep.txt") << "unrelated";
    std::ofstream(root / "grooveputer_scene_name.txt.bak") << "previous-project";
    const auto original = projectFiles(root);
    for (int fault : {0, 1, 2}) {
      storage.refuseStage = fault == 0;
      storage.refuseScene = fault == 1;
      storage.refuseCleanup = fault == 2;
      assert(!engine.createNewSceneWithName("source"));
      assert(projectFiles(root) == original);
      assert(engine.sceneManager().currentScene().drumBanks[0].patterns[0].groove.swing == 0.48f);
      for (int v : {0, 1}) {
        assert(engine.readableWorkingMelody(v));
        for (int slot : {0, 3})
          assert(!engine.sceneManager().currentScene().materialSlots[v][slot].isFree());
      }
    }
    storage.refuseStage = storage.refuseScene = storage.refuseCleanup = false;
    // Simulate losing power once the blank JSON exists but before commit.
    storage.interruptAfterWrite = true;
    try {
      engine.createNewSceneWithName("source");
      assert(false);
    } catch (const ClearStorage::Interrupted&) {}
    storage.interruptAfterWrite = false;
    {
      SceneStorageSdl coldStorage;
      auto cold = std::make_unique<MiniAcid>(kSampleRate, &coldStorage);
      cold->init();
      assert(coldStorage.getCurrentSceneName() == "source");
      assert(cold->lastSceneLoadRecoveredAutosave());
      for (int v : {0, 1}) {
        assert(cold->readableWorkingMelody(v));
        for (int slot : {0, 3})
          assert(!cold->sceneManager().currentScene().materialSlots[v][slot].isFree());
      }
      assert(projectFiles(root) == original);
    }
    // An unrelated directory is not proof that the originals were parked.
    fs::create_directory(dir / "clear.writing");
    assert(!engine.createNewSceneWithName("source"));
    assert(projectFiles(root) == original);
    fs::remove(dir / "clear.writing");
    assert(engine.loadSceneByName("source"));
    for (int v : {0, 1}) {
      assert(engine.readableWorkingMelody(v));
      for (int slot : {0, 3})
        assert(!engine.sceneManager().currentScene().materialSlots[v][slot].isFree());
    }
  }

  const std::string target = clearSameProject ? "source" : "new-blank";
  const bool created = engine.createNewSceneWithName(target);
  unsigned stale = 0;
  for (const auto& voice : engine.sceneManager().currentScene().materialSlots) {
    for (const auto& descriptor : voice) {
      if (!descriptor.isFree()) ++stale;
    }
  }
  const bool loaded = engine.loadSceneByName(target);
  std::printf("G6_NEW_RESET action=%s created=%d stale=%u reload=%d\n",
              clearSameProject ? "clear" : "new", created, stale, loaded);
  if (!created || stale != 0 || !loaded) return 1;
  if (clearSameProject) {
    assert(!storage.hasSceneAuto());
    assert(projectFiles(root / "grooveputer" / "projects" / "source").empty());
    const auto dir = root / "grooveputer" / "patterns" / "source";
    assert(!fs::exists(dir / "page_02.gpp") && !fs::exists(dir / "hgs_s01_test.bin"));
    assert(fs::exists(dir / "keep.txt") && fs::exists(dir / "material_id.meta"));
    engine.sceneManager().currentScene().synthABanks[0].patterns[0].steps[0].note = 93;
    assert(engine.saveSceneToStorage());
    assert(engine.autoSaveSceneRecovery());
    storage.interruptAfterCommit = true;
    try {
      engine.createNewSceneWithName("source");
      assert(false);
    } catch (const ClearStorage::Interrupted&) {}
    storage.interruptAfterCommit = false;
    SceneStorageSdl coldStorage;
    auto cold = std::make_unique<MiniAcid>(kSampleRate, &coldStorage);
    cold->init();
    assert(!coldStorage.hasSceneAuto());
    assert(cold->sceneManager().currentScene().synthABanks[0].patterns[0].steps[0].note != 93);
    assert(!fs::exists(dir / "clear.done"));
  }
  for (const auto& bank : engine.sceneManager().currentScene().drumBanks) {
    for (const auto& pattern : bank.patterns) {
      assert(pattern.groove.swing == PatternGroove{}.swing);
      assert(pattern.groove.humanize == PatternGroove{}.humanize);
      for (const auto& lane : pattern.lanes) assert(lane.nodeCount == 0);
    }
  }
  for (const auto& voice : engine.sceneManager().currentScene().materialSlots) {
    for (const auto& descriptor : voice) assert(descriptor.isFree());
  }
  for (int voice = 0; voice < 2; ++voice) {
    assert(!engine.workingMaterial_[voice].holdsMelody());
  }
  if (!clearSameProject) {
    assert(projectFiles(root / "grooveputer" / "projects" / "source") == sourceFiles);
    assert(engine.loadSceneByName("source"));
  }
  fs::remove_all(root);
}
