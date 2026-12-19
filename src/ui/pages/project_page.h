#pragma once

#include <cstdint>

#include "../ui_core.h"
#include "../ui_colors.h"
#include "../ui_utils.h"
#include "../midi_file_manager.h"
#include "../midi_import_screen.h"
#include <memory>
#include "help_dialog.h"
#include "src/audio/pattern_paging.h"
#include "src/state/scene_revision.h"

// withAudioGuard() is a header-defined template, so the toast declaration
// must be visible before the template is parsed without pulling ui_common.h
// and its complete rendering dependency graph into every ProjectPage user.
namespace UI {
void showToast(const char* msg, int durationMs);
}

class ProjectPage : public IPage, public IMultiHelpFramesProvider {
 public:
  ProjectPage(IGfx& gfx, MiniAcid& mini_acid, AudioGuard audio_guard);
  void draw(IGfx& gfx) override;
  void onEnter(int context = 0) override;
  bool handleEvent(UIEvent& ui_event) override;
  const std::string & getTitle() const override;
  // Save As, Rename and NEW PROJECT name dialogs own the digits while open.
  bool capturesTextEntry() const override {
    return dialog_type_ == DialogType::SaveAs || dialog_type_ == DialogType::Rename ||
           dialog_type_ == DialogType::NewProject;
  }

  std::unique_ptr<MultiPageHelpDialog> getHelpDialog() override;
  int getHelpFrameCount() const override;
  void drawHelpFrame(IGfx& gfx, int frameIndex, Rect bounds) const override;
  enum class ProjectSection { Scenes = 0, Device, Led, Midi };
  enum class MainFocus {
    Load = 0, SaveAs, New, ImportMidi, ExportMidi, ClearProject,
    VisualStyle, Volume,
    LedMode, LedSource, LedColor, LedBri, LedFlash, LedTest,
    UsbRole, MidiDevice, MidiOutput, MidiInputEnabled, MidiInputChannel,
    MidiInputTarget, MidiOutDest, SeqtrakBoot
  };

 private:
  enum class DialogType { None = 0, Load, SaveAs, ImportMidi, MidiImportTracks, MidiAdvance, ConfirmClear, Rename, NewProject };
  enum class DialogFocus { List = 0, Cancel };
  enum class SaveDialogFocus { Input = 0, Randomize, Save, Cancel };
  enum class MidiImportProfile { Clean = 0, Loud };
  enum class MidiAdvanceFocus {
      Mode = 0,
      StartPattern, AutoFind,
      FromBar, LengthBars,
      TrackMap,
      Import, Cancel,
      Count
  };

  int firstFocusInSection(int sectionIdx);
  int lastFocusInSection(int sectionIdx);
  bool focusInSection(int sectionIdx, int focusIdx);
  int sectionNextFocus(int section, int current, int delta);

  void refreshScenes();
  void openLoadDialog();
  void openSaveDialog();
  void closeDialog();
  void moveSelection(int delta);
  bool loadSceneAtSelection();
  void ensureSelectionVisible(int visibleRows);
  void randomizeSaveName();
  bool saveCurrentScene();
  bool createNewScene();          // Enter on New: opens the NEW PROJECT name dialog
  void openNewDialog();
  bool createNewSceneNamed();     // Enter in the NEW PROJECT dialog: creates with save_name_
  void openImportMidiDialog();
  void openMidiAdvanceDialog();
  void returnToMidiBrowser();
  bool importMidiAtSelection();
  bool exportMidiAtSelection();
  void drawMidiAdvanceDialog(IGfx& gfx);
  void drawMidiImportTracks(IGfx& gfx);
  bool handleMidiImportTracks(UIEvent& ui_event);
  void applyMidiImportScreen();
  void openConfirmClearDialog();
  void drawConfirmClearDialog(IGfx& gfx);
  bool clearProject();
  bool deleteSelectionInDialog();
  void openRenameDialog();
  bool renameSelectedScene();
  bool saveOwnName();
  bool handleSaveDialogInput(char key);
  void ensureMainFocusVisible(int visibleRows);
  template <typename F>
  void withAudioGuard(F&& fn) {
      const bool creatingNewProject = main_focus_ == MainFocus::New;
      const std::string sceneNameBefore = creatingNewProject
          ? mini_acid_.currentSceneName()
          : std::string();
      const std::string requestedNewProject = creatingNewProject
          ? save_name_
          : std::string();

      if (audio_guard_) audio_guard_(std::forward<F>(fn));
      else fn();
      GroovePuterState::markSceneMutated();

      const std::string sceneNameAfter = creatingNewProject
          ? mini_acid_.currentSceneName()
          : std::string();
      const bool newProjectRolledBack =
          creatingNewProject &&
          sceneNameAfter == sceneNameBefore &&
          !requestedNewProject.empty() &&
          requestedNewProject != sceneNameBefore;

      // Core New/Clear already commits the empty project's page and JSON.
      // Only an abandoned failed New still needs namespace cleanup here.
      bool lifecycleOk = true;
      if (newProjectRolledBack) {
        // A failed New may have created pages before its scene JSON is written.
        // A failed write returns to the original project; remove only the
        // abandoned target namespace without switching active project state.
        lifecycleOk = PatternPagingService::clearProjectPages(
            requestedNewProject);
      }

      if (!lifecycleOk) UI::showToast("Project cleanup failed", 1400);
  }

  void autoRouteMidi();
  bool adjustMidiInput(int delta);
  bool stepMidiOutDestination(int delta);
  bool stepSeqtrakBootView(int delta);

  IGfx& gfx_;
  MiniAcid& mini_acid_;
  AudioGuard audio_guard_;
  MainFocus main_focus_;
  ProjectSection section_ = ProjectSection::Scenes;
  DialogType dialog_type_;
  DialogFocus dialog_focus_;
  SaveDialogFocus save_dialog_focus_;
  MidiAdvanceFocus midi_advance_focus_ = MidiAdvanceFocus::Mode;
  int selection_index_;
  int scroll_offset_;
  int main_scroll_ = 0;
  // First visible row of the current settings section (MIDI has more rows than
  // the six that fit on screen).
  int section_row_offset_ = 0;
  bool loadError_;
  bool delete_pending_ = false;  // X pressed in Load: waiting for Enter
  uint8_t name_caret_ = 0;       // caret inside save_name_ (0..32)
  std::vector<std::string> scenes_;
  std::string midi_selected_path_;
  int midi_import_start_pattern_ = 0;
  int midi_import_from_bar_ = 0;
  int midi_import_length_bars_ = 16;
  MidiImportProfile midi_import_profile_ = MidiImportProfile::Loud;

  // Matrix Routing Masks
  // Heap while the IMPORT track list is open (page must stay <= 256 bytes).
  std::unique_ptr<MidiImportScreen::State> midi_import_screen_;
  uint16_t midi_mask_a_ = 0;
  uint16_t midi_mask_b_ = 0;
  uint16_t midi_mask_d_ = 0;
  int midi_map_cursor_ = 0; // 0-15, for TrackMap navigation

  bool midi_import_append_ = false;
  int midi_adv_scroll_ = 0;
  uint8_t midi_profile_preview_ = 0xFF;
  uint8_t midi_output_preview_ = 0xFF;
  uint8_t usb_role_preview_ = 0xFF;  // unset; otherwise the UsbBootRole being previewed
  bool activateUsbRole();
  std::string save_name_;
};

#if defined(ARDUINO) || defined(ESP_PLATFORM)
static_assert(sizeof(ProjectPage) <= 256,
              "Project page must leave enough contiguous DRAM for SD browsing");
#endif
