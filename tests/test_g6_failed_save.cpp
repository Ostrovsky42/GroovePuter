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
 bool failWrite=false, failCleanup=false, failRollback=false, interrupt=false;
 bool failStage=false, cardLost=false;
 // The card answers again only after both the save and its rollback failed.
 bool clearSceneFiles(ClearPhase phase) override {
  if (phase != ClearPhase::Stage && cardLost) return false;
  return SceneStorageSdl::clearSceneFiles(phase) &&
      !(phase == ClearPhase::Stage && failStage);
 }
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
};
static std::string read(const std::filesystem::path& p) {
 std::ifstream f(p);return {std::istreambuf_iterator<char>(f),{}};
}
int main() {
 namespace fs=std::filesystem;
 auto root=fs::temp_directory_path()/("gp-g6-save-fault-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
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
 assert(!engine.saveSceneAs("SOURCE"));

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
 // The rollback itself can fail with the card. Whatever is written before the
 // next Save must neither block the parked files nor be thrown away by them.
 auto& scene = engine.sceneManager().currentScene();
 auto& live = scene.synthABanks[0].patterns[1].steps[0].note;
 for (int stage=0; stage<2; ++stage) {
   assert(engine.saveSceneToStorage());
   assert(engine.autoSaveSceneRecovery());
   live = 70 + stage;
   storage.cardLost = true;
   storage.failWrite = stage == 0;
   storage.failStage = stage == 1;
   assert(!engine.saveSceneToStorage());
   storage.cardLost = storage.failWrite = storage.failStage = false;
   // Leaving the page without a heal would fill the names the rollback needs.
   assert(!PatternPagingService::savePage(0, scene));
   assert(engine.autoSaveSceneRecovery());
   {
     SceneStorageSdl coldStorage;
     auto cold = std::make_unique<MiniAcid>(kSampleRate, &coldStorage);
     cold->init();
     assert(cold->lastSceneLoadRecoveredAutosave());
     assert(cold->sceneManager().currentScene().synthABanks[0].patterns[1].steps[0].note == 70 + stage);
   }
   assert(PatternPagingService::savePage(0, scene));
   assert(engine.saveSceneToStorage());
   assert(engine.loadSceneByName("source"));
   assert(live == 70 + stage);
 }
 // Storage normalises the typed name; it still is the open project, as before.
 live = 75;
 assert(engine.saveSceneAs("source.json"));
 assert(storage.getCurrentSceneName()=="source");
 assert(engine.loadSceneByName("source") && live == 75);
 puts("G6 write refusal, failed Save As rollback, cleanup refusal and recovery: PASS");
 return 0;
}
