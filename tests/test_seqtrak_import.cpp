#include <cstdlib>
#include "src/state/seqtrak_import.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <unistd.h>
#include <map>
#include "platform_sdl/scene_storage_sdl.h"
SerialMock Serial;
SDMock SD;
struct FailFs : MelodyPromotion::FileSystem {
  bool available() const override { return true; }
  bool exists(const char*) const override { return false; }
  bool write(const char*, const uint8_t*, size_t) override { return false; }
  bool read(const char*, std::vector<uint8_t>&) const override { return false; }
  bool rename(const char*, const char*) override { return false; }
  bool remove(const char*) override { return true; }
};
struct CorruptFs : MelodyPromotion::FileSystem {
  std::map<std::string, std::vector<uint8_t>> files;
  bool available() const override { return true; }
  bool exists(const char* path) const override { return files.count(path) != 0; }
  bool write(const char* path, const uint8_t* data, size_t size) override {
    files[path] = {data, data + size};
    return true;
  }
  bool read(const char* path, std::vector<uint8_t>& out) const override {
    auto i = files.find(path);
    if (i == files.end()) return false;
    out = i->second;
    out.back() ^= 1;
    return true;
  }
  bool rename(const char*, const char*) override { return false; }
  bool remove(const char* path) override {
    files.erase(path);
    return true;
  }
};
static void lock(void* ptr) {
  assert(!*static_cast<bool*>(ptr));
  *static_cast<bool*>(ptr) = true;
}
static void unlock(void* ptr) {
  assert(*static_cast<bool*>(ptr));
  *static_cast<bool*>(ptr) = false;
}
int main() {
  seqtrak::Snapshot s{};
  s.steps = 16;
  s.count = 1;
  s.raw[0] = {0, 60, 0, 60, 100, 64, 0, 120};
  SeqtrakImport::Buffer b{};
  uint16_t bad = 0;
  s.localPart = seqtrak::kNoSynth;
  assert(SeqtrakImport::convert(s, true, 60, b, bad) == SeqtrakImport::Error::InvalidEvent);
  s.localPart = 0;
  assert(SeqtrakImport::convert(s, true, 60, b, bad) == SeqtrakImport::Error::None);
  assert(b.count == 1 && b.events[0].startTick == 0 && b.events[0].durationSubticks == 384 &&
         b.events[0].velocity == 100);
  assert(SeqtrakImport::convert(s, false, 60, b, bad) == SeqtrakImport::Error::UnknownOrigin);
  s.raw[0][1] = 61;
  assert(SeqtrakImport::convert(s, true, 60, b, bad) == SeqtrakImport::Error::Inexact && bad == 0);
  s.raw[0][1] = 60;
  s.raw[0][7] = 121;
  assert(SeqtrakImport::convert(s, true, 60, b, bad) == SeqtrakImport::Error::Inexact);
  s.raw[0][7] = 120;
  s.raw[0][2] = 1;
  assert(SeqtrakImport::convert(s, true, 60, b, bad) == SeqtrakImport::Error::InvalidEvent);
  s.raw[0][2] = 0;
  s.steps = 13;
  assert(SeqtrakImport::convert(s, true, 60, b, bad) == SeqtrakImport::Error::InvalidLength);
  for (uint16_t steps : {16,32,64,128}) {
    s.steps = steps;
    const unsigned last = (steps - 1) * 120 + 60;
    s.raw[0] = {uint8_t(last / 128), uint8_t(last % 128), 0, 60, 100, 64, 0, 120};
    assert(SeqtrakImport::convert(s,true,60,b,bad)==SeqtrakImport::Error::None);
    assert(b.lengthTicks==steps*24 && b.events[0].startTick==(steps-1)*24);
    const auto before=b;
    ++s.raw[0][1];
    assert(SeqtrakImport::convert(s,true,60,b,bad)==SeqtrakImport::Error::OutOfBounds);
    assert(MelodyPromotion::sameMelody(before,b));
  }
  s.steps = 16;
  s.raw[0] = {0, 60, 0, 60, 100, 64, 0, 120};
  s.sessionId = 1;
  s.revision = 1;
  s.usbGeneration = 1;
  auto dir = (std::filesystem::temp_directory_path() / "gp-seqtrak-XXXXXX").string();
  const auto* created = mkdtemp(dir.data());
  assert(created);
  const std::filesystem::path root(created);
  std::filesystem::current_path(root);
  SD.setRoot(root);
  assert(PatternPagingService::setProjectName("seqtrak_import_test"));
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine{44100.0f, &storage};
  engine.init();
  auto& scene = engine.sceneManager().currentScene();
  scene.materialSlots[0][0].id = {42};
  GroovePuterMaterial::MaterialReference authority{{0, 0}, {42}};
  bool locked = false;
  AudioGuard guard{lock, unlock, &locked};
  SeqtrakImport::Preview pv{};
  assert(SeqtrakImport::preview(engine, guard, 0, s, true, 60, authority, pv) ==
         SeqtrakImport::Error::None);
  uint32_t receipt = 0xabcdef12;
  assert(GroovePuterUndo::undoOwner().commitRuntimePrepared(
      GroovePuterUndo::UndoKind::RuntimePhrase, receipt, [] {}));
  const auto original = scene.materialSlots[0][pv.slot];
  FailFs fail;
  const bool undoBefore = GroovePuterUndo::undoOwner().hasUndo();
  const auto undoKind = GroovePuterUndo::undoOwner().kind();
  assert(SeqtrakImport::commit(engine, guard, pv, s, false, fail) == SeqtrakImport::Error::Busy);
  assert(SeqtrakImport::commit(engine, guard, pv, s, true, fail) ==
         SeqtrakImport::Error::StorageFailure);
  assert(scene.materialSlots[0][pv.slot] == original && !locked);
  CorruptFs corrupt;
  assert(SeqtrakImport::commit(engine, guard, pv, s, true, corrupt) ==
         SeqtrakImport::Error::StorageFailure);
  assert(corrupt.files.empty() && scene.materialSlots[0][pv.slot] == original);
  scene.materialSlots[0][pv.slot].id = {99};
  assert(SeqtrakImport::commit(engine, guard, pv, s, true, fail) == SeqtrakImport::Error::Conflict);
  scene.materialSlots[0][pv.slot] = original;
  uint32_t retained = 0;
  assert(GroovePuterUndo::undoOwner().hasUndo() == undoBefore &&
         GroovePuterUndo::undoOwner().kind() == undoKind);
  assert(GroovePuterUndo::undoOwner().read(GroovePuterUndo::UndoKind::RuntimePhrase, retained) &&
         retained == receipt);
  auto altered = s;
  altered.revision++;
  assert(SeqtrakImport::commit(engine, guard, pv, altered, true, fail) ==
         SeqtrakImport::Error::Conflict);
  assert(scene.materialSlots[0][pv.slot] == original);
  auto& fs = MelodyPromotion::defaultFileSystem();
  assert(SeqtrakImport::commit(engine, guard, pv, s, true, fs) == SeqtrakImport::Error::None);
  assert(scene.materialSlots[0][pv.slot].kind == GroovePuterMaterial::MaterialKind::Melody);
  const int bank = pv.slot / Bank<SynthPattern>::kPatterns,
            pattern = pv.slot % Bank<SynthPattern>::kPatterns;
  GroovePuterMaterial::MaterialAddress address{
      0, static_cast<uint8_t>(songPatternFromPageBankIndex(pv.page, bank, pattern))};
  SeqtrakImport::Buffer loaded{};
  assert(MelodyPromotion::loadMaterial(fs, pv.project, address, loaded));
  assert(MelodyPromotion::sameMelody(loaded, pv.candidate));
  for (uint16_t steps : {32,64,128}) {
    s.steps=steps; ++s.revision;
    SeqtrakImport::Preview next{};
    assert(SeqtrakImport::preview(engine,guard,0,s,true,60,authority,next)==SeqtrakImport::Error::None);
    assert(SeqtrakImport::commit(engine,guard,next,s,true,fs)==SeqtrakImport::Error::None);
    const int nextBank=next.slot / Bank<SynthPattern>::kPatterns;
    const int nextPattern=next.slot % Bank<SynthPattern>::kPatterns;
    GroovePuterMaterial::MaterialAddress nextAddress{0,static_cast<uint8_t>(songPatternFromPageBankIndex(next.page,nextBank,nextPattern))};
    SeqtrakImport::Buffer again{};
    assert(MelodyPromotion::loadMaterial(fs,next.project,nextAddress,again));
    assert(MelodyPromotion::sameMelody(again,next.candidate));
    assert(again.lengthTicks==steps*24);
    assert(MelodyPromotion::loadMaterial(fs,pv.project,address,loaded));
    assert(MelodyPromotion::sameMelody(loaded,pv.candidate));
  }
  Scene reloaded{};
  assert(PatternPagingService::loadPage(pv.page, reloaded, false));
  for (int v = 0; v < Scene::kMaterialVoices; ++v)
    for (int i = 0; i < kPatternsPerPage; ++i)
      assert(scene.materialSlots[v][i] == reloaded.materialSlots[v][i]);
  assert(!locked);
  std::puts("conversion, failure and readback PASS");
}
