// PROJECT > New opens the NEW PROJECT name dialog. Enter there creates the blank
// project under the typed name; Esc creates nothing; an existing name is refused
// and the dialog stays open (creating over it would clear that project).
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#define private public
#include "src/dsp/miniacid_engine.h"
#include "src/ui/pages/project_page.h"
#include "src/ui/miniacid_display.h"
#undef private

#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/input/performance_keyboard.h"
#include "src/input/musical_event_router.h"
#include "src/ui/project_page_ux.h"
#include "src/ui/ui_common.h"
#include "src/ui/workflow_mode.h"

SerialMock Serial;
SDMock SD;

namespace {

class NewProjectFaultStorage : public SceneStorageSdl {
 public:
  bool refuseWrite = false;
  int writeAttempts = 0;

  bool writeScene(const SceneManager& manager) override {
    ++writeAttempts;
    return !refuseWrite && SceneStorageSdl::writeScene(manager);
  }
};

std::string readFile(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

class NewGfx : public IGfx {
 public:
  void begin() override {}
  void clear(IGfxColor) override {}
  void drawPixel(int, int, IGfxColor) override {}
  void drawText(int, int, const char*) override {}
  void drawImage(int, int, const uint16_t*, int, int) override {}
  void drawRect(int, int, int, int, IGfxColor) override {}
  void drawCircle(int, int, int, IGfxColor) override {}
  void drawKnobFace(int, int, int, IGfxColor, IGfxColor) override {}
  void fillRect(int, int, int, int, IGfxColor) override {}
  void fillCircle(int, int, int, IGfxColor) override {}
  void drawLine(int32_t, int32_t, int32_t, int32_t, IGfxColor) override {}
  void setRotation(int) override {}
  void setTextColor(IGfxColor) override {}
  void setTextColor(uint16_t) override {}
  void setFont(GfxFont) override {}
  void startWrite() override {}
  void endWrite() override {}
  void flush() override {}
  int textWidth(const char* value) const override { return value ? std::strlen(value) : 0; }
  int fontHeight() const override { return 8; }
  int width() const override { return 240; }
  int height() const override { return 135; }
};

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::fprintf(stderr, "CHECK FAILED %s:%d: %s\n", __FILE__, __LINE__,  \
                   #cond);                                                   \
      std::abort();                                                          \
    }                                                                        \
  } while (0)

UIEvent key(char k) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.key = k;
  return e;
}
UIEvent scan(KeyScanCode sc) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.scancode = sc;
  return e;
}

// Names are compared as the storage lists them.
bool listed(MiniAcid& engine, const std::string& name) {
  const auto names = engine.availableSceneNames();
  for (const auto& n : names) if (n == name) return true;
  return false;
}

void canonicalNames() {
  using ProjectUx::canonicalSceneName;
  CHECK(canonicalSceneName("Zed-Lab") == "Zed-Lab");
  CHECK(canonicalSceneName("a__b") == "a_b");
  CHECK(canonicalSceneName("_x_") == "x");
  CHECK(canonicalSceneName("__") == "grooveputer_scene");
  CHECK(canonicalSceneName("") == "grooveputer_scene");
}

}  // namespace

int main() {
  canonicalNames();

  // A fresh working directory: the storage lists and checks files in the cwd.
  const auto root = std::filesystem::temp_directory_path() / "gp_test_project_new_dialog";
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root);
  std::filesystem::current_path(root);
  SD.setRoot(root);

  NewProjectFaultStorage storage;
  MiniAcid engine{44100.0f, &storage};
  CHECK(PatternPagingService::setProjectName("new-dialog-base"));
  CHECK(PatternPagingService::clearProjectPages());
  engine.init();
  CHECK(engine.saveSceneAs("new-dialog-base"));
  CHECK(engine.saveSceneAs("new-dialog-taken"));  // an existing project
  CHECK(engine.saveSceneAs("new-dialog-base"));   // back to the project under test
  CHECK(engine.currentSceneName() == "new-dialog-base");

  NewGfx gfx;
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay ui(gfx, engine, keyboard);
  AudioGuard guard;
  guard.lock = [](void*) {};
  guard.unlock = [](void*) {};
  guard.context = nullptr;
  ui.setAudioGuard(guard);
  ui.dismissSplash();
  ui.goToPage(WorkflowPages::kProject);
  ui.update();

  auto* page = static_cast<ProjectPage*>(ui.getPage_(WorkflowPages::kProject));
  CHECK(page != nullptr);
  page->section_ = ProjectPage::ProjectSection::Scenes;
  page->main_focus_ = ProjectPage::MainFocus::New;

  const std::vector<std::string> before = engine.availableSceneNames();

  // Save As must never become Save on the original, even after normalization.
  const auto originalWrites = storage.writeAttempts;
  const auto originalJson = readFile("new-dialog-base.json");
  page->main_focus_ = ProjectPage::MainFocus::SaveAs;
  CHECK(ui.handleEvent(key('a')));
  for (auto alias : {"new-dialog-base", "New-Dialog-Base", "_new-dialog-base_"}) {
    page->save_name_ = alias;
    CHECK(ui.handleEvent(key('\n')));
    CHECK(page->dialog_type_ == ProjectPage::DialogType::SaveAs);
    CHECK(page->save_dialog_focus_ == ProjectPage::SaveDialogFocus::Input);
    CHECK(storage.writeAttempts == originalWrites);
    CHECK(readFile("new-dialog-base.json") == originalJson);
  }
  CHECK(ui.handleEvent(scan(GROOVEPUTER_ESCAPE)));
  CHECK(ui.handleEvent(key('\n'))); // Ordinary Save still works.
  CHECK(storage.writeAttempts == originalWrites + 1);

  // Save As over a different project must be deliberate, even with held Enter.
  page->openSaveDialog();
  page->save_name_ = "new-dialog-taken";
  const auto attempts = storage.writeAttempts;
  CHECK(ui.handleEvent(key('\n')));
  CHECK(page->save_dialog_focus_ == ProjectPage::SaveDialogFocus::Replace);
  auto held = key('\n');
  held.repeat = true;
  CHECK(ui.handleEvent(held));
  CHECK(storage.writeAttempts == attempts);
  auto esc = key(0);
  esc.scancode = GROOVEPUTER_ESCAPE;
  CHECK(ui.handleEvent(esc));
  CHECK(engine.currentSceneName() == "new-dialog-base");
  CHECK(page->dialog_type_ == ProjectPage::DialogType::None);
  page->main_focus_ = ProjectPage::MainFocus::New;

  // Rename resolves names the same way as Save As. No hidden replacement,
  // including when only a recovery file reserves the destination.
  {
    const auto writes = storage.writeAttempts;
    const auto taken = readFile("new-dialog-taken.json");
    std::ofstream("reserved.json.bak") << "backup";
    page->openLoadDialog();
    CHECK(ui.handleEvent(key('r')));
    for (const char* name : {"_new-dialog-taken_", "RESERVED"}) {
      page->save_name_ = name;
      CHECK(ui.handleEvent(key('\n')));
      CHECK(page->dialog_type_ == ProjectPage::DialogType::Rename);
      CHECK(storage.writeAttempts == writes);
      CHECK(readFile("new-dialog-taken.json") == taken);
      CHECK(readFile("reserved.json.bak") == "backup");
      CHECK(engine.currentSceneName() == "new-dialog-base");
    }
    CHECK(ui.handleEvent(scan(GROOVEPUTER_ESCAPE)));
    CHECK(ui.handleEvent(scan(GROOVEPUTER_ESCAPE)));

    // A failed removal of the main file must not also remove its recovery.
    std::filesystem::create_directories("grooveputer/scenes");
    const char* recovery = "grooveputer/scenes/new-dialog-taken.auto.json";
    std::ofstream(recovery) << "last edits";
    page->openLoadDialog();
    CHECK(ui.handleEvent(scan(GROOVEPUTER_DOWN)));
    CHECK(page->scenes_[page->selection_index_] == "new-dialog-taken");
    CHECK(ui.handleEvent(key('x')));
    CHECK(ui.handleEvent(held));
    CHECK(page->delete_pending_);
    CHECK(ui.handleEvent(key('\n')));
    CHECK(!page->delete_pending_);
    CHECK(readFile(recovery) == "last edits");
    CHECK(ui.handleEvent(scan(GROOVEPUTER_ESCAPE)));
  }

  // 1. Enter on New opens the dialog and creates nothing.
  CHECK(ui.handleEvent(key('\n')));
  CHECK(page->dialog_type_ == ProjectPage::DialogType::NewProject);
  CHECK(!page->save_name_.empty());                       // prefilled, random
  CHECK(page->name_caret_ == page->save_name_.size());    // caret at the end
  CHECK(engine.currentSceneName() == "new-dialog-base");
  CHECK(engine.availableSceneNames() == before);

  const auto nameBefore = page->save_name_;
  auto altT = key('t');
  altT.alt = true;
  CHECK(ui.handleEvent(altT));
  CHECK(page->save_name_ == nameBefore);
  CHECK(page->dialog_type_ == ProjectPage::DialogType::NewProject);

  // 2. Typing replaces the prefill; Enter creates the blank project under it.
  for (std::size_t i = page->save_name_.size(); i > 0; --i) CHECK(ui.handleEvent(key('\b')));
  for (char c : std::string("Zed-Lab")) CHECK(ui.handleEvent(key(c)));
  CHECK(page->save_name_ == "Zed-Lab");
  CHECK(ui.handleEvent(key('\n')));
  CHECK(page->dialog_type_ == ProjectPage::DialogType::None);
  CHECK(engine.currentSceneName() == "Zed-Lab");
  CHECK(listed(engine, "Zed-Lab"));

  // 3. Esc on a fresh New dialog creates nothing.
  const std::vector<std::string> afterCreate = engine.availableSceneNames();
  CHECK(ui.handleEvent(key('\n')));
  CHECK(page->dialog_type_ == ProjectPage::DialogType::NewProject);
  CHECK(ui.handleEvent(key('x')));
  CHECK(ui.handleEvent(scan(GROOVEPUTER_ESCAPE)));
  CHECK(page->dialog_type_ == ProjectPage::DialogType::None);
  CHECK(engine.currentSceneName() == "Zed-Lab");
  CHECK(engine.availableSceneNames() == afterCreate);

  // 4. An existing name is refused: the dialog stays open, nothing is cleared.
  CHECK(ui.handleEvent(key('\n')));
  for (std::size_t i = page->save_name_.size(); i > 0; --i) CHECK(ui.handleEvent(key('\b')));
  for (char c : std::string("new-dialog-taken")) CHECK(ui.handleEvent(key(c)));
  CHECK(ui.handleEvent(key('\n')));
  CHECK(page->dialog_type_ == ProjectPage::DialogType::NewProject);
  CHECK(engine.currentSceneName() == "Zed-Lab");
  CHECK(listed(engine, "new-dialog-taken"));
  CHECK(ui.handleEvent(scan(GROOVEPUTER_ESCAPE)));
  CHECK(page->dialog_type_ == ProjectPage::DialogType::None);

  // Types `name` into a freshly opened New dialog (replacing the prefill) and presses Enter.
  const auto tryNew = [&](const std::string& name) {
    CHECK(ui.handleEvent(key('\n')));
    for (std::size_t i = page->save_name_.size(); i > 0; --i) CHECK(ui.handleEvent(key('\b')));
    for (char c : name) CHECK(ui.handleEvent(key(c)));
    CHECK(ui.handleEvent(key('\n')));
  };

  // 5. Same name in another letter case is refused (FAT would overwrite it).
  const std::vector<std::string> beforeCase = engine.availableSceneNames();
  tryNew("NEW-DIALOG-TAKEN");
  CHECK(page->dialog_type_ == ProjectPage::DialogType::NewProject);
  CHECK(ui.handleEvent(scan(GROOVEPUTER_ESCAPE)));
  CHECK(engine.availableSceneNames() == beforeCase);
  CHECK(engine.currentSceneName() == "Zed-Lab");

  // 6. The current project in another letter case is refused too.
  tryNew("zed-LAB");
  CHECK(page->dialog_type_ == ProjectPage::DialogType::NewProject);
  CHECK(ui.handleEvent(scan(GROOVEPUTER_ESCAPE)));
  CHECK(engine.currentSceneName() == "Zed-Lab");

  // 7. A name that exists only as a backup is refused (no project file at all).
  {
    std::ofstream backup("bak-only.json.bak");
    backup << "{}";
  }
  CHECK(!listed(engine, "bak-only"));
  tryNew("bak-only");
  CHECK(page->dialog_type_ == ProjectPage::DialogType::NewProject);
  CHECK(ui.handleEvent(scan(GROOVEPUTER_ESCAPE)));
  CHECK(engine.currentSceneName() == "Zed-Lab");
  CHECK(!listed(engine, "bak-only"));

  // Save As cannot silently take a backup-only name through Replace.
  page->openSaveDialog();
  page->save_name_ = "bak-only";
  CHECK(ui.handleEvent(key('\n')));
  CHECK(ui.handleEvent(key('\n')));
  CHECK(page->save_dialog_focus_ == ProjectPage::SaveDialogFocus::Input);
  CHECK(readFile("bak-only.json.bak") == "{}");
  CHECK(!listed(engine, "bak-only"));
  CHECK(ui.handleEvent(scan(GROOVEPUTER_ESCAPE)));

  // 8. Recoverable artefacts claim a name even when the JSON is missing.
  namespace fs = std::filesystem;
  const fs::path patternRoot = "grooveputer/patterns";
  const fs::path projectRoot = "grooveputer/projects";
  const fs::path sourcePage = patternRoot / "Zed-Lab/page_00.gpp";
  const fs::path legacyPage = patternRoot / "page_03.gpp";
  const std::string sourcePageBytes = readFile(sourcePage);
  CHECK(!sourcePageBytes.empty());
  const struct { const char* name; fs::path path; } orphans[] = {
      {"salvaged-page", patternRoot / "Salvaged-Page/page_03.gpp"},
      {"salvaged-slot", patternRoot / "Salvaged-Slot/page_03_b.gpp"},
      {"salvaged-melody", projectRoot / "Salvaged-Melody/melody/v0_g003.gpml"},
  };
  for (const auto& orphan : orphans) {
    fs::create_directories(orphan.path.parent_path());
    fs::copy_file(sourcePage, orphan.path);
    const int writesBefore = storage.writeAttempts;
    tryNew(orphan.name);
    CHECK(page->dialog_type_ == ProjectPage::DialogType::NewProject);
    CHECK(engine.currentSceneName() == "Zed-Lab");
    CHECK(storage.writeAttempts == writesBefore);
    CHECK(readFile(orphan.path) == sourcePageBytes);
    CHECK(ui.handleEvent(scan(GROOVEPUTER_ESCAPE)));
  }

  // 9. Failure preserves both the saved project and unsaved edits on an
  // off-zero resident page. The next Save still belongs to that page.
  auto& manager = engine.sceneManager();
  manager.setPage(2);
  engine.setCurrentPage(2);
  CHECK(engine.rebuildPatternRuntimeEventBank());
  auto& editedDrums = manager.editCurrentDrumPattern();
  editedDrums.voices[0].steps[1].hit = true;
  engine.setBpm(171.0f);
  CHECK(engine.saveSceneToStorage());
  editedDrums.voices[0].steps[2].hit = true;
  editedDrums.groove.swing = 0.56f;
  editedDrums.groove.humanize = 0.40f;
  editedDrums.lanes[0].targetParam = DRUM_AUTOMATION_REVERB_MIX;
  editedDrums.lanes[0].nodes[0].value = 0.88f;
  editedDrums.lanes[0].nodeCount = 1;
  engine.setBpm(166.0f);
  const auto revisionBefore = GroovePuterState::sceneRevisionSnapshot();
  const auto generationBefore = SceneManager::replaceGeneration();
  const auto savedJson = readFile("Zed-Lab.json");
  const auto savedPage = readFile(patternRoot / "Zed-Lab/page_02.gpp");
  storage.refuseWrite = true;
  tryNew("Retry-New");
  CHECK(page->dialog_type_ == ProjectPage::DialogType::NewProject);
  CHECK(engine.currentSceneName() == "Zed-Lab");
  CHECK(PatternPagingService::currentProjectName() == "Zed-Lab");
  CHECK(PatternPagingService::activePageIndex() == 2);
  CHECK(engine.currentPageIndex() == 2);
  CHECK(SceneManager::replaceGeneration() == generationBefore);
  CHECK(GroovePuterState::sceneRevisionSnapshot().currentRevision ==
        revisionBefore.currentRevision);
  CHECK(engine.projectBpm() == 166.0f);
  CHECK(manager.getCurrentDrumPattern().voices[0].steps[1].hit);
  CHECK(manager.getCurrentDrumPattern().voices[0].steps[2].hit);
  CHECK(manager.getCurrentDrumPattern().groove.swing == 0.56f);
  CHECK(manager.getCurrentDrumPattern().lanes[0].nodeCount == 1);
  CHECK(readFile("grooveputer_scene_name.txt") == "Zed-Lab");
  CHECK(readFile("Zed-Lab.json") == savedJson);
  CHECK(readFile(patternRoot / "Zed-Lab/page_02.gpp") == savedPage);
  CHECK(!fs::exists(patternRoot / "Retry-New/page_00.gpp"));
  CHECK(ui.handleEvent(scan(GROOVEPUTER_ESCAPE)));
  storage.refuseWrite = false;

  // Fail the real boot pointer update after the new JSON has been written.
  const fs::path pointerTemp = "grooveputer_scene_name.txt.tmp";
  fs::create_directory(pointerTemp);
  std::ofstream(pointerTemp / "blocker").put('x');
  tryNew("Retry-New");
  CHECK(page->dialog_type_ == ProjectPage::DialogType::NewProject);
  CHECK(engine.currentSceneName() == "Zed-Lab");
  CHECK(engine.projectBpm() == 166.0f);
  CHECK(readFile("grooveputer_scene_name.txt") == "Zed-Lab");
  CHECK(readFile("Zed-Lab.json") == savedJson);
  CHECK(!fs::exists("Retry-New.json"));
  CHECK(!fs::exists(patternRoot / "Retry-New/page_00.gpp"));
  CHECK(ui.handleEvent(scan(GROOVEPUTER_ESCAPE)));
  CHECK(fs::remove(pointerTemp / "blocker"));
  CHECK(fs::remove(pointerTemp));

  CHECK(engine.saveSceneToStorage());
  CHECK(readFile("Zed-Lab.json") != savedJson);
  CHECK(readFile(patternRoot / "Zed-Lab/page_02.gpp") != savedPage);
  Scene& savedScene = sceneTransactionScratch();
  CHECK(PatternPagingService::loadPage(2, savedScene, false));
  CHECK(savedScene.drumBanks[0].patterns[0].voices[0].steps[1].hit);
  CHECK(savedScene.drumBanks[0].patterns[0].voices[0].steps[2].hit);

  // 10. Retry the same name. A legacy unscoped page stays available for
  // recovery, and old hits, groove and automation do not follow the project.
  fs::copy_file(sourcePage, legacyPage);
  tryNew("Retry-New");
  CHECK(page->dialog_type_ == ProjectPage::DialogType::None);
  CHECK(engine.currentSceneName() == "Retry-New");
  CHECK(engine.currentPageIndex() == 0);
  CHECK(readFile(legacyPage) == sourcePageBytes);
  CHECK(!fs::exists(patternRoot / "Retry-New/page_03.gpp"));
  const auto checkBlankDrums = [&]() {
    const auto& blank = manager.getCurrentDrumPattern();
    CHECK(!blank.voices[0].steps[1].hit);
    CHECK(!blank.voices[0].steps[2].hit);
    CHECK(blank.groove.swing == PatternGroove{}.swing);
    CHECK(blank.groove.humanize == PatternGroove{}.humanize);
    CHECK(blank.lanes[0].nodeCount == 0);
  };
  checkBlankDrums();
  CHECK(engine.loadSceneByName("Retry-New"));
  CHECK(readFile(legacyPage) == sourcePageBytes);
  checkBlankDrums();

  // 11. Alt/Fn+digit while a name is typed: no page jump, no TEMPO, the digit is not
  //    typed, the name and the dialog stay. (Save As and Rename share the hook.)
  CHECK(ui.handleEvent(key('\n')));
  CHECK(page->dialog_type_ == ProjectPage::DialogType::NewProject);
  for (std::size_t i = page->save_name_.size(); i > 0; --i) CHECK(ui.handleEvent(key('\b')));
  for (char c : std::string("Mid-Name")) CHECK(ui.handleEvent(key(c)));
  UIEvent alt1 = key('1'); alt1.alt = true;
  UIEvent fn7 = key('7'); fn7.meta = true;
  UIEvent alt0 = key('0'); alt0.alt = true;
  (void)ui.handleEvent(alt1);
  (void)ui.handleEvent(fn7);
  (void)ui.handleEvent(alt0);
  CHECK(ui.currentPageIndex() == WorkflowPages::kProject);
  CHECK(!ui.global_midi_sync_overlay_.isVisible());
  CHECK(page->dialog_type_ == ProjectPage::DialogType::NewProject);
  CHECK(page->save_name_ == "Mid-Name");
  CHECK(ui.handleEvent(scan(GROOVEPUTER_ESCAPE)));
  CHECK(page->dialog_type_ == ProjectPage::DialogType::None);

  std::puts("PROJECT New dialog: PASS");
  return 0;
}
