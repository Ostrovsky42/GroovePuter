// PROJECT > New opens the NEW PROJECT name dialog. Enter there creates the blank
// project under the typed name; Esc creates nothing; an existing name is refused
// and the dialog stays open (creating over it would clear that project).
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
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

  SceneStorageSdl storage;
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

  // 1. Enter on New opens the dialog and creates nothing.
  CHECK(ui.handleEvent(key('\n')));
  CHECK(page->dialog_type_ == ProjectPage::DialogType::NewProject);
  CHECK(!page->save_name_.empty());                       // prefilled, random
  CHECK(page->name_caret_ == page->save_name_.size());    // caret at the end
  CHECK(engine.currentSceneName() == "new-dialog-base");
  CHECK(engine.availableSceneNames() == before);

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

  // 8. A free name still creates.
  tryNew("Free-Name");
  CHECK(page->dialog_type_ == ProjectPage::DialogType::None);
  CHECK(engine.currentSceneName() == "Free-Name");

  // 9. Alt/Fn+digit while a name is typed: no page jump, no TEMPO, the digit is not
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
