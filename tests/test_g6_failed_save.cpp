#include <cassert>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <cstdio>
#include "song_cell_source_common.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
SerialMock Serial; SDMock SD;
class SaveFaultStorage final : public SceneStorageSdl {
public:
 struct Interrupted {};
 enum class AutoFault { None, Refuse, BeforeCommit, AfterCommit };
 AutoFault autoFault = AutoFault::None;
 bool failWrite=false, failCleanup=false, failRollback=false, interrupt=false;
 bool setCurrentSceneName(const std::string& name) override {
  if(failRollback && name=="source" && getCurrentSceneName()!="source") return false;
  return SceneStorageSdl::setCurrentSceneName(name);
 }
 unsigned writes=0, cleanups=0;
 bool writeScene(const SceneManager& manager) override {
  ++writes;
  if (failWrite || !SceneStorageSdl::writeScene(manager)) return false;
  if (interrupt) throw Interrupted{};
  return true;
 }
 bool clearSceneAuto() override {
  ++cleanups;
  return !failCleanup && SceneStorageSdl::clearSceneAuto();
 }
 bool writeSceneAuto(const SceneManager& manager) override {
  if (autoFault == AutoFault::Refuse || !SceneStorageSdl::writeSceneAuto(manager)) return false;
  if (autoFault == AutoFault::BeforeCommit) throw Interrupted{};
  return true;
 }
 bool clearSceneFiles(ClearPhase phase, bool recoveryOnly = false) override {
  if (recoveryOnly && phase == ClearPhase::RetireSave && autoFault == AutoFault::AfterCommit)
    throw Interrupted{};
  return SceneStorageSdl::clearSceneFiles(phase, recoveryOnly);
 }
};
static std::string read(const std::filesystem::path& p) {
 std::ifstream f(p);return {std::istreambuf_iterator<char>(f),{}};
}
static void checkAutosave(const std::filesystem::path& root, bool prior,
                          SaveFaultStorage::AutoFault fault) {
 namespace fs = std::filesystem;
 using Fault = SaveFaultStorage::AutoFault;
 fs::create_directories(root);
 fs::current_path(root);
 SD.setRoot(root);
 const auto page = root/"grooveputer/patterns/source/page_00.gpp";
 const auto otherPage = page.parent_path()/"page_02.gpp";
 const auto recovery = root/"source.auto.json";
 std::string mainJson, oldPage, oldRecovery, other;
 {
  SaveFaultStorage storage;
  assert(storage.setCurrentSceneName("source"));
  MiniAcid engine(kSampleRate, &storage);
  engine.init();
  engine.setSongMode(false);
  auto& scene = engine.sceneManager().currentScene();
  auto& note = scene.synthABanks[0].patterns[0].steps[0].note;
  note = 42;
  engine.setBpm(100);
  assert(engine.saveSceneAs("source"));
  mainJson = read(root/"source.json");
  assert(!mainJson.empty());
  assert(PatternPagingService::savePage(2, scene));
  assert(PatternPagingService::loadPage(0, scene));
  other = read(otherPage);
  assert(!other.empty());
  if (prior) {
   note = 46;
   engine.setBpm(110);
   assert(engine.autoSaveSceneRecovery());
   assert(PatternPagingService::residentPageUnchanged(0, scene));
   oldRecovery = read(recovery);
   assert(!oldRecovery.empty());
  }
  oldPage = read(page);
  assert(!oldPage.empty());
  note = 61;
  engine.setBpm(137);
  storage.autoFault = fault;
  if (fault == Fault::Refuse) {
   assert(!engine.autoSaveSceneRecovery());
   assert(note == 61 && engine.projectBpm() == 137);
   assert(!PatternPagingService::residentPageUnchanged(0, scene));
   assert(read(page) == oldPage && read(recovery) == oldRecovery);
  } else {
   try { engine.autoSaveSceneRecovery(); assert(false); }
   catch (const SaveFaultStorage::Interrupted&) {}
   if (fault == Fault::BeforeCommit) {
    // A power cut can leave either candidate truncated, even after close.
    std::ofstream(recovery) << "{";
    std::ofstream(page) << "partial";
   }
  }
 }
 // A fresh engine must recover through normal startup, without an explicit reload.
 SceneStorageSdl storage;
 MiniAcid cold(kSampleRate, &storage);
 cold.init();
 const bool committed = fault == Fault::AfterCommit;
 assert(storage.getCurrentSceneName() == "source");
 assert(cold.lastSceneLoadRecoveredAutosave() == (prior || committed));
 assert(cold.projectBpm() == (committed ? 137 : prior ? 110 : 100));
 assert(cold.sceneManager().currentScene().synthABanks[0].patterns[0].steps[0].note ==
        (committed ? 61 : prior ? 46 : 42));
 assert(read(root/"source.json") == mainJson && read(otherPage) == other);
 if (!committed) {
  assert(read(page) == oldPage && read(recovery) == oldRecovery);
  assert(fs::exists(recovery) == prior);
 } else {
  assert(read(page.string() + ".bak") == oldPage);
  assert(read(recovery.string() + ".bak") == oldRecovery);
 }
 assert(PatternPagingService::recoverClear(storage));
 assert(cold.saveSceneToStorage());
 assert(!storage.hasSceneAuto());
}
int main() {
 namespace fs=std::filesystem;
 auto root=fs::temp_directory_path()/("gp-g6-save-fault-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 using Fault = SaveFaultStorage::AutoFault;
 checkAutosave(root/"first", false, Fault::Refuse);
 checkAutosave(root/"second", true, Fault::Refuse);
 checkAutosave(root/"interrupted-first", false, Fault::BeforeCommit);
 checkAutosave(root/"interrupted-next", true, Fault::BeforeCommit);
 checkAutosave(root/"committed", true, Fault::AfterCommit);
 fs::create_directories(root);fs::current_path(root);SD.setRoot(root);
 SaveFaultStorage storage;assert(storage.setCurrentSceneName("source"));
 MiniAcid engine(kSampleRate,&storage);engine.init();engine.setSongMode(false);
 auto& note=engine.sceneManager().currentScene().synthABanks[0].patterns[0].steps[0].note;
 note=42;
 engine.setBpm(98);
 assert(engine.saveSceneAs("source"));
 engine.setBpm(156);
 note=61;
 auto source=read(root/"source.json");assert(!source.empty());
 storage.failWrite=true;unsigned cleanup=storage.cleanups;
 assert(!engine.saveSceneAs("source"));assert(storage.cleanups==cleanup);
 assert(read(root/"source.json")==source);assert(note==61);
 assert(!engine.saveSceneAs("refused-target"));
 assert(storage.getCurrentSceneName()=="source");
 assert(PatternPagingService::currentProjectName()=="source");
 assert(read(root/"grooveputer_scene_name.txt")=="source");assert(note==61);
 storage.failRollback=true;
 assert(!engine.saveSceneAs("rollback-io-failed"));
 assert(storage.getCurrentSceneName()=="source");
 assert(PatternPagingService::currentProjectName()=="source");
 assert(note==61);
 storage.failRollback=false;
 storage.failWrite=false;storage.failCleanup=true;cleanup=storage.cleanups;
 assert(!engine.saveSceneAs("source"));assert(storage.cleanups==cleanup+1);
 assert(note==61);assert(storage.getCurrentSceneName()=="source");
 // JSON and resident banks must still represent the same original generation.
 assert(read(root/"source.json")==source);
 storage.failCleanup=false;
 storage.interrupt=true;
 try { engine.saveSceneToStorage(); assert(false); }
 catch (const SaveFaultStorage::Interrupted&) {}
 storage.interrupt=false;
 assert(PatternPagingService::recoverClear(storage));
 assert(PatternPagingService::recoverClear(storage));
 assert(read(root/"source.json")==source);
 assert(engine.loadSceneByName("source"));
 assert(engine.projectBpm()==98);
 assert(engine.sceneManager().currentScene().synthABanks[0].patterns[0].steps[0].note==42);
 engine.sceneManager().currentScene().synthABanks[0].patterns[0].steps[0].note=61;
 assert(engine.saveSceneAs("source"));
 assert(engine.loadSceneByName("source"));
 assert(engine.sceneManager().currentScene().synthABanks[0].patterns[0].steps[0].note==61);
 assert(read(root/"source.json.bak")==source);
 const auto writesBeforeAlias = storage.writes;
 for (const char* alias : {"SOURCE", "source.json", "Source.json"}) {
   assert(!engine.saveSceneAs(alias));
   assert(storage.writes == writesBeforeAlias);
   assert(engine.currentSceneName() == "source");
   assert(PatternPagingService::currentProjectName() == "source");
   assert(read(root / "grooveputer_scene_name.txt") == "source");
 }

 // An existing Save As destination owns four independent Melody files.
 engine.setSongMode(false);
 for (int v : {0, 1}) for (int slot : {0, 3}) {
   engine.set303PatternIndex(v, slot);
   engine.workingMaterial_[v].storeMelody(cellsrc::makeMelody(45 + v * 12 + slot));
   assert(engine.acceptMaterialWorking(v) == MiniAcid::AcceptResult::Accepted);
 }
 assert(engine.saveSceneToStorage());
 const auto files = [&]() {
   std::map<std::string, std::string> values;
   for (auto& f : fs::recursive_directory_iterator(root / "grooveputer/projects/source")) {
     if (f.path().extension() == ".gpml") values[f.path().string()] = read(f.path());
   }
   return values;
 };
 const auto saved = files();
 assert(saved.size() == 4);
 const auto original = read(root/"source.json");
 GroovePuterMaterial::MaterialPublicationRecord pub{};
 pub.slot = 1;
 pub.pageIndex = 3;
 pub.storageGeneration = 8;
 pub.checksum = GroovePuterMaterial::checksumPublicationRecord(pub);
 assert(GroovePuterPlatform::saveMaterialPublication("source", 3, pub));
 assert(engine.createNewSceneWithName("other"));
 for (int failure=0; failure<2; ++failure) {
   storage.failWrite = failure == 0;
   storage.failCleanup = failure == 1;
   assert(!engine.saveSceneAs("source"));
   assert(storage.getCurrentSceneName()=="other");
   assert(PatternPagingService::currentProjectName()=="other");
   assert(read(root/"source.json")==original && files()==saved);
   GroovePuterMaterial::MaterialPublicationRecord restored{};
   assert(GroovePuterPlatform::loadMaterialPublication("source", 3, restored));
   assert(restored.checksum==pub.checksum);
 }
 storage.failWrite = storage.failCleanup = false;
 assert(engine.loadSceneByName("source"));
 for (int v : {0, 1}) {
   const auto* notes = engine.readableWorkingMelody(v);
   assert(notes && MelodyPromotion::sameMelody(*notes, cellsrc::makeMelody(48 + v * 12)));
 }
 puts("G6 write refusal, failed Save As rollback, cleanup refusal and recovery: PASS");
 return 0;
}
