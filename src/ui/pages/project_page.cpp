#include "project_page.h"
#include "../../platform/cardputer_ble_midi.h"
#include "../arrangement_style.h"
#include "../ui_common.h"
#include "../ui_theme.h"
#include "../led_manager.h"
#include <algorithm>
#include <vector>
#ifdef ARDUINO
#include <SD.h>
#include "src/storage/data_root.h"
#endif
#if defined(ESP32) || defined(ESP_PLATFORM)
#include <esp_heap_caps.h>
#endif

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "../layout_manager.h"
#include "../screen_geometry.h"
#include "../help_dialog_frames.h"
#include "../ui_widgets.h"
#include "../midi_device_profile_ui.h"
#include "../midi_output_mode_ui.h"
#include "../midi_input_ui.h"
#include "src/audio/pattern_paging.h"
#include "src/build_identity_generated.h"
#include "src/midi/midi_device_capabilities.h"
#include "src/midi/midi_device_profile_descriptor.h"
#include "src/midi/midi_out_destination.h"
#include "src/midi/song_export_map_policy.h"
#include "src/platform/cardputer_midi_settings_session.h"
#include "src/platform/cardputer_midi_song_export.h"
#include "src/platform/cardputer_ui_session.h"
#include "../ui_input.h"
#include "src/platform/cardputer_usb_host_midi.h"
#include "src/platform/battery_status.h"
#include "src/platform/cardputer_usb_role_runtime.h"
#include "src/ui/save_probe.h"
#include "../project_page_ux.h"
#include "../hub_midi_bar_strip.h"
#include "../ui_utils.h"

namespace {
namespace ProfileUi = GroovePuterUi::MidiDeviceProfileUi;
namespace MidiOutputModeUi = GroovePuterUi::MidiOutputModeUi;
namespace InputUi = GroovePuterUi::MidiInputUi;
std::string generateMemorableName() {
  static const char* adjectives[] = {
    "bright", "calm", "clear", "cosmic", "crisp", "deep", "dusty", "electric",
    "faded", "gentle", "golden", "hollow", "icy", "lunar", "neon", "noisy",
    "punchy", "quiet", "rusty", "shiny", "soft", "spicy", "sticky", "sunny",
    "sweet", "velvet", "warm", "wild", "windy", "zippy"
  };
  static const char* nouns[] = {
    "amber", "aster", "bloom", "cactus", "canyon", "cloud", "comet", "desert",
    "echo", "ember", "feather", "forest", "glow", "groove", "harbor", "horizon",
    "meadow", "meteor", "mirror", "mono", "oasis", "orchid", "polaris", "ripple",
    "river", "shadow", "signal", "sky", "spark", "voyage"
  };
  constexpr int adjCount = sizeof(adjectives) / sizeof(adjectives[0]);
  constexpr int nounCount = sizeof(nouns) / sizeof(nouns[0]);
  int adjIdx = rand() % adjCount;
  int nounIdx = rand() % nounCount;
  std::string name = adjectives[adjIdx];
  name.push_back('-');
  name += nouns[nounIdx];
  return name;
}

struct TapeColor {
    const char* name;
    Rgb8 rgb;
};

static const TapeColor TAPE_PALETTE[] = {
    {"Amber",    {255, 128, 0}},
    {"WarmTape", {255, 100, 50}},
    {"Violet",   {180, 100, 255}},
    {"Mint",     {100, 255, 180}},
    {"Ice",      {100, 200, 255}},
    {"Rose",     {255, 100, 150}}
};

static const char* LED_MODE_NAMES[] = {"Off", "StepTrig", "Beat", "MuteState"};
static const char* VOICE_ID_NAMES[] = {"303A", "303B", "Kick", "Snare", "HatC", "HatO", "TomM", "TomH", "Rim", "Clap"};
// Raw 0..255 LED brightness steps (the scene stores the raw value; the UI shows a percentage).
// The ladder reaches full scale: it used to stop at 90 (35%).
static const uint8_t BRI_STEPS[] = {10, 25, 40, 60, 90, 130, 180, 255};
static constexpr int BRI_STEP_COUNT = static_cast<int>(sizeof(BRI_STEPS) / sizeof(BRI_STEPS[0]));
static const uint16_t FLASH_STEPS[] = {20, 40, 60, 90};

// The Theme row keeps its place in the list but shares the single-theme
// selector: CLEAN is the only product theme.
VisualStyle nextStyle(VisualStyle style) {
  return UI::nextThemeStyle(style);
}

VisualStyle prevStyle(VisualStyle style) {
  return UI::previousThemeStyle(style);
}

const char* sectionName(int section) {
  switch (section) {
    case 0: return "SCENES";
    case 1: return "DEVICE";
    case 2: return "LED";
    case 3: return "MIDI";
    default: return "SCENES";
  }
}

void sectionRange(int section, int& first, int& last) {
  switch (section) {
    case 0: // scenes
      first = (int)ProjectPage::MainFocus::Load;
      last = (int)ProjectPage::MainFocus::ClearProject;
      return;
    case 1: // device
      first = (int)ProjectPage::MainFocus::VisualStyle;
      last = (int)ProjectPage::MainFocus::Generation;
      return;
    case 2: // led
      first = (int)ProjectPage::MainFocus::LedMode;
      last = (int)ProjectPage::MainFocus::LedTest;
      return;
    case 3: // midi
      first = (int)ProjectPage::MainFocus::UsbRole;
      last = (int)ProjectPage::MainFocus::SeqtrakBoot;
      return;
    default:
      first = 0;
      last = 2;
      return;
  }
}


} // namespace

ProjectPage::ProjectPage(IGfx& gfx, MiniAcid& mini_acid, AudioGuard audio_guard)
  : gfx_(gfx), mini_acid_(mini_acid), audio_guard_(audio_guard),
    main_focus_(MainFocus::Load),
    dialog_type_(DialogType::None),
    dialog_focus_(DialogFocus::List),
    save_dialog_focus_(SaveDialogFocus::Input),
    selection_index_(0),
    scroll_offset_(0),
    loadError_(false) {}

void ProjectPage::refreshScenes() {
  scenes_ = mini_acid_.availableSceneNames();
  if (scenes_.empty()) {
    selection_index_ = 0;
    scroll_offset_ = 0;
    return;
  }
  if (selection_index_ < 0) selection_index_ = 0;
  int maxIdx = static_cast<int>(scenes_.size()) - 1;
  if (selection_index_ > maxIdx) selection_index_ = maxIdx;
  if (scroll_offset_ < 0) scroll_offset_ = 0;
  if (scroll_offset_ > maxIdx) scroll_offset_ = maxIdx;
}

void ProjectPage::openLoadDialog() {
  dialog_type_ = DialogType::Load;
  dialog_focus_ = DialogFocus::List;
  selection_index_ = 0;
  scroll_offset_ = 0;
  loadError_ = false;
  if (scenes_.empty()) refreshScenes();
  std::string current = mini_acid_.currentSceneName();
  for (size_t i = 0; i < scenes_.size(); ++i) {
    if (scenes_[i] == current) {
      selection_index_ = static_cast<int>(i);
      break;
    }
  }
  scroll_offset_ = selection_index_;
}

void ProjectPage::openSaveDialog() {
  dialog_type_ = DialogType::SaveAs;
  save_dialog_focus_ = SaveDialogFocus::Input;
  save_name_ = mini_acid_.currentSceneName();
  if (save_name_.empty()) save_name_ = generateMemorableName();
  name_caret_ = static_cast<uint8_t>(save_name_.size());
}

// Enter on the Save row: save under the current name; only an unnamed
// project falls through to the name prompt.
bool ProjectPage::saveOwnName() {
  const std::string current = mini_acid_.currentSceneName();
  if (current.empty()) {
    openSaveDialog();
    return true;
  }
  save_name_ = current;
  return saveCurrentScene();
}

void ProjectPage::openRenameDialog() {
  if (scenes_.empty() || selection_index_ < 0 ||
      selection_index_ >= static_cast<int>(scenes_.size())) return;
  dialog_type_ = DialogType::Rename;
  save_dialog_focus_ = SaveDialogFocus::Input;
  save_name_ = scenes_[selection_index_];
  name_caret_ = static_cast<uint8_t>(save_name_.size());
}

// Rename the project at selection_index_ to save_name_. The scene file, its
// autosave and its pattern pages move; nothing about the formats changes.
bool ProjectPage::renameSelectedScene() {
  if (selection_index_ < 0 || selection_index_ >= static_cast<int>(scenes_.size())) {
    dialog_type_ = DialogType::Load;
    return true;
  }
  const std::string oldName = scenes_[selection_index_];
  if (save_name_.empty()) { UI::showToast("Name is empty", 1200); return true; }
  const std::string newName = ProjectUx::canonicalSceneName(save_name_);
  if (newName == oldName) { dialog_type_ = DialogType::Load; return true; }
  if (mini_acid_.sceneNameTaken(newName)) {
    UI::showToast("NAME IN USE: PICK ANOTHER", 1600);
    return true;
  }

  const std::string oldPath = GROOVEPUTER_DATA_ROOT "/scenes/" + oldName + ".json";
  const std::string oldAuto = GROOVEPUTER_DATA_ROOT "/scenes/" + oldName + ".auto.json";
  const std::string newPath = GROOVEPUTER_DATA_ROOT "/scenes/" + newName + ".json";
  const std::string newAuto = GROOVEPUTER_DATA_ROOT "/scenes/" + newName + ".auto.json";
  bool ok = false;
  if (oldName == mini_acid_.currentSceneName()) {
    // The open project: Save As writes the new scene and copies pages and
    // makes it current; the old files are then removed.
    bool saved = false;
    const auto saveUnderGuard = [&]() { saved = mini_acid_.saveSceneAs(newName); };
    if (audio_guard_) audio_guard_(saveUnderGuard);
    else saveUnderGuard();
    if (saved) {
      SD.remove(oldPath.c_str());
      SD.remove(oldAuto.c_str());
      PatternPagingService::clearProjectPages(oldName);
      ok = true;
    }
  } else if (SD.rename(oldPath.c_str(), newPath.c_str())) {
    if (SD.exists(oldAuto.c_str())) SD.rename(oldAuto.c_str(), newAuto.c_str());
    if (PatternPagingService::copyProjectPages(oldName, newName)) {
      PatternPagingService::clearProjectPages(oldName);
      ok = true;
    } else {
      SD.rename(newPath.c_str(), oldPath.c_str());
      if (SD.exists(newAuto.c_str())) SD.rename(newAuto.c_str(), oldAuto.c_str());
    }
  }
  dialog_type_ = DialogType::Load;
  save_dialog_focus_ = SaveDialogFocus::Input;
  if (!ok) {
    UI::showToast("Rename failed", 1400);
    return true;
  }
  refreshScenes();
  for (size_t i = 0; i < scenes_.size(); ++i) {
    if (scenes_[i] == newName) { selection_index_ = static_cast<int>(i); break; }
  }
  ensureSelectionVisible(10);
  UI::showToast("Project renamed", 1000);
  return true;
}

void ProjectPage::openImportMidiDialog() {
  GroovePuterUi::midiFileManager().open();
  midi_selected_path_.clear();
  dialog_type_ = DialogType::ImportMidi;
  dialog_focus_ = DialogFocus::List;
  selection_index_ = 0;
  scroll_offset_ = 0;
  midi_import_start_pattern_ = 0;
  midi_import_from_bar_ = 0;
  midi_import_length_bars_ = 16;
  midi_mask_a_ = 0;
  midi_mask_b_ = 0;
  midi_mask_d_ = 0;
  midi_import_append_ = false;
}

void ProjectPage::openMidiAdvanceDialog() {
  char selectedPath[GroovePuterUi::MidiFileManager::kPathBytes]{};
  if (!GroovePuterUi::midiFileManager().selectedFilePath(
          selectedPath, sizeof(selectedPath))) {
    UI::showToast("Select a MIDI file", 900);
    return;
  }

  midi_selected_path_ = selectedPath;
  midi_target_ = MidiTarget::Manual;
  midi_confirm_bars_ = 0;
  midi_advance_focus_ = MidiAdvanceFocus::Mode;
  midi_adv_scroll_ = 0;

  UI::showToast("Scanning MIDI...");
  MidiImporter importer(mini_acid_);
  MidiImporter::ScanResult& midiScan =
      GroovePuterUi::midiFileManager().beginImportScan();
  midiScan = importer.scanFile(midi_selected_path_);
  if (!midiScan.valid) {
    returnToMidiBrowser();
    UI::showToast("IMPORT: NO NOTES IN FILE", 1200);
    return;
  }
  midi_import_length_bars_ = midiScan.estimatedBars > 0 ? midiScan.estimatedBars : 16;
  midi_import_screen_.reset(new (std::nothrow) MidiImportScreen::State());
  if (!midi_import_screen_) {
    returnToMidiBrowser();
    UI::showToast("IMPORT: OUT OF MEMORY", 1200);
    return;
  }
  MidiImportScreen::reset(*midi_import_screen_, midiScan.estimatedBars);
  for (int i = 0; i < 16; ++i) {
    const auto& ci = midiScan.channels[i];
    if (!ci.used()) continue;
    MidiImportScreen::addRow(*midi_import_screen_, static_cast<uint8_t>(i + 1),
                             ci.noteCount, ci.minNote, ci.maxNote,
                             ci.trackName, ci.barMask);
  }
  MidiImportScreen::assignInitialTargets(*midi_import_screen_);
  dialog_type_ = DialogType::MidiImportTracks;
}

// Targets -> channel masks and the bar range -> importer settings.
void ProjectPage::applyMidiImportScreen() {
  const MidiImportScreen::Masks m = MidiImportScreen::buildMasks(*midi_import_screen_);
  midi_mask_a_ = m.a;
  midi_mask_b_ = m.b;
  midi_mask_d_ = m.d;
  MidiImportScreen::rangeToSettings(*midi_import_screen_, midi_import_from_bar_,
                                    midi_import_length_bars_);
}

bool ProjectPage::handleMidiImportTracks(UIEvent& ui_event) {
  if (!midi_import_screen_) { returnToMidiBrowser(); return true; }
  MidiImportScreen::State& st = *midi_import_screen_;
  constexpr uint8_t kVisible = 7;
  if (ui_event.scancode == GROOVEPUTER_ESCAPE || ui_event.key == '\b') {
    returnToMidiBrowser();
    return true;
  }
  if (ui_event.scancode == GROOVEPUTER_UP) { MidiImportScreen::moveRow(st, -1, kVisible); return true; }
  if (ui_event.scancode == GROOVEPUTER_DOWN) { MidiImportScreen::moveRow(st, 1, kVisible); return true; }
  if (ui_event.scancode == GROOVEPUTER_LEFT) { MidiImportScreen::moveBar(st, -1); return true; }
  if (ui_event.scancode == GROOVEPUTER_RIGHT) { MidiImportScreen::moveBar(st, 1); return true; }
  const char key = ui_event.key;
  if (key == 't' || key == 'T') { MidiImportScreen::cycleTarget(st); return true; }
  if (key == 's' || key == 'S') { MidiImportScreen::setRangeStart(st); return true; }
  if (key == 'e' || key == 'E') { MidiImportScreen::setRangeEnd(st); return true; }
  if (key == '\t') {
    // Old settings dialog (profile, target pattern, APPEND), seeded from here.
    applyMidiImportScreen();
    midi_import_screen_.reset();
    dialog_type_ = DialogType::MidiAdvance;
    return true;
  }
  if (key == '\n' || key == '\r') {
    if (ui_event.repeat) return true;
    const char clash = MidiImportScreen::clashSynth(st);
    if (clash == 'A') { UI::showToast("IMPORT: TWO TRACKS ON A", 1200); return true; }
    if (clash == 'B') { UI::showToast("IMPORT: TWO TRACKS ON B", 1200); return true; }
    if (!MidiImportScreen::buildMasks(st).any()) {
      UI::showToast("IMPORT: NO TRACK SELECTED", 1200);
      return true;
    }
    applyMidiImportScreen();
    return importMidiAtSelection();
  }
  return true;
}

void ProjectPage::drawMidiImportTracks(IGfx& gfx) {
    const auto skin = UI::arrangementStyle();
  using namespace MidiImportScreen;
  if (!midi_import_screen_) return;
  const State& st = *midi_import_screen_;
  UI::publishShellInfo("T TARGET  S/E BARS  ENT IMPORT  ESC");

  const int fh = gfx.fontHeight();
  const int cw = gfx.textWidth("0");
  const int rowH = fh + 2;
  const int top = Layout::CONTENT.y;
  const int xNum = 2;
  const int xName = xNum + 3 * cw;
  const int xCh = xName + 7 * cw;
  const int xN = xCh + 3 * cw;
  const int xRange = xN + 4 * cw;
  const int xStrip = xRange + 8 * cw;
  const int xTarget = Layout::SCREEN_W - 4 - 5 * cw;
  const int stripW = xTarget - 4 - xStrip;
  const int bars = st.fileBars;
  const int cellW = std::max(1, stripW / std::max(1, bars));
  char buf[24];

  gfx.setTextColor(skin.secondary);
  gfx.drawText(xNum, top, "#");
  gfx.drawText(xName, top, "NAME");
  gfx.drawText(xCh, top, "CH");
  gfx.drawText(xN, top, "N");
  gfx.drawText(xRange, top, "RANGE");
  std::snprintf(buf, sizeof(buf), "B%d %d-%d", st.barCursor + 1, st.rangeStart + 1, st.rangeEnd + 1);
  gfx.drawText(xStrip, top, buf);
  gfx.drawText(xTarget, top, "TARGET");

  const int rowsTop = top + fh + 1;
  const int visible = 7;
  uint8_t cells[kMaxBars];
  for (int v = 0; v < visible; ++v) {
    const int i = st.scroll + v;
    if (i >= st.count) break;
    const Row& r = st.rows[i];
    const int y = rowsTop + v * rowH;
    if (i == st.cursor) gfx.fillRect(0, y - 1, Layout::SCREEN_W - 3, rowH, skin.cellOff);

    IGfxColor tc = skin.secondary;
    if (r.target == Target::A) tc = skin.voiceA;
    else if (r.target == Target::B) tc = skin.voiceB;
    else if (r.target == Target::Drums) tc = skin.warning;
    const bool clash = rowClashes(st, static_cast<uint8_t>(i));

    gfx.setTextColor(skin.text);
    std::snprintf(buf, sizeof(buf), "%d", i + 1);
    gfx.drawText(xNum, y, buf);
    if (clash) {
      gfx.setTextColor(skin.warning);
      gfx.drawText(0, y, "!");
    }
    gfx.setTextColor(skin.text);
    gfx.drawText(xName, y, r.name[0] ? r.name : "-");
    std::snprintf(buf, sizeof(buf), "%d", r.channel);
    gfx.drawText(xCh, y, buf);
    if (r.noteCount < 1000) std::snprintf(buf, sizeof(buf), "%d", r.noteCount);
    else std::snprintf(buf, sizeof(buf), "%dk", std::min(r.noteCount / 1000, 99));
    gfx.drawText(xN, y, buf);
    char n1[8], n2[8];
    formatNoteName(r.minNote, n1, sizeof(n1));
    formatNoteName(r.maxNote, n2, sizeof(n2));
    std::snprintf(buf, sizeof(buf), "%s-%s", n1, n2);
    gfx.drawText(xRange, y, buf);

    const uint8_t n = HubMidiBarStrip::fill(r.barMask, bars, static_cast<uint8_t>(bars), cells, sizeof(cells));
    for (uint8_t c = 0; c < n; ++c) {
      const bool inRange = c >= st.rangeStart && c <= st.rangeEnd;
      IGfxColor col = skin.rule;
      if (cells[c] == HubMidiBarStrip::kCellNotes) col = inRange ? tc : skin.cellBeat;
      gfx.fillRect(xStrip + c * cellW, y, std::max(1, cellW - (cellW > 2 ? 1 : 0)), fh, col);
    }
    gfx.setTextColor(clash ? skin.warning : tc);
    gfx.drawText(xTarget, y, targetLabel(r.target));
  }
  if (st.count == 0) {
    gfx.setTextColor(skin.secondary);
    gfx.drawText(xNum, rowsTop, "NO TRACKS");
  }
  // Bar cursor: a hollow column over all rows.
  const int shown = std::min<int>(st.count - st.scroll, visible);
  if (shown > 0) {
    gfx.drawRect(xStrip + st.barCursor * cellW - 1, rowsTop - 1, cellW + 1,
                 shown * rowH, skin.text);
  }
  if (st.count > visible) {
    const int sbH = visible * rowH;
    const int knobH = std::max(3, sbH * visible / st.count);
    const int knobY = rowsTop + (sbH - knobH) * st.scroll / (st.count - visible);
    gfx.fillRect(Layout::SCREEN_W - 2, rowsTop, 2, sbH, skin.cellOff);
    gfx.fillRect(Layout::SCREEN_W - 2, knobY, 2, knobH, skin.cursor);
  }

  // Legend.
  const int ly = rowsTop + visible * rowH + 1;
  int lx = xNum;
  auto seg = [&](IGfxColor c, const char* t) {
    gfx.setTextColor(c);
    gfx.drawText(lx, ly, t);
    lx += gfx.textWidth(t) + cw;
  };
  seg(skin.voiceA, "A=SYNTH A");
  seg(skin.voiceB, "B=SYNTH B");
  seg(skin.warning, "DRUMS");
  seg(skin.secondary, "SKIP");
}

void ProjectPage::returnToMidiBrowser() {
  midi_import_screen_.reset();
  GroovePuterUi::midiFileManager().open();
  dialog_type_ = DialogType::ImportMidi;
}

void ProjectPage::autoRouteMidi() {
  const MidiImporter::ScanResult& midiScan =
      GroovePuterUi::midiFileManager().importScanResult();
  midi_mask_a_ = 0;
  midi_mask_b_ = 0;
  midi_mask_d_ = 0;

  // Channel 10 is the only unconditional GM drum route. Otherwise
  // require an explicit percussion-like track name; never steal a
  // melodic channel just because it has the most notes.
  int drumCh = midiScan.channels[9].used() ? 10 : -1;
  if (drumCh < 0) {
    for (int i = 0; i < 16; ++i) {
      if (!midiScan.channels[i].used()) continue;
      std::string name = midiScan.channels[i].trackName;
      std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
      });
      if (name.find("drum") != std::string::npos ||
          name.find("perc") != std::string::npos ||
          name.find("beat") != std::string::npos ||
          name.find("kick") != std::string::npos ||
          name.find("snare") != std::string::npos) {
        drumCh = i + 1;
        break;
      }
    }
  }
  if (drumCh > 0) midi_mask_d_ |= (1u << (drumCh - 1));

  std::vector<int> candidates;
  for (int i = 0; i < 16; ++i) {
    if (drumCh > 0 && i == drumCh - 1) continue;
    if (midiScan.channels[i].used()) candidates.push_back(i + 1);
  }

  int foundA = -1;
  int foundB = -1;
  for (int chNum : candidates) {
    std::string name = midiScan.channels[chNum - 1].trackName;
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) {
      return static_cast<char>(std::tolower(ch));
    });
    if (foundA < 0 &&
        (name.find("bass") != std::string::npos ||
         name.find("303") != std::string::npos)) {
      foundA = chNum;
    } else if (foundB < 0 &&
               (name.find("acid") != std::string::npos ||
                name.find("lead") != std::string::npos ||
                name.find("arp") != std::string::npos ||
                name.find("melody") != std::string::npos)) {
      foundB = chNum;
    }
  }

  std::sort(candidates.begin(), candidates.end(), [&midiScan](int a, int b) {
    return midiScan.channels[a - 1].minNote <
           midiScan.channels[b - 1].minNote;
  });

  if (foundA > 0) {
    midi_mask_a_ |= (1u << (foundA - 1));
  } else if (!candidates.empty()) {
    midi_mask_a_ |= (1u << (candidates.front() - 1));
  }

  if (foundB > 0 && !((midi_mask_a_ >> (foundB - 1)) & 1u)) {
    midi_mask_b_ |= (1u << (foundB - 1));
  } else {
    for (int chNum : candidates) {
      if (!((midi_mask_a_ >> (chNum - 1)) & 1u)) {
        midi_mask_b_ |= (1u << (chNum - 1));
        break;
      }
    }
  }

  std::string path = midi_selected_path_;
  std::transform(path.begin(), path.end(), path.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  if (path.find("hotline") != std::string::npos ||
      path.find("perturbator") != std::string::npos ||
      path.find("disco") != std::string::npos) {
    midi_import_profile_ = MidiImportProfile::Loud;
  }
}

GroovePuterState::ProjectEdits ProjectPage::projectEdits() const {
  const auto working = [&](int voice) {
    return mini_acid_.hasModifiedWorking303Pattern(voice) ||
           mini_acid_.hasUnsavedWorkingMelody(voice);
  };
  return {GroovePuterState::sceneDirty(), working(0), working(1)};
}

namespace {
const char* workingLabel(GroovePuterState::ProjectEdits edits) {
  return edits.a ? (edits.b ? "WORKING A+B" : "WORKING A") :
         edits.b ? "WORKING B" : "";
}
}  // namespace

bool ProjectPage::confirmReplacement(DialogType action) {
  if (action != DialogType::ConfirmClear && !projectEdits().any()) return false;
  dialog_type_ = action;
  dialog_focus_ = DialogFocus::Cancel;
  return true;
}

bool ProjectPage::confirmingReplacement() const {
  return dialog_type_ == DialogType::ConfirmClear ||
         dialog_type_ == DialogType::ConfirmNew ||
         dialog_type_ == DialogType::ConfirmLoad;
}

void ProjectPage::drawReplacementDialog(IGfx& gfx) {
  const auto skin = UI::arrangementStyle();
  const auto edits = projectEdits();
  const bool clear = dialog_type_ == DialogType::ConfirmClear;
  const bool load = dialog_type_ == DialogType::ConfirmLoad;
  constexpr int w = 218, h = 76;
  const int x = Layout::CONTENT.x + (Layout::CONTENT.w - w) / 2;
  const int y = Layout::CONTENT.y + (Layout::CONTENT.h - h) / 2;
  gfx.fillRect(x, y, w, h, skin.background);
  gfx.drawRect(x, y, w, h, skin.cursor);
  gfx.setTextColor(skin.text);
  gfx.drawText(x + 7, y + 6, clear ? "CLEAR THIS PROJECT?" :
               load ? "LOAD AND DISCARD EDITS?" : "NEW PROJECT AND DISCARD EDITS?");
  gfx.setTextColor(skin.warning);
  char line[36];
  std::snprintf(line, sizeof(line), "UNSAVED  %s%s%s", edits.scene ? "PROJECT" : "",
                edits.scene && edits.working() ? " + " : "", workingLabel(edits));
  gfx.drawText(x + 7, y + 20, edits.any() ? line : "ALL SAVED PARTS WILL BE ERASED");
  gfx.setTextColor(skin.secondary);
  gfx.drawText(x + 7, y + 34, edits.working() ? "SYNTH: ALT+ENTER, THEN SAVE"
                  : edits.scene ? "KEEP: ESC, THEN SAVE" : "ESC KEEPS THIS PROJECT");
  const auto button = [&](int left, const char* label, DialogFocus focus) {
    const bool active = dialog_focus_ == focus;
    gfx.fillRect(left, y + 50, 95, 18, active ? skin.cursor : skin.rule);
    gfx.setTextColor(active ? skin.background : skin.text);
    gfx.drawText(left + (95 - gfx.measureText(label)) / 2, y + 55, label);
  };
  button(x + 8, clear ? "CLEAR" : "DISCARD", DialogFocus::List);
  button(x + w - 103, "CANCEL", DialogFocus::Cancel);
  UI::publishShellInfo("LEFT/RIGHT CHOOSE   ESC CANCEL");
}

bool ProjectPage::clearProject() {
  const bool hadUserNext =
      mini_acid_.hasPendingMaterial(0) || mini_acid_.hasPendingMaterial(1) ||
      mini_acid_.isGoQueued(0) || mini_acid_.isGoQueued(1);
  bool cleared = false;
  const auto replace = [&]() {
    cleared = mini_acid_.createNewSceneWithName(mini_acid_.currentSceneName());
  };
  if (audio_guard_) audio_guard_(replace);
  else replace();
  if (!cleared) {
    UI::showToast("PROJECT CLEAR FAILED", 1500);
    return true;
  }
  GroovePuterState::markSceneLoadSucceeded();
  UI::showToast(hadUserNext ? "PROJECT CLEARED; NEXT CLEARED"
                            : "Project cleared to zero");
  closeDialog();
  return true;
}

namespace {
const char* usbRoleLabel(UsbBootRole role) {
    switch (role) {
        case UsbBootRole::Device: return "COMPUTER";
        case UsbBootRole::Host: return "KEYBOARD";
        case UsbBootRole::Off: return "OFF";
    }
    return "COMPUTER";
}

UsbBootRole usbRoleStep(UsbBootRole role, int delta) {
    // COMPUTER -> KEYBOARD -> OFF -> COMPUTER
    int index = role == UsbBootRole::Device ? 0 : role == UsbBootRole::Host ? 1 : 2;
    index = (index + (delta >= 0 ? 1 : 2)) % 3;
    return index == 0 ? UsbBootRole::Device : index == 1 ? UsbBootRole::Host : UsbBootRole::Off;
}

UsbBootRole usbRoleFromPreview(uint8_t preview, UsbBootRole fallback) {
    return preview <= static_cast<uint8_t>(UsbBootRole::Host)
        ? static_cast<UsbBootRole>(preview) : fallback;
}
}  // namespace

// USB role: choose COMPUTER / KEYBOARD / OFF with L/R, ENTER saves it (it does not change the running
// role), a second ENTER restarts. A project with unsaved changes is never restarted from here.
bool ProjectPage::activateUsbRole() {
    if (!CardputerUsbRoleRuntime::selectableInThisBuild()) {
        UI::showToast("USB ROLE FIXED: COMPUTER", 1400);
        return true;
    }
    const UsbBootRole pending = CardputerUsbRoleRuntime::pendingRole();
    const UsbBootRole selected = usbRoleFromPreview(usb_role_preview_, pending);
    if (selected != pending) {
        if (!CardputerUsbRoleRuntime::setPendingRole(selected)) {
            usb_role_preview_ = static_cast<uint8_t>(pending);
            UI::showToast("USB ROLE NOT SAVED", 1600);
            return true;
        }
        usb_role_preview_ = static_cast<uint8_t>(selected);
        UI::showToast(CardputerUsbRoleRuntime::restartPending()
                          ? "SAVED - ENTER TO RESTART"
                          : "USB: ACTIVE", 1600);
        return true;
    }
    if (!CardputerUsbRoleRuntime::restartPending()) {
        UI::showToast("USB: ACTIVE", 900);
        return true;
    }
    const auto edits = projectEdits();
    if (edits.any()) {
        char warning[40];
        std::snprintf(warning, sizeof(warning), "%s: ACCEPT THEN SAVE", workingLabel(edits));
        UI::showToast(edits.working() ? warning : "SAVE PROJECT BEFORE RESTART", 2000);
        return true;
    }
    withAudioGuard([&]() {
        if (mini_acid_.isPlaying()) mini_acid_.stop();
        mini_acid_.allLiveNotesOff();
    });
    UI::showToast("RESTARTING...", 600);
    CardputerUsbRoleRuntime::requestRebootWithRole(pending);
    return true;
}

void ProjectPage::onEnter(int context) {
  memory_page_ = 0;
  midi_import_screen_.reset();
  dialog_type_ = DialogType::None;
  main_focus_ = context == kGenerationContext ? MainFocus::Generation : MainFocus::Load;
  section_ = context == kGenerationContext ? ProjectSection::Device : ProjectSection::Scenes;
  midi_profile_preview_ = ProfileUi::kUnsetPreview;
  midi_output_preview_ = 0xFF;
  usb_role_preview_ = 0xFF;
}

bool ProjectPage::importMidiAtSelection() {
  if (midi_selected_path_.empty()) {
    UI::showToast("Select a MIDI file", 900);
    dialog_type_ = DialogType::ImportMidi;
    return true;
  }

  if ((midi_mask_a_ | midi_mask_b_ | midi_mask_d_) == 0) {
    UI::showToast("Select at least one MIDI route");
    return true;
  }

  const std::string path = midi_selected_path_;
  Serial.printf("[ProjectPage] Import MIDI: %s\n", path.c_str());

  if (midi_target_ == MidiTarget::Blocked) {
    UI::showToast("Find again or edit Target");
    return true;
  }
  auto settings = midiImportSettings();
  settings.requireEmpty = midi_target_ != MidiTarget::Confirm;
  if (!settings.requireEmpty) {
    settings.confirmedBars = midi_confirm_bars_;
    midi_target_ = MidiTarget::Manual;
    midi_confirm_bars_ = 0;
  }

  MidiImporter importer(mini_acid_);
  MidiImporter::Error err = MidiImporter::Error::ReadError;
  bool persisted = false;

  UI::showToast("Importing MIDI...");
  audio_guard_([&]() {
    const bool wasPlaying = mini_acid_.isPlaying();
    if (wasPlaying) mini_acid_.stop();

    err = importer.importFile(path, settings);
    if (err == MidiImporter::Error::None) {
      if (importer.hasMaterial(SongTrack::Drums)) {
        std::string lowerPath = path;
        std::transform(lowerPath.begin(), lowerPath.end(), lowerPath.begin(),
                       [](unsigned char ch) {
                         return static_cast<char>(std::tolower(ch));
                       });
        if (lowerPath.find("disco") != std::string::npos ||
            lowerPath.find("perturbator") != std::string::npos ||
            lowerPath.find("909") != std::string::npos) {
          mini_acid_.setDrumEngine("909");
        } else if (lowerPath.find("808") != std::string::npos ||
                   lowerPath.find("trap") != std::string::npos ||
                   lowerPath.find("hiphop") != std::string::npos) {
          mini_acid_.setDrumEngine("808");
        }

      }
      auto clampf = [](float value, float lo, float hi) {
        if (value < lo) return lo;
        if (value > hi) return hi;
        return value;
      };

      auto& sm = mini_acid_.sceneManager();
      for (int voice = 0; voice < 2; ++voice) {
        if (!importer.hasMaterial(voice == 0 ? SongTrack::SynthA : SongTrack::SynthB)) continue;
        SynthParameters params = sm.getSynthParameters(voice);
        if (midi_import_profile_ == MidiImportProfile::Loud) {
          params.resonance = clampf(params.resonance, 0.05f, 0.46f);
          params.envAmount = clampf(params.envAmount, 100.0f, 280.0f);
          params.envDecay = clampf(params.envDecay, 90.0f, 250.0f);
        } else {
          params.resonance = clampf(params.resonance, 0.05f, 0.36f);
          params.envAmount = clampf(params.envAmount, 80.0f, 220.0f);
          params.envDecay = clampf(params.envDecay, 70.0f, 190.0f);
        }
        sm.setSynthParameters(voice, params);
        mini_acid_.set303Parameter(TB303ParamId::Resonance,
                                  params.resonance, voice);
        mini_acid_.set303Parameter(TB303ParamId::EnvAmount,
                                  params.envAmount, voice);
        mini_acid_.set303Parameter(TB303ParamId::EnvDecay,
                                  params.envDecay, voice);
      }

      const int startPattern = settings.targetPatternIndex;
      const int lastPattern = importer.getLastImportedPatternIdx();
      const int importedBars = lastPattern >= startPattern
          ? lastPattern - startPattern + 1
          : 0;

      // The importer writes the scene (and pages) directly, bypassing the
      // per-slot event cache and the selection the audio reads. Make the
      // imported bars audible at once: Song rows, slot selection, pending
      // activation and the runtime event bank (as scene load does).
      if (!mini_acid_.publishMidiImport(startPattern, importedBars,
                                        importer.hasMaterial(SongTrack::SynthA),
                                        importer.hasMaterial(SongTrack::SynthB),
                                        importer.hasMaterial(SongTrack::Drums),
                                        midi_import_append_)) {
        Serial.println("[ProjectPage] MIDI import: runtime bank rebuild failed");
      }

      persisted = mini_acid_.saveSceneAs(mini_acid_.currentSceneName());
    }

    if (wasPlaying) mini_acid_.start();
  });

  Serial.printf("[ProjectPage] MIDI import result=%d saved=%d\n",
                static_cast<int>(err), persisted ? 1 : 0);
  if (err == MidiImporter::Error::None) {
    GroovePuterState::markSceneMutated();
    if (persisted) GroovePuterState::markSceneSaveSucceeded();
    UI::showToast(persisted
        ? "MIDI imported and saved"
        : "MIDI imported; save failed");
    closeDialog();
  } else if (err == MidiImporter::Error::TargetOccupied && midi_target_ == MidiTarget::Manual) {
    // A repeated Enter must never accept a destructive replacement.
    midi_import_screen_.reset();
    midi_target_ = MidiTarget::Confirm;
    midi_confirm_bars_ = static_cast<uint16_t>(importer.plannedBars());
    dialog_type_ = DialogType::MidiAdvance;
    midi_advance_focus_ = MidiAdvanceFocus::Import;
    UI::showToast("Occupied. R replaces, Esc cancels");
  } else {
    if (midi_target_ == MidiTarget::Found) midi_target_ = MidiTarget::Blocked;
    UI::showToast(importer.getErrorString(err).c_str());
  }
  return true;
}

MidiImporter::ImportSettings ProjectPage::midiImportSettings() const {
  MidiImporter::ImportSettings settings;
  settings.targetPatternIndex = midi_import_start_pattern_;
  settings.startStepOffset = 0;
  settings.sourceStartBar = midi_import_from_bar_;
  settings.sourceLengthBars = midi_import_length_bars_;
  settings.overwrite = true;
  settings.loudMode = (midi_import_profile_ == MidiImportProfile::Loud);
  settings.synthAMask = midi_mask_a_;
  settings.synthBMask = midi_mask_b_;
  settings.drumMask = midi_mask_d_;
  return settings;
}

bool ProjectPage::openExportMap() {
  if (mini_acid_.isPlaying()) {
    UI::showToast("STOP TO EXPORT", 1200);
    return true;
  }
  export_map_ = currentSongExportMap(mini_acid_.sceneManager().currentScene(),
                                     &displaced_dx_channel_);
  export_revision_ = GroovePuterState::sceneRevisionSnapshot().currentRevision;
  export_generation_ = SceneManager::replaceGeneration();
  export_row_ = 2;  // A, B, DX, then eight drum voices.
  export_note_ = false;
  dialog_type_ = DialogType::ExportMap;
  return true;
}

bool ProjectPage::handleExportMap(const UIEvent& event) {
  constexpr int rows = 3 + GroovePuterMidi::kMidiDrumVoiceCount;
  if (event.scancode == GROOVEPUTER_ESCAPE || event.key == '\b') {
    closeDialog();
  } else if (event.scancode == GROOVEPUTER_UP || event.scancode == GROOVEPUTER_DOWN) {
    const int delta = event.scancode == GROOVEPUTER_UP ? -1 : 1;
    export_row_ = (export_row_ + rows + delta) % rows;
    if (export_row_ < 3) export_note_ = false;
  } else if (event.key == '\t' && !event.repeat && export_row_ >= 3) {
    export_note_ = !export_note_;
  } else if (event.scancode == GROOVEPUTER_LEFT || event.scancode == GROOVEPUTER_RIGHT) {
    const int delta = event.scancode == GROOVEPUTER_LEFT ? -1 : 1;
    auto& value = export_row_ == 0 ? export_map_.synthAChannel :
                  export_row_ == 1 ? export_map_.synthBChannel :
                  export_row_ == 2 ? export_map_.dxChannel :
                  export_note_ ? export_map_.drums[export_row_ - 3].note :
                                 export_map_.drums[export_row_ - 3].channel;
    const int range = export_note_ ? 128 : 16;
    value = (value + range + delta) % range;
    displaced_dx_channel_ = -1;
  } else if (!event.repeat && (event.key == '\n' || event.key == '\r')) {
    return exportMidiAtSelection();
  }
  return true;
}

void ProjectPage::drawExportMap(IGfx& gfx) const {
  using namespace GroovePuterMidi;
  LayoutManager::clearContent(gfx);
  const auto skin = UI::arrangementStyle();
  const int top = Layout::CONTENT.y + 2;
  const int first = std::clamp(int(export_row_) - 2, 0, int(kMidiDrumVoiceCount) - 2);
  gfx.setTextColor(skin.text);
  gfx.drawText(6, top, "MIDI EXPORT MAP");
  gfx.setTextColor(skin.secondary);
  gfx.drawText(121, top, "CHANNEL");
  gfx.drawText(193, top, "NOTE");
  gfx.drawLine(5, top + 10, 234, top + 10, skin.rule);
  for (int i = 0; i < 5; ++i) {
    const int row = first + i;
    const int y = top + 14 + 12 * i;
    const bool selected = row == export_row_;
    const auto* drum = row >= 3 ? &export_map_.drums[row - 3] : nullptr;
    const char* name = row == 0 ? "SYNTH A" : row == 1 ? "SYNTH B" : row == 2 ? "DX" :
        midiDrumVoiceName(static_cast<MidiDrumVoice>(row - 3));
    const int channel = row == 0 ? export_map_.synthAChannel :
                        row == 1 ? export_map_.synthBChannel :
                        row == 2 ? export_map_.dxChannel : drum->channel;
    if (selected) gfx.fillRect(export_note_ ? 184 : 115, y - 2, 46, 11, skin.cursor);
    gfx.setTextColor(selected ? skin.cursor : skin.text);
    gfx.drawText(6, y, name);
    char number[8];
    std::snprintf(number, sizeof(number), "%02d", channel + 1);
    gfx.setTextColor(selected && !export_note_ ? skin.background : skin.text);
    gfx.drawText(132, y, number);
    if (drum) {
      std::snprintf(number, sizeof(number), "%03d", drum->note);
      gfx.setTextColor(selected && export_note_ ? skin.background : skin.secondary);
      gfx.drawText(198, y, number);
    }
  }
  const bool conflict = dxChannelConflict(export_map_);
  gfx.setTextColor(conflict || displaced_dx_channel_ >= 0 ? skin.warning : skin.secondary);
  if (displaced_dx_channel_ >= 0) {
    char hint[32];
    std::snprintf(hint, sizeof(hint), "DX CH%02d BUSY  TRY CH%02d",
                  displaced_dx_channel_ + 1, export_map_.dxChannel + 1);
    gfx.drawText(6, top + 77, hint);
  } else {
    gfx.drawText(6, top + 77, conflict ? "DX CHANNEL CONFLICT" :
                 export_row_ >= 3 ? "TAB CHANNEL / NOTE" : "SAVE PROJECT TO KEEP MAP");
  }
  UI::publishShellInfo("ARROWS EDIT  ENT EXPORT  ESC CANCEL");
}

bool ProjectPage::exportMidiAtSelection() {
  if (mini_acid_.isPlaying()) {
    UI::showToast("STOP TO EXPORT", 1200);
    return true;
  }

  const bool preview = dialog_type_ == DialogType::ExportMap;
  const auto& saved = mini_acid_.sceneManager().currentScene().songExportMap;
  if (!preview && (!saved.assigned || GroovePuterMidi::dxChannelConflict(saved)))
    return openExportMap();
  if (preview) {
    if (export_generation_ != SceneManager::replaceGeneration() ||
        export_revision_ != GroovePuterState::sceneRevisionSnapshot().currentRevision) {
      closeDialog();
      UI::showToast("SONG CHANGED. RETRY", 1400);
      return true;
    }
    if (GroovePuterMidi::dxChannelConflict(export_map_)) return true;
  }

  GroovePuterMidi::MidiSongExportFileResult result{};
  const bool exported = preview
      ? exportCurrentSongAsMidi(mini_acid_, result, &export_map_)
      : exportCurrentSongAsMidi(mini_acid_, result);
  if (!exported) {
    switch (result.error) {
      case GroovePuterMidi::SongExportFileError::ChannelConflict:
        UI::showToast("DX CHANNEL CONFLICT", 1600);
        break;
      case GroovePuterMidi::SongExportFileError::PlaybackActive:
        UI::showToast("STOP TO EXPORT", 1200);
        break;
      case GroovePuterMidi::SongExportFileError::MaterialFailure:
        UI::showToast("EXPORT: MATERIAL READ FAILED", 1600);
        break;
      case GroovePuterMidi::SongExportFileError::ValidationFailure:
        UI::showToast("EXPORT: MIDI VALIDATION FAILED", 1600);
        break;
      case GroovePuterMidi::SongExportFileError::SourceChanged:
        UI::showToast("EXPORT: SONG CHANGED; RETRY", 1600);
        break;
      case GroovePuterMidi::SongExportFileError::None:
        UI::showToast("EXPORT FAILED", 1400);
        break;
      default:
        UI::showToast("EXPORT: SD WRITE FAILED", 1400);
        break;
    }
    return true;
  }

  if (preview) closeDialog();
  const char* fileName = std::strrchr(result.path, '/');
  fileName = fileName ? fileName + 1 : result.path;
  char message[48]{};
  std::snprintf(message, sizeof(message), "MIDI EXPORTED: %.32s", fileName);
  UI::showToast(message, 2200);
  if (result.warnings != 0) {
    UI::showToast("MIDI NOTES FLATTENED; SEE TRACK MARKERS", 2200);
  }
  return true;
}

bool ProjectPage::deleteSelectionInDialog() {
  delete_pending_ = false;
  if (dialog_focus_ != DialogFocus::List || dialog_type_ != DialogType::Load) {
    return true;
  }
  if (scenes_.empty()) return true;
  if (selection_index_ < 0 || selection_index_ >= static_cast<int>(scenes_.size())) {
    return true;
  }

  const std::string name = scenes_[selection_index_];
  if (SceneStorage::sameSceneName(name, mini_acid_.currentSceneName())) {
    UI::showToast("LOAD ANOTHER PROJECT FIRST", 1800);
    return true;
  }
  const std::string path = GROOVEPUTER_DATA_ROOT "/scenes/" + name + ".json";
  const std::string autoPath = GROOVEPUTER_DATA_ROOT "/scenes/" + name + ".auto.json";
  if (SD.remove(path.c_str())) {
    const bool recoveryLeft = SD.exists(autoPath.c_str()) && !SD.remove(autoPath.c_str());
    UI::showToast(recoveryLeft ? "DELETED / AUTOSAVE KEPT" : "Scene deleted");
    refreshScenes();
    if (selection_index_ >= static_cast<int>(scenes_.size())) {
      selection_index_ = static_cast<int>(scenes_.size()) - 1;
    }
    if (selection_index_ < 0) selection_index_ = 0;
    ensureSelectionVisible(10);
  } else {
    UI::showToast("Delete failed");
  }
  return true;
}

void ProjectPage::closeDialog() {
  midi_import_screen_.reset();
  dialog_type_ = DialogType::None;
  dialog_focus_ = DialogFocus::List;
  save_dialog_focus_ = SaveDialogFocus::Input;
  delete_pending_ = false;
}


void ProjectPage::moveSelection(int delta) {
  loadError_ = false; // Clear error on move
  selection_index_ = ProjectUx::wrapIndex(
      selection_index_, delta, static_cast<int>(scenes_.size()));
  ensureSelectionVisible(10); // Assuming 10 rows visible
}

void ProjectPage::ensureSelectionVisible(int visibleRows) {
  if (visibleRows < 1) visibleRows = 1;
  const int listCount = static_cast<int>(scenes_.size());
  if (listCount <= 0) {
    scroll_offset_ = 0;
    selection_index_ = 0;
    return;
  }
  const int maxIdx = listCount - 1;
  selection_index_ = std::max(0, std::min(selection_index_, maxIdx));
  scroll_offset_ = ProjectUx::windowStart(selection_index_, listCount,
                                          visibleRows, scroll_offset_);
}

void ProjectPage::ensureMainFocusVisible(int visibleRows) {
  if (visibleRows < 1) visibleRows = 1;
  const int focus = static_cast<int>(main_focus_);
  const int maxFocus = static_cast<int>(MainFocus::SeqtrakBoot);
  if (main_scroll_ < 0) main_scroll_ = 0;
  if (main_scroll_ > maxFocus) main_scroll_ = maxFocus;
  if (focus < main_scroll_) {
    main_scroll_ = focus;
  } else if (focus >= main_scroll_ + visibleRows) {
    main_scroll_ = focus - visibleRows + 1;
  }
  int maxScroll = maxFocus - visibleRows + 1;
  if (maxScroll < 0) maxScroll = 0;
  if (main_scroll_ > maxScroll) main_scroll_ = maxScroll;
}

bool ProjectPage::loadSceneAtSelection() {
  if (scenes_.empty()) return true;
  if (selection_index_ < 0 || selection_index_ >= static_cast<int>(scenes_.size())) return true;
  bool loaded = false;
  const bool hadUserNext =
      mini_acid_.hasPendingMaterial(0) || mini_acid_.hasPendingMaterial(1) ||
      mini_acid_.isGoQueued(0) || mini_acid_.isGoQueued(1);
  std::string name = scenes_[selection_index_];
  SAVE_PROBE_BEGIN("load", mini_acid_.isPlaying())
  const auto loadSelectedScene = [&]() {
    SAVE_PROBE_HOLD_BEGIN();
    loaded = mini_acid_.loadSceneByName(name);
    SAVE_PROBE_HOLD_END();
  };
  // Load owns its success/recovery revision publication below. The generic
  // withAudioGuard wrapper marks every action as a mutation, including a
  // rejected Load that leaves the existing project unchanged.
  if (audio_guard_) audio_guard_(loadSelectedScene);
  else loadSelectedScene();
  SAVE_PROBE_END(loaded);
  if (loaded) {
    if (mini_acid_.lastSceneLoadRecoveredAutosave()) {
      GroovePuterState::markSceneMutated();
      UI::showToast(hadUserNext ? "RECOVERED; NEXT CLEARED"
                                : "Recovered unsaved project",
                    1800);
    } else {
      GroovePuterState::markSceneLoadSucceeded();
      if (hadUserNext) UI::showToast("PROJECT LOADED; NEXT CLEARED", 1600);
    }
    closeDialog();
  } else {
    loadError_ = true;
  }
  return true;
}

void ProjectPage::randomizeSaveName() {
  save_name_ = generateMemorableName();
}

bool ProjectPage::saveCurrentScene() {
  if (save_name_.empty()) randomizeSaveName();
  bool saved = false;
  const std::string name = save_name_;
  const GroovePuterState::SceneRevisionState revisionBefore =
      GroovePuterState::sceneRevisionSnapshot();
  // Save is not a mutation: withAudioGuard() would bump the scene revision and expire the
  // retained Undo receipt (R5: Save does not expire Undo). Take the audio guard directly.
  SAVE_PROBE_BEGIN("save-as", mini_acid_.isPlaying())
  const auto saveUnderGuard = [&]() {
    SAVE_PROBE_HOLD_BEGIN();
    saved = mini_acid_.saveSceneAs(name);
    SAVE_PROBE_HOLD_END();
  };
  if (audio_guard_) audio_guard_(saveUnderGuard);
  else saveUnderGuard();
  SAVE_PROBE_END(saved);
  if (saved) {
    GroovePuterState::markSceneSaveSucceeded();
    closeDialog();
    refreshScenes();
    UI::showToast(projectEdits().working() ? "PROJECT SAVED; WORKING UNSAVED"
                                         : "Project and songs saved");
  } else {
    GroovePuterState::restoreSceneRevision(revisionBefore);
    UI::showToast("SAVE FAILED / CHECK SD AND RETRY", 2300);
  }
  return true;
}

// Enter on New: nothing is created yet. The NEW PROJECT dialog asks for the
// name first (prefilled with a random memorable name, caret at the end).
bool ProjectPage::createNewScene() {
  openNewDialog();
  return true;
}

void ProjectPage::openNewDialog() {
  dialog_type_ = DialogType::NewProject;
  save_dialog_focus_ = SaveDialogFocus::Input;
  save_name_ = generateMemorableName();
  name_caret_ = static_cast<uint8_t>(save_name_.size());
}

// Enter in the NEW PROJECT dialog. Same guard, toasts and refresh as before.
// An empty name gets a random one (as Save As does). A name that already
// exists is refused and the dialog stays open: creating over it would clear
// that project's pages and write a blank scene in its place.
bool ProjectPage::createNewSceneNamed() {
  if (save_name_.empty()) randomizeSaveName();
  save_name_ = ProjectUx::canonicalSceneName(save_name_);
  const bool hadUserNext =
      mini_acid_.hasPendingMaterial(0) || mini_acid_.hasPendingMaterial(1) ||
      mini_acid_.isGoQueued(0) || mini_acid_.isGoQueued(1);
  MiniAcid::NewProjectResult result;
  audio_guard_([&]() {
    result = mini_acid_.createBlankProject(save_name_);
  });
  if (result == MiniAcid::NewProjectResult::NameTaken) {
    UI::showToast("NAME EXISTS: PICK ANOTHER", 1400);
  } else if (result == MiniAcid::NewProjectResult::Created) {
    GroovePuterState::markSceneMutated();
    GroovePuterState::markSceneSaveSucceeded();
    closeDialog();
    refreshScenes();
    UI::showToast(hadUserNext ? "BLANK PROJECT; NEXT CLEARED"
                              : "Blank project created");
  } else {
    UI::showToast("New project save failed");
  }
  return true;
}

bool ProjectPage::handleSaveDialogInput(char key) {
  std::size_t caret = name_caret_;
  bool handled = false;
  if (key == '\b') {
    ProjectUx::backspaceAtCaret(save_name_, caret);
    handled = true;
  } else if (key >= 32 && key < 127 && ProjectUx::nameCharAllowed(key)) {
    ProjectUx::insertAtCaret(save_name_, caret, key);
    handled = true;
  }
  name_caret_ = static_cast<uint8_t>(caret);
  return handled;
}

namespace {
const char* getGMName(uint8_t program) {
    if (program <= 7) return "PIANO";
    if (program >= 8 && program <= 15) return "CHRMTIC";
    if (program >= 16 && program <= 23) return "ORGAN";
    if (program >= 24 && program <= 31) return "GUITAR";
    if (program >= 32 && program <= 39) return "BASS";
    if (program >= 40 && program <= 47) return "STRINGS";
    if (program >= 48 && program <= 55) return "ENSEMBL";
    if (program >= 56 && program <= 63) return "BRASS";
    if (program >= 64 && program <= 71) return "REED";
    if (program >= 72 && program <= 79) return "PIPE";
    if (program >= 80 && program <= 87) return "SYN LD";
    if (program >= 88 && program <= 95) return "SYN PD";
    if (program >= 96 && program <= 103) return "SYN FX";
    if (program >= 104 && program <= 111) return "ETHNIC";
    if (program >= 112 && program <= 119) return "PERCUS";
    if (program >= 120 && program <= 127) return "SFX";
    return "";
}
}

void ProjectPage::drawMidiAdvanceDialog(IGfx& gfx) {
    const auto skin = UI::arrangementStyle();
    const MidiImporter::ScanResult& midiScan =
        GroovePuterUi::midiFileManager().importScanResult();
    int w = Layout::CONTENT.w - 4;
    int h = Layout::CONTENT.h - 4;
    int x = Layout::CONTENT.x + (Layout::CONTENT.w - w) / 2;
    int y = Layout::CONTENT.y + (Layout::CONTENT.h - h) / 2;

    gfx.fillRect(x, y, w, h, skin.background);
    gfx.drawRect(x, y, w, h, skin.cursor);

    gfx.setTextColor(skin.text);
    gfx.drawText(x + 6, y + 4, "MIDI MATRIX");

    int lineH = gfx.fontHeight() + 2;
    int startY = y + 20;

    // --- Left Side: Settings ---
    auto drawRow = [&](int rowIdx, const char* label, const char* value, bool focus) {
        int ry = startY + rowIdx * lineH;
        if (focus) {
            gfx.fillRect(x + 2, ry - 1, 100, lineH, skin.cellOff);
        }
        gfx.setTextColor(focus ? skin.cursor : skin.secondary);
        gfx.drawText(x + 4, ry, label);
        gfx.setTextColor(skin.text);
        gfx.drawText(x + 55, ry, value); 
    };

    char buf[64];
    
    // Explicit order of items
    MidiAdvanceFocus items[] = {
        MidiAdvanceFocus::Mode,
        MidiAdvanceFocus::StartPattern,
        MidiAdvanceFocus::AutoFind,
        MidiAdvanceFocus::FromBar,
        MidiAdvanceFocus::LengthBars,
        MidiAdvanceFocus::Import,
        MidiAdvanceFocus::Cancel
    };
    
    for (int i = 0; i < 7; ++i) {
        MidiAdvanceFocus f = items[i];
        bool focused = (midi_advance_focus_ == f);
        const char* label = "";
        
        switch (f) {
            case MidiAdvanceFocus::Mode:
                label = "Profile:"; std::snprintf(buf, sizeof(buf), "%s", (midi_import_profile_ == MidiImportProfile::Loud) ? "LOUD" : "CLEAN");
                break;
            case MidiAdvanceFocus::StartPattern:
                std::snprintf(buf, sizeof(buf), "0x%02X", midi_import_start_pattern_);
                label = "Target:";
                break;
            case MidiAdvanceFocus::AutoFind:
                label = "Method:"; std::snprintf(buf, sizeof(buf), "%s", midi_import_append_ ? "APPEND" : "OVWRT");
                break;
            case MidiAdvanceFocus::FromBar:
                std::snprintf(buf, sizeof(buf), (midi_import_from_bar_ == 0) ? "START" : "Bar %d", midi_import_from_bar_ + 1);
                label = "From:";
                break;
            case MidiAdvanceFocus::LengthBars:
                if (midi_import_length_bars_ <= 0) std::strcpy(buf, "AUTO");
                else std::snprintf(buf, sizeof(buf), "%d Bars", midi_import_length_bars_);
                label = "Length:";
                break;
            case MidiAdvanceFocus::Import:
                label = midi_target_ == MidiTarget::Confirm ? "R REPLACE?" : ">> EXECUTE <<";
                buf[0] = 0;
                break;
            case MidiAdvanceFocus::Cancel:
                label = "<< CANCEL >>"; buf[0] = 0;
                break;
            default: continue;
        }
        
        drawRow(i, label, buf, focused);
    }

    // General Info (Bottom Left)
    float bpm = mini_acid_.bpm();
    if (midi_target_ == MidiTarget::Confirm) {
        std::snprintf(buf, sizeof(buf), "0x%02X-0x%02X", midi_import_start_pattern_,
                      midi_import_start_pattern_ + midi_confirm_bars_ - 1);
    } else if (midi_import_length_bars_ > 0) {
        std::snprintf(buf, sizeof(buf), "%d Bars @ %.0f BPM", midi_import_length_bars_, bpm);
    } else {
        std::snprintf(buf, sizeof(buf), "AUTO @ %.0f BPM", bpm);
    }
    gfx.setTextColor(skin.secondary);
    gfx.drawText(x + 4, y + h - 12, buf);

    // --- Right Side: Track Map ---
    int mapX = x + 108;
    int mapY = startY;
    int mapW = w - 112;
    
    int cellW = mapW / 4;
    int cellH = lineH + 2; 
    
    // Labels for Map
    if (midi_advance_focus_ == MidiAdvanceFocus::TrackMap) {
        gfx.setTextColor(skin.cursor);
        gfx.drawText(mapX, y + 4, "[ CH SELECT ]");
    } else {
        gfx.setTextColor(skin.secondary);
        gfx.drawText(mapX, y + 4, "TRACK CHANNELS");
    }

    for (int i=0; i<16; ++i) {
        int col = i % 4;
        int row = i / 4;
        int cx = mapX + col * cellW;
        int cy = mapY + row * cellH;
        
        bool isCursor = (midi_advance_focus_ == MidiAdvanceFocus::TrackMap && midi_map_cursor_ == i);
        bool used = midiScan.channels[i].used();
        
        // bg
        if (used) {
            gfx.fillRect(cx+1, cy+1, cellW-2, cellH-2, skin.cellOff);
        }
        
        // border
        if (isCursor) {
            gfx.drawRect(cx, cy, cellW, cellH, (millis() % 500 < 250) ? skin.text : skin.cursor);
        } else {
            gfx.drawRect(cx, cy, cellW, cellH, skin.cellOff);
        }
        
        // Num
        std::snprintf(buf, sizeof(buf), "%d", i+1);
        gfx.setTextColor(used ? skin.text : skin.rule);
        gfx.drawText(cx + 3, cy + 2, buf);
        
        // Tag
        char tag = ' ';
        IGfxColor tagColor = skin.rule;
        
        if ((midi_mask_a_ >> i) & 1) { tag = 'A'; tagColor = skin.cursor; }
        else if ((midi_mask_b_ >> i) & 1) { tag = 'B'; tagColor = 0xFD20; }
        else if ((midi_mask_d_ >> i) & 1) { tag = 'D'; tagColor = 0x07E0; }
        
        if (tag != ' ') {
            buf[0] = tag; buf[1] = 0;
            gfx.setTextColor(tagColor);
            gfx.drawText(cx + cellW - 9, cy + 2, buf);
        }
    }
    
    // Instrument / Channel Details (Under the map)
    int detailX = mapX;
    int detailY = mapY + 4 * cellH + 6;
    
    int focusCh = (midi_advance_focus_ == MidiAdvanceFocus::TrackMap) ? midi_map_cursor_ : -1;
    // Fallback: show info of first routed track if not in map focus? 
    // Actually user wants info of hovered channel.
    
    if (focusCh >= 0) {
        const auto& ci = midiScan.channels[focusCh];
        gfx.setTextColor(skin.text);
        if (ci.trackName[0]) {
             Widgets::drawClippedText(gfx, detailX, detailY, mapW, ci.trackName);
        } else if (ci.used()) {
             std::snprintf(buf, sizeof(buf), "Ch %d: %d notes", focusCh+1, ci.noteCount);
             gfx.drawText(detailX, detailY, buf);
        } else {
             gfx.setTextColor(skin.rule);
             gfx.drawText(detailX, detailY, "Empty Channel");
        }
        
        // Add more detail like min/max note or program if available
        if (ci.used()) {
            if (ci.program != 255) {
                std::snprintf(buf, sizeof(buf), "GM: %s", getGMName(ci.program));
                gfx.setTextColor(skin.secondary);
                gfx.drawText(detailX, detailY + lineH, buf);
            } else {
                char n1[8], n2[8];
                formatNoteName(ci.minNote, n1, sizeof(n1));
                formatNoteName(ci.maxNote, n2, sizeof(n2));
                std::snprintf(buf, sizeof(buf), "Range: %s - %s", n1, n2);
                gfx.setTextColor(skin.secondary);
                gfx.drawText(detailX, detailY + lineH, buf);
            }
        }
    } else {
        // Show routing summary?
        int countA=0, countB=0, countD=0;
        for(int i=0; i<16; i++) {
            if((midi_mask_a_ >> i) & 1) countA++;
            if((midi_mask_b_ >> i) & 1) countB++;
            if((midi_mask_d_ >> i) & 1) countD++;
        }
        gfx.setTextColor(skin.secondary);
        std::snprintf(buf, sizeof(buf), "Routes: A[%d] B[%d] D[%d]", countA, countB, countD);
        gfx.drawText(detailX, detailY, buf);
    }

    // Scrollbar indicator if needed (shifted left to avoid map)
    int visibleRows = 7;
    if ((int)MidiAdvanceFocus::Count > visibleRows) {
        int sbH = h - 45; 
        int sbY = startY;
        int knobH = std::max(4, sbH * visibleRows / (int)MidiAdvanceFocus::Count);
        int knobY = sbY + (sbH - knobH) * midi_adv_scroll_ / ((int)MidiAdvanceFocus::Count - visibleRows);
        gfx.fillRect(mapX - 6, sbY, 2, sbH, skin.cellOff);
        gfx.fillRect(mapX - 6, knobY, 2, knobH, skin.cursor);
    }
}


bool ProjectPage::adjustMidiInput(int delta) {
    const auto current = GroovePuterPlatform::cardputerMidiInputRoutingConfig();
    auto next = current;
    if (main_focus_ == MainFocus::MidiInputEnabled) next = InputUi::stepEnabled(current);
    else if (main_focus_ == MainFocus::MidiInputChannel) next = InputUi::stepChannel(current, delta);
    else if (main_focus_ == MainFocus::MidiInputTarget) next = InputUi::stepTarget(current, delta);
    else return false;
    if (!GroovePuterPlatform::setCardputerMidiInputRoutingConfig(next))
        UI::showToast("MIDI input save failed", 1400);
    return true;
}

// PROJECT -> MIDI OUT. Stored in the project (Save keeps it); the MIDI
// dispatcher applies it and silences the wire that is switched off.
bool ProjectPage::stepMidiOutDestination(int delta) {
    auto& scenes = mini_acid_.sceneManager();
    const auto current =
        GroovePuterMidi::midiOutDestinationFromStored(scenes.midiOutDestination());
    const auto next = delta < 0
        ? GroovePuterMidi::previousMidiOutDestination(current)
        : GroovePuterMidi::nextMidiOutDestination(current);
    scenes.setMidiOutDestination(static_cast<int>(next));
    GroovePuterState::markSceneMutated();
    return true;
}

namespace {
bool seqtrakProfileAvailable() {
    return GroovePuterMidi::midiDeviceCapabilitiesForProfile(
               GroovePuterPlatform::pendingCardputerMidiDeviceProfile())
               .hasDeepStudio ||
           GroovePuterMidi::midiDeviceCapabilitiesForProfile(
               GroovePuterMidi::midiDeviceProfileRuntime().profile())
               .hasDeepStudio;
}

const char* seqtrakBootViewLabel(GroovePuterPlatform::SeqtrakBootView view) {
    switch (view) {
        case GroovePuterPlatform::SeqtrakBootView::Off: return "OFF";
        case GroovePuterPlatform::SeqtrakBootView::Hub: return "HUB";
        case GroovePuterPlatform::SeqtrakBootView::Melody: return "MELODY";
        case GroovePuterPlatform::SeqtrakBootView::Drums: return "DRUMS";
    }
    return "OFF";
}
}  // namespace

bool ProjectPage::stepSeqtrakBootView(int delta) {
    if (!seqtrakProfileAvailable()) {
        UI::showToast("SELECT SEQTRAK PROFILE", 1300);
        return true;
    }
    const int cur = static_cast<int>(GroovePuterPlatform::loadCardputerSeqtrakBootView());
    const int step = (delta < 0) ? -1 : 1;
    const auto next = static_cast<GroovePuterPlatform::SeqtrakBootView>((cur + step + 4) % 4);
    if (!GroovePuterPlatform::saveCardputerSeqtrakBootView(next)) {
        UI::showToast("SEQTRAK BOOT SAVE FAILED", 1200);
        return true;
    }
    char toast[32];
    std::snprintf(toast, sizeof(toast), "BOOT: %s", seqtrakBootViewLabel(next));
    UI::showToast(toast, 1000);
    return true;
}

bool ProjectPage::handleEvent(UIEvent& ui_event) {
    if (ui_event.event_type != GROOVEPUTER_KEY_DOWN) return false;

    if (dialog_type_ == DialogType::ExportMap) return handleExportMap(ui_event);
    if (confirmingReplacement()) {
        if (ui_event.scancode == GROOVEPUTER_ESCAPE || ui_event.key == '\b') closeDialog();
        else if (ui_event.scancode == GROOVEPUTER_LEFT) dialog_focus_ = DialogFocus::List;
        else if (ui_event.scancode == GROOVEPUTER_RIGHT) dialog_focus_ = DialogFocus::Cancel;
        else if (!ui_event.repeat && (ui_event.key == '\n' || ui_event.key == '\r')) {
            if (dialog_focus_ == DialogFocus::Cancel) closeDialog();
            else if (dialog_type_ == DialogType::ConfirmLoad) {
                dialog_type_ = DialogType::Load;
                return loadSceneAtSelection();
            } else if (dialog_type_ == DialogType::ConfirmNew) {
                dialog_type_ = DialogType::NewProject;
                return createNewSceneNamed();
            } else {
                dialog_focus_ = DialogFocus::Cancel;
                return clearProject();
            }
        }
        return true;
    }

    if (dialog_type_ == DialogType::ImportMidi) {
        if (ui_event.key == '\t' &&
            GroovePuterUi::midiFileManager().mode() == GroovePuterUi::MidiFileManager::Mode::Browse) {
            openMidiAdvanceDialog();
            return true;
        }
        char activatedPath[GroovePuterUi::MidiFileManager::kPathBytes]{};
        const auto result = GroovePuterUi::midiFileManager().handleEvent(
            ui_event, activatedPath, sizeof(activatedPath));
        if (result == GroovePuterUi::MidiFileManager::EventResult::FileActivated) {
            midi_selected_path_ = activatedPath;
            openMidiAdvanceDialog();
            return true;
        }
        if (result == GroovePuterUi::MidiFileManager::EventResult::CloseRequested) {
            closeDialog();
            return true;
        }
        return true;
    }

    if (dialog_type_ == DialogType::Load) {
        if (delete_pending_) {
            if (ui_event.repeat) return true;
            // Only Enter confirms; any other key (Esc included) cancels.
            if (ui_event.key == '\n' || ui_event.key == '\r') {
                return deleteSelectionInDialog();
            }
            delete_pending_ = false;
            return true;
        }
        if (ui_event.scancode == GROOVEPUTER_ESCAPE || ui_event.key == '\b') {
            closeDialog();
            return true;
        }
        if (ui_event.scancode == GROOVEPUTER_LEFT) {
            dialog_focus_ = DialogFocus::List;
            return true;
        }
        if (ui_event.scancode == GROOVEPUTER_RIGHT) {
            dialog_focus_ = DialogFocus::Cancel;
            return true;
        }
        if (ui_event.scancode == GROOVEPUTER_UP && dialog_focus_ == DialogFocus::List) {
            moveSelection(-1);
            return true;
        }
        if (ui_event.scancode == GROOVEPUTER_DOWN && dialog_focus_ == DialogFocus::List) {
            moveSelection(1);
            return true;
        }
        if (ui_event.key == 'x' || ui_event.key == 'X') {
            if (dialog_focus_ == DialogFocus::List && !scenes_.empty()) {
                delete_pending_ = true;
            }
            return true;
        }
        if (ui_event.key == 'r' || ui_event.key == 'R') {
            if (dialog_focus_ == DialogFocus::List) openRenameDialog();
            return true;
        }
        if (ui_event.key == '\n' || ui_event.key == '\r') {
            if (dialog_focus_ == DialogFocus::Cancel) {
                closeDialog();
                return true;
            }
            if (ui_event.repeat || scenes_.empty()) return true;
            return confirmReplacement(DialogType::ConfirmLoad) || loadSceneAtSelection();
        }
        return true;
    }

    if (dialog_type_ == DialogType::MidiImportTracks) {
        return handleMidiImportTracks(ui_event);
    }

    if (dialog_type_ == DialogType::MidiAdvance) {
        if (midi_target_ == MidiTarget::Confirm) {
            if (ui_event.repeat) return true;
            if (midi_advance_focus_ == MidiAdvanceFocus::Import &&
                (ui_event.key == 'r' || ui_event.key == 'R')) return importMidiAtSelection();
            midi_target_ = MidiTarget::Manual;
            midi_confirm_bars_ = 0;
        }
        if (ui_event.scancode == GROOVEPUTER_ESCAPE) {
            returnToMidiBrowser();
            return true;
        }
        int focus = (int)midi_advance_focus_;

        // UP / DOWN
        if (ui_event.scancode == GROOVEPUTER_UP) {
            if (midi_advance_focus_ == MidiAdvanceFocus::TrackMap) {
                midi_map_cursor_ -= 4;
                if (midi_map_cursor_ < 0) midi_map_cursor_ += 16;
                return true;
            }
            focus--;
            if (focus < 0) focus = (int)MidiAdvanceFocus::Count - 1;
            midi_advance_focus_ = static_cast<MidiAdvanceFocus>(focus);
            
            if (midi_advance_focus_ == MidiAdvanceFocus::TrackMap) {
                midi_advance_focus_ = MidiAdvanceFocus::LengthBars; 
            }
            
            if ((int)midi_advance_focus_ < midi_adv_scroll_) {
                midi_adv_scroll_ = (int)midi_advance_focus_;
            }
            if ((int)midi_advance_focus_ > (int)MidiAdvanceFocus::Count - 5) {
                midi_adv_scroll_ = (int)MidiAdvanceFocus::Count - 5;
            }
            return true;
        }
        if (ui_event.scancode == GROOVEPUTER_DOWN) {
            if (midi_advance_focus_ == MidiAdvanceFocus::TrackMap) {
                midi_map_cursor_ = (midi_map_cursor_ + 4) % 16;
                return true;
            }
            focus++;
            if (focus >= (int)MidiAdvanceFocus::Count) focus = 0;
            midi_advance_focus_ = static_cast<MidiAdvanceFocus>(focus);
            
            if (midi_advance_focus_ == MidiAdvanceFocus::TrackMap) {
                midi_advance_focus_ = MidiAdvanceFocus::Import;
            }

            if ((int)midi_advance_focus_ >= midi_adv_scroll_ + 5) {
                midi_adv_scroll_ = (int)midi_advance_focus_ - 4;
            }
            if (midi_advance_focus_ == MidiAdvanceFocus::Mode) {
                midi_adv_scroll_ = 0;
            }
            return true;
        }
        
        // LEFT / RIGHT
        if (ui_event.scancode == GROOVEPUTER_RIGHT) {
            if (midi_advance_focus_ == MidiAdvanceFocus::TrackMap) {
                if ((midi_map_cursor_ % 4) < 3) midi_map_cursor_++;
                return true;
            }
            // Enter map from settings
            if (midi_advance_focus_ != MidiAdvanceFocus::Import && midi_advance_focus_ != MidiAdvanceFocus::Cancel) {
                midi_advance_focus_ = MidiAdvanceFocus::TrackMap;
                return true;
            }
        }
        
        if (ui_event.scancode == GROOVEPUTER_LEFT) {
            if (midi_advance_focus_ == MidiAdvanceFocus::TrackMap) {
                if ((midi_map_cursor_ % 4) == 0) {
                    midi_advance_focus_ = MidiAdvanceFocus::StartPattern; 
                } else {
                    midi_map_cursor_--;
                }
                return true;
            }
        }

        char key = ui_event.key;
        if (key == '\r' || key == '\n') {
            if (midi_advance_focus_ == MidiAdvanceFocus::Import) {
                if (!ui_event.repeat) return importMidiAtSelection();
                return true;
            }
            if (midi_advance_focus_ == MidiAdvanceFocus::Cancel) { returnToMidiBrowser(); return true; }
            
            if (midi_advance_focus_ == MidiAdvanceFocus::TrackMap) {
                 // Toggle Routing: . -> A -> B -> D -> .
                 int ch = midi_map_cursor_ + 1; // 1-based
                 bool isA = (midi_mask_a_ >> (ch-1)) & 1;
                 bool isB = (midi_mask_b_ >> (ch-1)) & 1;
                 bool isD = (midi_mask_d_ >> (ch-1)) & 1;
                 
                 // Clear all first
                 midi_mask_a_ &= ~(1 << (ch-1)); 
                 midi_mask_b_ &= ~(1 << (ch-1)); 
                 midi_mask_d_ &= ~(1 << (ch-1));
                 
                 if (isA) {
                     midi_mask_b_ |= (1 << (ch-1)); 
                 } else if (isB) {
                     midi_mask_d_ |= (1 << (ch-1));
                 } else if (isD) {
                     // Nothing (already cleared)
                 } else {
                     midi_mask_a_ |= (1 << (ch-1));
                 }
                 return true;
            }
        }
        if (key == '\b') { returnToMidiBrowser(); return true; }

        int delta = 0;
        if (ui_event.scancode == GROOVEPUTER_LEFT) delta = -1;
        if (ui_event.scancode == GROOVEPUTER_RIGHT) delta = 1;
        if (key == '-' || key == '_') delta = -1;
        if (key == '=' || key == '+') delta = 1;

        switch (midi_advance_focus_) {
            case MidiAdvanceFocus::Mode:
                if (delta != 0) {
                    midi_import_profile_ = (midi_import_profile_ == MidiImportProfile::Loud) ? MidiImportProfile::Clean : MidiImportProfile::Loud;
                    return true;
                }
                break;
            case MidiAdvanceFocus::StartPattern:
                if (delta != 0) {
                    const int oldTarget = midi_import_start_pattern_;
                    midi_import_start_pattern_ += delta;
                    if (midi_import_start_pattern_ < 0) midi_import_start_pattern_ = 0;
                    if (midi_import_start_pattern_ >= kMaxPatterns) midi_import_start_pattern_ = kMaxPatterns - 1;
                    if (oldTarget != midi_import_start_pattern_) midi_target_ = MidiTarget::Manual;
                    return true;
                }
                break;
            case MidiAdvanceFocus::AutoFind:
                if (delta != 0 || key == ' ') { midi_import_append_ = !midi_import_append_; return true; }
                break;
            case MidiAdvanceFocus::FromBar:
                if (delta != 0) {
                    midi_import_from_bar_ += delta;
                    if (midi_import_from_bar_ < 0) midi_import_from_bar_ = 0;
                    if (midi_import_from_bar_ > 511) midi_import_from_bar_ = 511;
                    return true;
                }
                break;
            case MidiAdvanceFocus::LengthBars:
                if (delta != 0) {
                    midi_import_length_bars_ += delta;
                    if (midi_import_length_bars_ < 0) midi_import_length_bars_ = 0;
                    if (midi_import_length_bars_ > 256) midi_import_length_bars_ = 256;
                    return true;
                }
                break;
            default: break;
        }

        if (midi_advance_focus_ == MidiAdvanceFocus::AutoFind && (key == 'f' || key == 'F' || (key == '\r' || key == '\n'))) {
            if (ui_event.repeat) return true;
            MidiImporter importer(mini_acid_);
            int first = -1;
            MidiImporter::Error err = MidiImporter::Error::ReadError;
            audio_guard_([&]() {
                err = importer.findFreeBlock(midi_selected_path_, midiImportSettings(), first);
            });
            if (err == MidiImporter::Error::None) {
                midi_import_start_pattern_ = first;
                midi_target_ = MidiTarget::Found;
                UI::showToast("Found free block");
            } else {
                midi_target_ = MidiTarget::Blocked;
                UI::showToast(importer.getErrorString(err).c_str());
            }
            return true;
        }

        return true; // Consume all keys in advanced dialog
    }
    if (dialog_type_ == DialogType::SaveAs || dialog_type_ == DialogType::Rename ||
        dialog_type_ == DialogType::NewProject) {
        const bool renaming = dialog_type_ == DialogType::Rename;
        if (save_dialog_focus_ == SaveDialogFocus::Replace &&
            ui_event.key != '\r' && ui_event.key != '\n') save_dialog_focus_ = SaveDialogFocus::Save;
        const auto leaveDialog = [&]() {
            if (renaming) { dialog_type_ = DialogType::Load; save_dialog_focus_ = SaveDialogFocus::Input; }
            else closeDialog();
        };
        if (ui_event.scancode == GROOVEPUTER_ESCAPE) { leaveDialog(); return true; }
        if (save_dialog_focus_ == SaveDialogFocus::Input) {
            std::size_t caret = name_caret_;
            if (ui_event.scancode == GROOVEPUTER_LEFT) {
                ProjectUx::caretLeft(save_name_, caret);
                name_caret_ = static_cast<uint8_t>(caret);
                return true;
            }
            if (ui_event.scancode == GROOVEPUTER_RIGHT &&
                ProjectUx::caretRight(save_name_, caret)) {
                name_caret_ = static_cast<uint8_t>(caret);
                return true;
            }
            // Caret already at the end: Right moves on to the buttons below.
        }
        switch (ui_event.scancode) {
            case GROOVEPUTER_LEFT:
                if (save_dialog_focus_ == SaveDialogFocus::Cancel) save_dialog_focus_ = SaveDialogFocus::Save;
                else if (save_dialog_focus_ == SaveDialogFocus::Save) save_dialog_focus_ = SaveDialogFocus::Randomize;
                else if (save_dialog_focus_ == SaveDialogFocus::Randomize) save_dialog_focus_ = SaveDialogFocus::Input;
                return true;
            case GROOVEPUTER_RIGHT:
                if (save_dialog_focus_ == SaveDialogFocus::Input) save_dialog_focus_ = SaveDialogFocus::Randomize;
                else if (save_dialog_focus_ == SaveDialogFocus::Randomize) save_dialog_focus_ = SaveDialogFocus::Save;
                else if (save_dialog_focus_ == SaveDialogFocus::Save) save_dialog_focus_ = SaveDialogFocus::Cancel;
                return true;
            case GROOVEPUTER_UP:
            case GROOVEPUTER_DOWN:
                if (save_dialog_focus_ == SaveDialogFocus::Input) save_dialog_focus_ = SaveDialogFocus::Randomize;
                else save_dialog_focus_ = SaveDialogFocus::Input;
                return true;
            default: break;
        }
        char key = ui_event.key;
        if (key == 0) {
            if (ui_event.scancode >= GROOVEPUTER_F1 && ui_event.scancode <= GROOVEPUTER_F8) {
                key = static_cast<char>('1' + (ui_event.scancode - GROOVEPUTER_F1));
            }
        }
        if (save_dialog_focus_ == SaveDialogFocus::Input && handleSaveDialogInput(key)) return true;
        if (key == '\n' || key == '\r') {
            if (ui_event.repeat) return true;
            if (dialog_type_ == DialogType::SaveAs && save_dialog_focus_ == SaveDialogFocus::Replace) {
                save_dialog_focus_ = SaveDialogFocus::Save;
                return saveCurrentScene();
            }
            if (save_dialog_focus_ == SaveDialogFocus::Randomize) { randomizeSaveName(); name_caret_ = static_cast<uint8_t>(save_name_.size()); return true; }
            if (save_dialog_focus_ == SaveDialogFocus::Save || save_dialog_focus_ == SaveDialogFocus::Input) {
                if (dialog_type_ == DialogType::NewProject)
                    return confirmReplacement(DialogType::ConfirmNew) || createNewSceneNamed();
                if (renaming) return renameSelectedScene();
                if (save_name_.empty()) randomizeSaveName();
                save_name_ = ProjectUx::canonicalSceneName(save_name_);
                name_caret_ = static_cast<uint8_t>(save_name_.size());
                save_dialog_focus_ = SaveDialogFocus::Input;
                if (SceneStorage::sameSceneName(save_name_, mini_acid_.currentSceneName())) {
                    UI::showToast("SAVE AS: USE A DIFFERENT NAME", 1600);
                    return true;
                }
                if (mini_acid_.sceneNameTaken(save_name_)) {
                    // An orphaned backup, page or Melody must stay recoverable.
                    refreshScenes();
                    auto target = std::find_if(scenes_.begin(), scenes_.end(), [&](const auto& name) {
                        return SceneStorage::sameSceneName(name, save_name_);
                    });
                    if (target == scenes_.end()) {
                        UI::showToast("NAME RESERVED: PICK ANOTHER", 1600);
                        return true;
                    }
                    save_name_ = *target;
                    save_dialog_focus_ = SaveDialogFocus::Replace;
                    UI::showToast("NAME USED: ENTER REPLACES", 1600);
                    return true;
                }
                return saveCurrentScene();
            }
            if (save_dialog_focus_ == SaveDialogFocus::Cancel) { leaveDialog(); return true; }
        }
        if (key == '\b') {
            if (save_dialog_focus_ == SaveDialogFocus::Input) return handleSaveDialogInput(key);
            leaveDialog(); return true;
        }
        return false;
    }

    if (section_ == ProjectSection::Midi && main_focus_ == MainFocus::MidiInputEnabled) {
        if (ui_event.key == 'm' || ui_event.key == 'M') {
            if (!ui_event.repeat) memory_page_ = (memory_page_ + 1) % 3;
            return true;
        }
        memory_page_ = 0;
        if (ui_event.key == 'b' || ui_event.key == 'B') {
            if (!ui_event.repeat) CardputerBle::toggle();
            return true;
        }
    }
    char key = ui_event.key;
    if (main_focus_ == MainFocus::Generation &&
        (key == '\n' || key == '\r' || UIInput::isRight(ui_event) || UIInput::isLeft(ui_event))) {
        if (ui_event.repeat) return true;
        using namespace GroovePuterPlatform;
        if (!atlas4Available()) {
            UI::showToast("ATLAS 4 NOT INSTALLED", 1400);
            return true;
        }
        const auto next = generationMode() == GenerationMode::Off ?
            GenerationMode::Atlas4 : GenerationMode::Off;
        if (!saveDeviceGeneration(next)) UI::showToast("DEVICE SAVE FAILED", 1200);
        return true;
    }
    if (key == '\t') {
        const ProjectSection previousSection = section_;
        int sectionIdx = static_cast<int>(section_);
        sectionIdx = (sectionIdx + 1) % 4;
        section_ = static_cast<ProjectSection>(sectionIdx);
        int focusIdx = static_cast<int>(main_focus_);
        if (!focusInSection(sectionIdx, focusIdx)) {
            main_focus_ = static_cast<MainFocus>(firstFocusInSection(sectionIdx));
        }
        if (section_ == ProjectSection::Midi) {
            midi_profile_preview_ = ProfileUi::encodePreview(
                GroovePuterPlatform::pendingCardputerMidiDeviceProfile());
            midi_output_preview_ = static_cast<uint8_t>(
                GroovePuterPlatform::pendingCardputerMidiOutputEnabled() ? 1 : 0);
        } else if (previousSection == ProjectSection::Midi) {
            midi_profile_preview_ = ProfileUi::kUnsetPreview;
            midi_output_preview_ = 0xFF;
        }
        return true;
    }

    switch (ui_event.scancode) {
        case GROOVEPUTER_UP: {
            int sectionIdx = static_cast<int>(section_);
            int idx = sectionNextFocus(sectionIdx, static_cast<int>(main_focus_), -1);
            main_focus_ = static_cast<MainFocus>(idx);
            ensureMainFocusVisible(8);
            return true;
        }
        case GROOVEPUTER_DOWN: {
            int sectionIdx = static_cast<int>(section_);
            int idx = sectionNextFocus(sectionIdx, static_cast<int>(main_focus_), 1);
            main_focus_ = static_cast<MainFocus>(idx);
            ensureMainFocusVisible(8);
            return true;
        }
        case GROOVEPUTER_LEFT:
        case GROOVEPUTER_RIGHT: {
            const bool right = (ui_event.scancode == GROOVEPUTER_RIGHT);
            if (main_focus_ == MainFocus::ExportMidi) return openExportMap();
            if (mini_acid_.isPlaying() &&
                (main_focus_ == MainFocus::MidiDevice ||
                 main_focus_ == MainFocus::MidiOutput)) {
                UI::showToast("STOP TO CHANGE ROUTE", 1200);
                return true;
            }
            auto& led = mini_acid_.sceneManager().currentScene().led;
            if (main_focus_ == MainFocus::MidiOutDest) {
                return stepMidiOutDestination(right ? 1 : -1);
            }
            if (main_focus_ == MainFocus::SeqtrakBoot) {
                return stepSeqtrakBootView(right ? 1 : -1);
            }
            if (main_focus_ == MainFocus::MidiInputEnabled ||
                main_focus_ == MainFocus::MidiInputChannel ||
                main_focus_ == MainFocus::MidiInputTarget) {
                return adjustMidiInput(right ? 1 : -1);
            }
            if (main_focus_ == MainFocus::UsbRole) {
                if (!CardputerUsbRoleRuntime::selectableInThisBuild()) return true;
                const UsbBootRole current = usbRoleFromPreview(
                    usb_role_preview_, CardputerUsbRoleRuntime::pendingRole());
                usb_role_preview_ = static_cast<uint8_t>(usbRoleStep(current, right ? 1 : -1));
                return true;
            }
            if (main_focus_ == MainFocus::MidiDevice) {
                const auto pending =
                    GroovePuterPlatform::pendingCardputerMidiDeviceProfile();
                const auto current = ProfileUi::profileFromPreview(
                    midi_profile_preview_, pending);
                const auto next = ProfileUi::stepSelectableProfile(
                    current, right ? 1 : -1);
                midi_profile_preview_ = ProfileUi::encodePreview(next);
                return true;
            }
            if (main_focus_ == MainFocus::MidiOutput) {
                const bool pending =
                    GroovePuterPlatform::pendingCardputerMidiOutputEnabled();
                const bool current = midi_output_preview_ == 0xFF
                    ? pending : midi_output_preview_ != 0;
                midi_output_preview_ = static_cast<uint8_t>(current ? 0 : 1);
                return true;
            }
            if (main_focus_ == MainFocus::Volume) {
                mini_acid_.adjustParameter(MiniAcidParamId::MainVolume, right ? 1 : -1);
                return true;
            }
            if (main_focus_ == MainFocus::VisualStyle) {
                UI::currentStyle = right ? nextStyle(UI::currentStyle) : prevStyle(UI::currentStyle);
                return true;
            }
            if (main_focus_ == MainFocus::LedMode) {
                int m = static_cast<int>(led.mode);
                m += right ? 1 : -1;
                if (m < 0) m = 3;
                if (m > 3) m = 0;
                led.mode = static_cast<LedMode>(m);
                GroovePuterState::markSceneMutated();
                LedManager::instance().testPulse(led);
                return true;
            }
            if (main_focus_ == MainFocus::LedSource) {
                if (led.mode != LedMode::StepTrig) return true;
                int s = static_cast<int>(led.source);
                s += right ? 1 : -1;
                int max = static_cast<int>(VoiceId::Count) - 1;
                if (s < 0) s = max;
                if (s > max) s = 0;
                led.source = static_cast<LedSource>(s);
                GroovePuterState::markSceneMutated();
                LedManager::instance().testPulse(led);
                return true;
            }
            if (main_focus_ == MainFocus::LedColor) {
                int currentIdx = 0;
                for (int i = 0; i < 6; ++i) {
                    if (TAPE_PALETTE[i].rgb.r == led.color.r &&
                        TAPE_PALETTE[i].rgb.g == led.color.g &&
                        TAPE_PALETTE[i].rgb.b == led.color.b) {
                        currentIdx = i;
                        break;
                    }
                }
                currentIdx += right ? 1 : -1;
                if (currentIdx < 0) currentIdx = 5;
                if (currentIdx > 5) currentIdx = 0;
                led.color = TAPE_PALETTE[currentIdx].rgb;
                GroovePuterState::markSceneMutated();
                LedManager::instance().testPulse(led);
                return true;
            }
            if (main_focus_ == MainFocus::LedBri) {
                int currentIdx = 0;
                for (int i = 0; i < BRI_STEP_COUNT; ++i) {
                    if (BRI_STEPS[i] == led.brightness) {
                        currentIdx = i;
                        break;
                    }
                }
                currentIdx += right ? 1 : -1;
                if (currentIdx < 0) currentIdx = BRI_STEP_COUNT - 1;
                if (currentIdx >= BRI_STEP_COUNT) currentIdx = 0;
                led.brightness = BRI_STEPS[currentIdx];
                GroovePuterState::markSceneMutated();
                LedManager::instance().testPulse(led);
                return true;
            }
            if (main_focus_ == MainFocus::LedFlash) {
                if (led.mode != LedMode::StepTrig) return true;
                int currentIdx = 0;
                for (int i = 0; i < 4; ++i) {
                    if (FLASH_STEPS[i] == led.flashMs) {
                        currentIdx = i;
                        break;
                    }
                }
                currentIdx += right ? 1 : -1;
                if (currentIdx < 0) currentIdx = 3;
                if (currentIdx > 3) currentIdx = 0;
                led.flashMs = FLASH_STEPS[currentIdx];
                GroovePuterState::markSceneMutated();
                LedManager::instance().testPulse(led);
                return true;
            }
            return false;
        }
        default: break;
    }

    if (section_ == ProjectSection::Scenes && mini_acid_.projectRecoveryBlocked() &&
        (key == '\n' || key == '\r' || key == 'a' || key == 'A')) {
        UI::showToast("CHECK SD AND RESTART", 2000);
        return true;
    }
    if ((key == 'a' || key == 'A') && main_focus_ == MainFocus::SaveAs) {
        openSaveDialog();  // Save As: a new name
        return true;
    }

    if (key == 'g' || key == 'G') {
        requestPageTransition(0); // Genre Page
        return true;
    }

    if (key == '\n' || key == '\r') {
        if (main_focus_ == MainFocus::MidiOutDest) return stepMidiOutDestination(1);
        if (main_focus_ == MainFocus::SeqtrakBoot) return stepSeqtrakBootView(1);
        if (main_focus_ == MainFocus::MidiInputEnabled ||
            main_focus_ == MainFocus::MidiInputChannel ||
            main_focus_ == MainFocus::MidiInputTarget) return adjustMidiInput(1);
        if (mini_acid_.isPlaying() &&
            (main_focus_ == MainFocus::MidiDevice ||
             main_focus_ == MainFocus::MidiOutput)) {
            UI::showToast("STOP TO CHANGE ROUTE", 1200);
            return true;
        }
        if (main_focus_ == MainFocus::LedTest) {
            LedManager::instance().testPulse(mini_acid_.sceneManager().currentScene().led);
            return true;
        }
        if (main_focus_ == MainFocus::UsbRole) return activateUsbRole();
        if (main_focus_ == MainFocus::MidiDevice) {
            const auto pending =
                GroovePuterPlatform::pendingCardputerMidiDeviceProfile();
            const auto selected = ProfileUi::profileFromPreview(
                midi_profile_preview_, pending);
            if (!GroovePuterPlatform::selectCardputerMidiDeviceProfileForNextBoot(
                    selected)) {
                UI::showToast("MIDI profile save failed", 1400);
                return true;
            }
            midi_profile_preview_ = ProfileUi::encodePreview(selected);
            char toast[64];
            std::snprintf(
                toast, sizeof(toast), "MIDI %s %s",
                ProfileUi::shortName(selected),
                GroovePuterPlatform::cardputerMidiSettingsRestartRequired()
                    ? "SAVED - REBOOT"
                    : "ACTIVE");
            UI::showToast(toast, 1400);
            return true;
        }
        if (main_focus_ == MainFocus::MidiOutput) {
            const bool pending =
                GroovePuterPlatform::pendingCardputerMidiOutputEnabled();
            const bool selected = midi_output_preview_ == 0xFF
                ? pending : midi_output_preview_ != 0;
            if (!GroovePuterPlatform::selectCardputerMidiOutputEnabledForNextBoot(
                    selected)) {
                UI::showToast("MIDI output save failed", 1400);
                return true;
            }
            midi_output_preview_ = static_cast<uint8_t>(selected ? 1 : 0);
            UI::showToast(
                GroovePuterPlatform::cardputerMidiSettingsRestartRequired()
                    ? "MIDI OUTPUT SAVED - REBOOT"
                    : "MIDI OUTPUT ACTIVE",
                1400);
            return true;
        }
        if (main_focus_ == MainFocus::Load) { openLoadDialog(); return true; }
        if (main_focus_ == MainFocus::SaveAs) return saveOwnName();
        if (main_focus_ == MainFocus::New) return createNewScene();
        if (main_focus_ == MainFocus::ImportMidi) { openImportMidiDialog(); return true; }
        if (main_focus_ == MainFocus::ExportMidi && ui_event.repeat) return true;
        if (main_focus_ == MainFocus::ExportMidi) return exportMidiAtSelection();
        if (main_focus_ == MainFocus::ClearProject) return confirmReplacement(DialogType::ConfirmClear);

        if (main_focus_ == MainFocus::VisualStyle) { UI::currentStyle = nextStyle(UI::currentStyle); return true; }
        
        auto& led = mini_acid_.sceneManager().currentScene().led;
        if (main_focus_ == MainFocus::LedMode) {
            led.mode = static_cast<LedMode>((static_cast<int>(led.mode) + 1) % 4);
            GroovePuterState::markSceneMutated();
            LedManager::instance().testPulse(led);
            return true;
        }
        if (main_focus_ == MainFocus::LedSource) {
                if (led.mode != LedMode::StepTrig) return true;
            led.source = static_cast<LedSource>((static_cast<int>(led.source) + 1) % static_cast<int>(VoiceId::Count));
            switch (led.source) {
                case LedSource::SynthA: led.color = TAPE_PALETTE[1].rgb; break;
                case LedSource::SynthB: led.color = TAPE_PALETTE[2].rgb; break;
                case LedSource::DrumKick: led.color = TAPE_PALETTE[0].rgb; break;
                case LedSource::DrumSnare: led.color = TAPE_PALETTE[3].rgb; break;
                case LedSource::DrumClap: led.color = TAPE_PALETTE[5].rgb; break;
                default: led.color = TAPE_PALETTE[4].rgb; break;
            }
            GroovePuterState::markSceneMutated();
            LedManager::instance().testPulse(led);
            return true;
        }
        if (main_focus_ == MainFocus::LedColor) {
            int currentIdx = 0;
            for (int i=0; i<6; ++i) if (TAPE_PALETTE[i].rgb.r == led.color.r && TAPE_PALETTE[i].rgb.g == led.color.g) currentIdx = i;
            led.color = TAPE_PALETTE[(currentIdx + 1) % 6].rgb;
            GroovePuterState::markSceneMutated();
            LedManager::instance().testPulse(led);
            return true;
        }
        if (main_focus_ == MainFocus::LedBri) {
            int currentIdx = 0;
            for (int i = 0; i < BRI_STEP_COUNT; ++i) if (BRI_STEPS[i] == led.brightness) currentIdx = i;
            led.brightness = BRI_STEPS[(currentIdx + 1) % BRI_STEP_COUNT];
            GroovePuterState::markSceneMutated();
            LedManager::instance().testPulse(led);
            return true;
        }
        if (main_focus_ == MainFocus::LedFlash) {
                if (led.mode != LedMode::StepTrig) return true;
            int currentIdx = 0;
            for (int i=0; i<4; ++i) if (FLASH_STEPS[i] == led.flashMs) currentIdx = i;
            led.flashMs = FLASH_STEPS[(currentIdx + 1) % 4];
            GroovePuterState::markSceneMutated();
            LedManager::instance().testPulse(led);
            return true;
        }
    }
    return false;
}

const std::string & ProjectPage::getTitle() const {
  static std::string title = "PROJECT";
  return title;
}

std::unique_ptr<MultiPageHelpDialog> ProjectPage::getHelpDialog() {
  return std::make_unique<MultiPageHelpDialog>(*this);
}

int ProjectPage::getHelpFrameCount() const {
  return 3;
}

void ProjectPage::drawHelpFrame(IGfx& gfx, int frameIndex, Rect bounds) const {
  if (bounds.w <= 0 || bounds.h <= 0) return;
  switch (frameIndex) {
    case 0:
      drawHelpPageProject(gfx, bounds.x, bounds.y, bounds.w, bounds.h);
      break;
    case 1:
      drawHelpPageMIDI(gfx, bounds.x, bounds.y, bounds.w, bounds.h);
      break;
    case 2:
      drawHelpPageSettings(gfx, bounds.x, bounds.y, bounds.w, bounds.h);
      break;
    default:
      break;
  }
}

void ProjectPage::draw(IGfx& gfx) {
    const auto skin = UI::arrangementStyle();
  UI::drawStandardHeader(gfx, mini_acid_, "PROJECT");
  if (dialog_type_ == DialogType::ExportMap) {
    drawExportMap(gfx);
    return;
  }
  if (dialog_type_ == DialogType::MidiImportTracks) {
    drawMidiImportTracks(gfx);
    return;
  }
  if (dialog_type_ == DialogType::MidiAdvance) {
    drawMidiAdvanceDialog(gfx);
    return;
  }
  if (confirmingReplacement()) {
    drawReplacementDialog(gfx);
    return;
  }

  const int x = Layout::COL_1;
  const int line_h = gfx.fontHeight();
  int sectionIdx = static_cast<int>(section_);
  int firstFocus = 0;
  int lastFocus = 0;
  sectionRange(sectionIdx, firstFocus, lastFocus);
  auto& led = mini_acid_.sceneManager().currentScene().led;

  if (dialog_type_ != DialogType::None) LayoutManager::clearContent(gfx);
  if (dialog_type_ == DialogType::ImportMidi) {
    const Rect midiBrowserBounds(Layout::CONTENT.x, Layout::CONTENT.y,
                                 Layout::CONTENT.w, Layout::CONTENT.h);
    GroovePuterUi::midiFileManager().draw(gfx, midiBrowserBounds, "IMPORT");
    return;
  }

  if (dialog_type_ == DialogType::Load || dialog_type_ == DialogType::SaveAs ||
      dialog_type_ == DialogType::Rename || dialog_type_ == DialogType::NewProject) {
    const int w = Layout::CONTENT.w - 2 * Layout::CONTENT_PAD_X;
    const int h = Layout::CONTENT.h - 2 * Layout::CONTENT_PAD_Y;
    const int yStart = Layout::CONTENT.y + Layout::CONTENT_PAD_Y;
    int dialogW = w - 16;
    if (dialogW < 80) dialogW = w - 4;
    int dialogH = h - 16;
    if (dialogH < 70) dialogH = h - 4;
    const int dialogX = x + (w - dialogW) / 2;
    const int dialogY = yStart + (h - dialogH) / 2;

    gfx.fillRect(dialogX, dialogY, dialogW, dialogH, skin.background);
    gfx.drawRect(dialogX, dialogY, dialogW, dialogH, skin.cursor);

    if (dialog_type_ == DialogType::Load) {
      if (!delete_pending_) {
        UI::publishShellInfo("ENT LOAD  R RENAME  X DELETE  ESC");
      }
      const int headerH = line_h + 4;
      const int cancelH = line_h + 8;
      const int listY = dialogY + headerH + 2;
      const int listH = dialogH - headerH - cancelH - 10;
      const int rowH = line_h + 3;
      const int visibleRows = std::max(1, listH / rowH);
      ensureSelectionVisible(visibleRows);
      gfx.setTextColor(skin.text);
      gfx.drawText(dialogX + 4, dialogY + 2, "Load Scene");

      if (scenes_.empty()) {
        gfx.setTextColor(skin.secondary);
        gfx.drawText(dialogX + 6, listY + 2, "No files");
      } else {
        const int rows = std::min(visibleRows,
                                  static_cast<int>(scenes_.size()) - scroll_offset_);
        for (int row = 0; row < rows; ++row) {
          const int index = scroll_offset_ + row;
          const int rowY = listY + row * rowH;
          const bool selected = index == selection_index_;
          if (selected) {
            gfx.fillRect(dialogX + 2, rowY, dialogW - 4, rowH, skin.cellOff);
            gfx.drawRect(dialogX + 2, rowY, dialogW - 4, rowH, skin.cursor);
          }
          gfx.setTextColor(selected ? skin.text : skin.secondary);
          Widgets::drawClippedText(gfx, dialogX + 6, rowY + 1,
                                   dialogW - 12, scenes_[index].c_str());
        }
      }

      const int buttonWidth = 60;
      const int buttonX = dialogX + (dialogW - buttonWidth) / 2;
      const int buttonY = dialogY + dialogH - cancelH - 4;
      if (delete_pending_ && !scenes_.empty()) {
        // Confirmation replaces the Cancel button; the name is shortened to fit.
        std::string shown = scenes_[selection_index_];
        char msg[96];
        for (;;) {
          std::snprintf(msg, sizeof(msg), "DELETE %s? ENTER=YES ESC=NO", shown.c_str());
          if (gfx.measureText(msg) <= dialogW - 8 || shown.size() <= 1) break;
          shown.pop_back();
        }
        gfx.fillRect(dialogX + 2, buttonY, dialogW - 4, cancelH, skin.cellOff);
        gfx.drawRect(dialogX + 2, buttonY, dialogW - 4, cancelH, skin.warning);
        gfx.setTextColor(skin.text);
        gfx.drawText(dialogX + 5, buttonY + (cancelH - line_h) / 2, msg);
        return;
      }
      const bool focused = dialog_focus_ == DialogFocus::Cancel;
      gfx.fillRect(buttonX, buttonY, buttonWidth, cancelH, skin.cellOff);
      gfx.drawRect(buttonX, buttonY, buttonWidth, cancelH,
                   focused ? skin.cursor : skin.secondary);
      gfx.setTextColor(focused ? skin.text : skin.secondary);
      gfx.drawText(buttonX + (buttonWidth - textWidth(gfx, "Cancel")) / 2,
                   buttonY + (cancelH - line_h) / 2, "Cancel");
      return;
    }

    UI::publishShellInfo("L/R CARET  ENT OK  ESC CANCEL");
    gfx.setTextColor(skin.text);
    gfx.drawText(dialogX + 4, dialogY + 2,
                 dialog_type_ == DialogType::Rename     ? "Rename Project"
                 : dialog_type_ == DialogType::NewProject ? "NEW PROJECT"
                 : save_dialog_focus_ == SaveDialogFocus::Replace ? "REPLACE? ENTER YES / ESC NO"
                                                           : "SAVE AS");
    const int inputH = line_h + 8;
    const int inputY = dialogY + line_h + 6;
    gfx.fillRect(dialogX + 4, inputY, dialogW - 8, inputH, skin.cellOff);
    const bool inputFocused = save_dialog_focus_ == SaveDialogFocus::Input;
    gfx.drawRect(dialogX + 4, inputY, dialogW - 8, inputH,
                 inputFocused ? skin.cursor : skin.secondary);
    gfx.setTextColor(skin.text);
    gfx.drawText(dialogX + 8, inputY + (inputH - line_h) / 2,
                 save_name_.c_str());
    if (inputFocused) {
      // Caret: a 2px underline under the character at the caret (or a cell
      // past the end), so it stays readable on the 240x135 screen.
      const std::size_t caret = std::min<std::size_t>(name_caret_, save_name_.size());
      const std::string before = save_name_.substr(0, caret);
      const int caretX = dialogX + 8 + (before.empty() ? 0 : gfx.measureText(before.c_str()));
      char at[2] = {caret < save_name_.size() ? save_name_[caret] : '_', 0};
      const int cellW = std::max(4, gfx.measureText(at));
      const int baseY = inputY + (inputH - line_h) / 2 + line_h;
      gfx.fillRect(caretX, baseY, cellW, 2, skin.cursor);
    }

    const bool replace = save_dialog_focus_ == SaveDialogFocus::Replace;
    const char* buttons[] = {"RND", replace ? "REPLACE" :
        dialog_type_ == DialogType::NewProject ? "NEW" : "SAVE", "ESC"};
    const SaveDialogFocus focuses[] = {
        SaveDialogFocus::Randomize,
        SaveDialogFocus::Save,
        SaveDialogFocus::Cancel,
    };
    const int buttonWidth = (dialogW - 16) / 3;
    for (int index = 0; index < 3; ++index) {
      const int buttonX = dialogX + 4 + index * (buttonWidth + 4);
      const int buttonY = inputY + inputH + 6;
      const bool focused = save_dialog_focus_ == focuses[index] || (replace && index == 1);
      gfx.fillRect(buttonX, buttonY, buttonWidth, line_h + 8, skin.cellOff);
      gfx.drawRect(buttonX, buttonY, buttonWidth, line_h + 8,
                   focused ? skin.cursor : skin.secondary);
      gfx.setTextColor(focused ? skin.text : skin.secondary);
      gfx.drawText(buttonX + (buttonWidth - textWidth(gfx, buttons[index])) / 2,
                   buttonY + 4, buttons[index]);
    }
    return;
  }

  UI::publishPanel(UI::Panel::Project);
  const auto style = UI::arrangementStyle();
  const auto& body = Layout::CONTENT;
  gfx.fillRect(body.x, body.y, body.w, body.h, style.background);
  constexpr int tabW = (Layout::CONTENT.w - 2 * Layout::CONTENT_PAD_X) / 4;
  const int tabY = body.y + 3;
  const int right = body.x + body.w - Layout::CONTENT_PAD_X - 1;
  gfx.drawLine(x, tabY + 10, right, tabY + 10, style.rule);
  for (int i = 0; i < 4; ++i) {
    const int tabX = x + i * tabW;
    const char* tab = sectionName(i);
    const bool active = i == sectionIdx;
    if (active) gfx.fillRect(tabX, tabY - 1, tabW - 1, 10, style.chip);
    gfx.setTextColor(active ? style.chipText : style.secondary);
    gfx.drawText(tabX + (tabW - gfx.measureText(tab)) / 2, tabY, tab);
  }

  // Six settings and their context hint must end before the performance HUD.
  constexpr int visibleRows = 6;
  constexpr int labelX = Layout::COL_1 + 3;
  constexpr int valueX = 98;
  const bool device = section_ == ProjectSection::Device;
  const auto edits = projectEdits();
  const int firstRowY = tabY + (device ? 15 : 14);
  const int rowPitch = device ? 14 : 11;
  section_row_offset_ = ProjectUx::windowStart(
      static_cast<int>(main_focus_) - firstFocus, lastFocus - firstFocus + 1,
      visibleRows, section_row_offset_);
  for (int row = 0; row < visibleRows; ++row) {
    const int focusIdx = firstFocus + section_row_offset_ + row;
    if (focusIdx > lastFocus) break;
    const MainFocus focus = static_cast<MainFocus>(focusIdx);
    const bool selected = focus == main_focus_;
    const char* label = "";
    switch (focus) {
      case MainFocus::Load: label = "Load Scene"; break;
      case MainFocus::SaveAs: label = "Save"; break;
      case MainFocus::New: label = "New"; break;
      case MainFocus::ImportMidi: label = "Import MIDI"; break;
      case MainFocus::ExportMidi: label = "Export MIDI"; break;
      case MainFocus::ClearProject: label = "Clear Project"; break;
      case MainFocus::VisualStyle: label = "Theme"; break;
      case MainFocus::Generation: label = "Generation"; break;
      case MainFocus::Volume: label = "Main Volume"; break;
      case MainFocus::LedMode: label = "Mode"; break;
      case MainFocus::LedSource: label = "Source"; break;
      case MainFocus::LedColor: label = "Color"; break;
      case MainFocus::LedBri: label = "Brightness"; break;
      case MainFocus::LedFlash: label = "Flash"; break;
      case MainFocus::LedTest: label = "Test LED"; break;
      case MainFocus::UsbRole: label = "USB Role"; break;
      case MainFocus::MidiDevice: label = "Device Profile"; break;
      case MainFocus::MidiOutput: label = "External MIDI"; break;
      case MainFocus::MidiInputEnabled: label = "MIDI Input"; break;
      case MainFocus::MidiInputChannel: label = "Input Channel"; break;
      case MainFocus::MidiInputTarget: label = "Input Route"; break;
      case MainFocus::MidiOutDest: label = "MIDI OUT:"; break;
      case MainFocus::SeqtrakBoot: label = "SEQTRAK Boot"; break;
    }
    char line[48]{};
    int level = -1;
    bool available = true;
    switch (focus) {
      case MainFocus::Load:
        if (mini_acid_.projectRecoveryBlocked())
          std::snprintf(line, sizeof(line), "SD ERROR / RESTART");
        else if (const char* source = mini_acid_.projectRecoverySource())
          std::snprintf(line, sizeof(line), "RECOVERED %s", source);
        break;
      case MainFocus::SaveAs:
        if (mini_acid_.projectRecoveryBlocked()) {
          std::snprintf(line, sizeof(line), "BLOCKED");
        } else {
          std::snprintf(line, sizeof(line), "%s%s%s%s", edits.scene ? "UNSAVED" :
                        mini_acid_.savedProjectAvailable() ? "SAVED" : "NEW",
                        edits.working() ? " | " : "", workingLabel(edits),
                        edits.working() ? "*" : "");
        }
        break;
      case MainFocus::ExportMidi:
        std::snprintf(line, sizeof(line), "%s", mini_acid_.sceneManager().currentScene()
            .songExportMap.assigned ? "L/R MAP" : "SET MAP");
        break;
      case MainFocus::New:
      case MainFocus::ImportMidi:
      case MainFocus::ClearProject:
        break;
      case MainFocus::VisualStyle:
        std::snprintf(line, sizeof(line), "%s", UI::themeName(UI::currentStyle));
        break;
      case MainFocus::Generation:
        available = GroovePuterPlatform::atlas4Available();
        std::snprintf(line, sizeof(line), "%s", !available ? "OFF  NO ATLAS 4" :
            GroovePuterPlatform::generationMode() == GroovePuterPlatform::GenerationMode::Off ?
            "OFF" : "ATLAS 4");
        break;
      case MainFocus::Volume:
        level = (int)(mini_acid_.miniParameter(MiniAcidParamId::MainVolume).normalized() * 100.0f + 0.5f);
        std::snprintf(line, sizeof(line), "%d%%", level);
        break;
      case MainFocus::LedMode:
        std::snprintf(line, sizeof(line), "%s", LED_MODE_NAMES[static_cast<int>(led.mode)]);
        break;
      case MainFocus::LedSource:
        available = led.mode == LedMode::StepTrig;
        std::snprintf(line, sizeof(line), "%s", VOICE_ID_NAMES[static_cast<int>(led.source)]);
        break;
      case MainFocus::LedColor: {
        int colorIdx = 0;
        for (int i = 0; i < 6; ++i) {
          if (TAPE_PALETTE[i].rgb.r == led.color.r &&
              TAPE_PALETTE[i].rgb.g == led.color.g &&
              TAPE_PALETTE[i].rgb.b == led.color.b) {
            colorIdx = i;
            break;
          }
        }
        std::snprintf(line, sizeof(line), "%s", TAPE_PALETTE[colorIdx].name);
        break;
      }
      case MainFocus::LedBri:
        level = (led.brightness * 100u + 127u) / 255u;
        std::snprintf(line, sizeof(line), "%d%%", level);
        break;
      case MainFocus::LedFlash:
        available = led.mode == LedMode::StepTrig;
        std::snprintf(line, sizeof(line), "%ums", (unsigned)led.flashMs);
        break;
      case MainFocus::LedTest: std::snprintf(line, sizeof(line), "ENTER"); break;
      case MainFocus::UsbRole: {
        if (!CardputerUsbRoleRuntime::selectableInThisBuild()) {
          available = false;
          std::snprintf(line, sizeof(line), "COMPUTER (fixed)");
        } else {
          const UsbBootRole pending = CardputerUsbRoleRuntime::pendingRole();
          const UsbBootRole selected = usbRoleFromPreview(usb_role_preview_, pending);
          std::snprintf(line, sizeof(line), "<%s>%s", usbRoleLabel(selected),
                        selected != pending ? "*" : "");
        }
        break;
      }
      case MainFocus::MidiDevice: {
        available = !mini_acid_.isPlaying();
        const auto pending = GroovePuterPlatform::pendingCardputerMidiDeviceProfile();
        const auto selected = ProfileUi::profileFromPreview(midi_profile_preview_, pending);
        std::snprintf(line, sizeof(line), "<%s>%s",
                      ProfileUi::shortName(selected), selected != pending ? "*" : "");
        break;
      }
      case MainFocus::MidiOutput: {
        available = !mini_acid_.isPlaying();
        const bool pending =
            GroovePuterPlatform::pendingCardputerMidiOutputEnabled();
        const bool selectedOutput = midi_output_preview_ == 0xFF
            ? pending : midi_output_preview_ != 0;
        std::snprintf(line, sizeof(line), "<%s>%s",
                      MidiOutputModeUi::outputModeName(selectedOutput),
                      selectedOutput != pending ? "*" : "");
        break;
      }
      case MainFocus::MidiInputEnabled: {
        const auto input = GroovePuterPlatform::cardputerMidiInputRoutingConfig();
        std::snprintf(line, sizeof(line), "<%s>", InputUi::enabledName(input.enabled));
        break;
      }
      case MainFocus::MidiInputChannel: {
        const auto input = GroovePuterPlatform::cardputerMidiInputRoutingConfig();
        char channel[12]; InputUi::formatChannel(input, channel, sizeof(channel));
        std::snprintf(line, sizeof(line), "<%s>", channel);
        break;
      }
      case MainFocus::MidiInputTarget: {
        const auto input = GroovePuterPlatform::cardputerMidiInputRoutingConfig();
        std::snprintf(line, sizeof(line), "<%s>", InputUi::targetName(input.target));
        break;
      }
      case MainFocus::MidiOutDest:
        std::snprintf(line, sizeof(line), "<%s>",
                      GroovePuterMidi::midiOutDestinationName(
                          GroovePuterMidi::midiOutDestinationFromStored(
                              mini_acid_.sceneManager().midiOutDestination())));
        break;
      case MainFocus::SeqtrakBoot:
        if (seqtrakProfileAvailable()) {
          std::snprintf(line, sizeof(line), "%s",
                        seqtrakBootViewLabel(GroovePuterPlatform::loadCardputerSeqtrakBootView()));
        } else {
          available = false;
          std::snprintf(line, sizeof(line), "SEQTRAK ONLY");
        }
        break;
    }
    const int rowY = firstRowY + row * rowPitch;
    // Actions focus their label. A frame means this value cannot change now.
    const bool action = section_ == ProjectSection::Scenes || focus == MainFocus::LedTest;
    if (selected) {
      const int focusX = (action ? labelX : valueX) - 3;
      const int focusW = gfx.measureText(action ? label : line) + 5;
      if (available) gfx.fillRect(focusX, rowY - 2, focusW, 11, style.cursor);
      else gfx.drawRect(focusX, rowY - 2, focusW, 11, style.cursor);
    }
    gfx.setTextColor(action && selected ? style.background :
                     (action || selected) ? style.text : style.secondary);
    gfx.drawText(labelX, rowY, label);
    if (*line) {
      gfx.setTextColor((focus == MainFocus::SaveAs && edits.any()) || focus == MainFocus::Load
                       ? skin.warning : !available || action ? style.secondary :
                       selected ? style.background : style.ink);
      gfx.drawText(valueX, rowY, line);
    }
    if (level >= 0) {
      // A compact level scale shares the numeric readout's rounding.
      const int start = right - 99;
      gfx.drawLine(start, rowY + 3, right, rowY + 3, style.rule);
      if (level) gfx.fillRect(start, rowY + 2, std::min(level, 100), 3, style.ink);
    }
  }
  // DEVICE: battery as an information row below the settings (not focusable).
  // The percent is an estimate from the voltage, so the voltage is shown too;
  // this board has no charging signal, so no charging icon is claimed.
  if (device) {
    const auto battery = GroovePuterPlatform::batteryStatus();
    char value[24];
    if (battery.available) {
      std::snprintf(value, sizeof(value), "%d%%  %u.%02uV",
                    static_cast<int>(battery.percent),
                    static_cast<unsigned>(battery.millivolts / 1000u),
                    static_cast<unsigned>((battery.millivolts % 1000u) / 10u));
    } else {
      std::snprintf(value, sizeof(value), "N/A");
    }
    const int rowY = firstRowY + 3 * rowPitch + 6;
    gfx.drawLine(x, rowY - 10, right, rowY - 10, style.rule);
    gfx.setTextColor(battery.available && battery.percent <= 15 ? skin.warning : style.secondary);
    gfx.drawText(labelX, rowY, "Battery");
    gfx.drawText(valueX, rowY, value);
  }
  char hint[64] = "ENT SELECT  TAB SECTION";
  if (device) {
    std::snprintf(hint, sizeof(hint), "%s", main_focus_ == MainFocus::Generation &&
        !GroovePuterPlatform::atlas4Available() ? "ATLAS 4 NOT INSTALLED" : "L/R CHANGE  TAB SECTION");
  } else if (section_ == ProjectSection::Scenes && mini_acid_.projectRecoveryBlocked()) {
    std::snprintf(hint, sizeof(hint), "CHECK SD AND RESTART");
  } else if (section_ == ProjectSection::Scenes && main_focus_ == MainFocus::SaveAs) {
    std::snprintf(hint, sizeof(hint), "ENT SAVE  A SAVE AS  TAB SECTION");
  } else if (section_ == ProjectSection::Scenes &&
             main_focus_ == MainFocus::ExportMidi) {
    std::snprintf(hint, sizeof(hint), "%s", mini_acid_.isPlaying()
        ? "STOP BEFORE EXPORT"
        : "EXPORT /MIDI; TEMP MACROS OMITTED");
  } else if (section_ == ProjectSection::Midi) {
    if (main_focus_ == MainFocus::UsbRole) {
      const auto pending = CardputerUsbRoleRuntime::pendingRole();
      const auto selected = usbRoleFromPreview(usb_role_preview_, pending);
      if (!CardputerUsbRoleRuntime::selectableInThisBuild()) {
        std::snprintf(hint, sizeof(hint), "USB ROLE FIXED IN THIS BUILD");
      } else if (selected != pending) {
        std::snprintf(hint, sizeof(hint), "ENTER SAVE; THEN ENTER RESTART");
      } else if (CardputerUsbRoleRuntime::restartPending() && edits.any()) {
        std::snprintf(hint, sizeof(hint), "%s  SAVE BEFORE RESTART",
                      edits.working() ? workingLabel(edits) : "UNSAVED");
      } else if (CardputerUsbRoleRuntime::restartPending()) {
        std::snprintf(hint, sizeof(hint), "NOW %s; ENTER RESTART", usbRoleLabel(CardputerUsbRoleRuntime::activeRole()));
      } else {
        const bool host = pending == UsbBootRole::Host;
        std::snprintf(hint, sizeof(hint), "%s: %s", usbRoleLabel(pending), host
            ? (GroovePuterMidi::CardputerUsbHostMidi::isConnected() ? "CONNECTED" : "NO KEYBOARD") : "ACTIVE");
      }
    } else if (main_focus_ == MainFocus::MidiDevice) {
      const auto pending = GroovePuterPlatform::pendingCardputerMidiDeviceProfile();
      const auto selected = ProfileUi::profileFromPreview(midi_profile_preview_, pending);
      std::snprintf(hint, sizeof(hint), "%s", mini_acid_.isPlaying()
          ? "STOP TO CHANGE ROUTE"
          : (selected != pending ? "ENTER SAVE PROFILE"
              : (GroovePuterPlatform::cardputerMidiSettingsRestartRequired()
                     ? "PROFILE: REBOOT REQUIRED"
                     : "PROFILE ACTIVE IN COMPUTER MODE")));
    } else if (main_focus_ == MainFocus::MidiOutput) {
      const bool pending =
          GroovePuterPlatform::pendingCardputerMidiOutputEnabled();
      const bool selectedOutput = midi_output_preview_ == 0xFF
          ? pending : midi_output_preview_ != 0;
      std::snprintf(hint, sizeof(hint), "%s", mini_acid_.isPlaying()
                    ? "STOP TO CHANGE ROUTE"
                    : (selectedOutput != pending ? "ENTER SAVE OUTPUT MODE"
                        : (GroovePuterPlatform::cardputerMidiSettingsRestartRequired()
                               ? "OUTPUT MODE: REBOOT REQUIRED"
                               : "INTERNAL SOUND IS ALWAYS ACTIVE")));
    } else if (main_focus_ == MainFocus::MidiInputEnabled) {
      std::snprintf(hint, sizeof(hint), "B BLE %s  M RAM  ENTER MIDI IN", CardputerBle::status());
    } else if (main_focus_ == MainFocus::MidiInputChannel) {
      std::snprintf(hint, sizeof(hint), "INPUT FILTER: OMNI OR CH1..16");
    } else if (main_focus_ == MainFocus::MidiOutDest) {
      std::snprintf(hint, sizeof(hint), "NOTES+CLOCK OUT; SAVE KEEPS IT");
    } else if (main_focus_ == MainFocus::SeqtrakBoot) {
      std::snprintf(hint, sizeof(hint), "OPEN SEQTRAK STUDIO AFTER BOOT");
    } else {
      std::snprintf(hint, sizeof(hint), "PERFORM ROUTE FOLLOWS PERFORM TARGET");
    }
  } else if (section_ == ProjectSection::Led) {
    std::snprintf(hint, sizeof(hint), "%s", main_focus_ == MainFocus::LedTest ? "ENTER: 150MS TEST PULSE"
        : ((main_focus_ == MainFocus::LedSource || main_focus_ == MainFocus::LedFlash) && led.mode != LedMode::StepTrig
           ? "N/A: SOURCE + FLASH REQUIRE STEP MODE" : "TEST: CURRENT COLOR + BRIGHTNESS"));
  }
  const int hintY = LayoutManager::lastLineY(gfx);
  gfx.drawLine(x, hintY - 3, right, hintY - 3, style.rule);
  gfx.setTextColor(style.secondary);
  Widgets::drawClippedText(gfx, x, hintY, right - x + 1, hint);

  if (section_ == ProjectSection::Midi && main_focus_ == MainFocus::MidiInputEnabled) {
    const auto d = CardputerBle::diagnostics();
    if (memory_page_ || d.stage) {
      // Clear the complete list area, including the partially covered row
      // above the old diagnostic overlay. Keep the tab bar and HUD intact.
      const int top = tabY + 12;
      gfx.fillRect(x, top, right-x+1, body.y+body.h-top, style.background);
      char info[48];
      auto row = [&](int n) {
        Widgets::drawClippedText(gfx,x,top+2+11*n,right-x+1,info);
      };
      gfx.setTextColor(style.ink);
      if (memory_page_) {
        constexpr const char* labels[] = {"PRE LCD","LCD","I2S","AUDIO","DELAYS","SD",
                                          "USB+ENC","ENGINE","UI","READY","PRE BLE","NIMBLE"};
        static_assert(sizeof(labels)/sizeof(*labels)==unsigned(CardputerBle::Point::Count));
        std::snprintf(info,sizeof(info),"RAM %u/2   FREE B   MAX B   M %s",
                      unsigned(memory_page_),memory_page_==1 ? "NEXT" : "BACK");
        row(0);
        for (int i=0;i<6;++i) {
          const int idx = (memory_page_-1)*6+i;
          const auto m = CardputerBle::memory(static_cast<CardputerBle::Point>(idx));
          if (m.available())
            std::snprintf(info,sizeof(info),"%-8s %7u %7u",labels[idx],
                          unsigned(m.freeBytes),unsigned(m.largest));
          else std::snprintf(info,sizeof(info),"%-8s       -       -",labels[idx]);
          row(i+1);
        }
      } else {
        // Preserve the failure sample even after NimBLE releases memory.
        std::snprintf(info,sizeof(info),"BLE DIAG  %s",CardputerBle::status()); row(0);
        std::snprintf(info,sizeof(info),"STAGE %s",d.stage); row(1);
        std::snprintf(info,sizeof(info),"FREE %u B   MAX %u B",unsigned(d.freeBytes),unsigned(d.largest)); row(2);
        std::snprintf(info,sizeof(info),"MIN  %u B",unsigned(d.minimum)); row(3);
        if (d.required) std::snprintf(info,sizeof(info),"NEED %u B",unsigned(d.required));
        else if (d.code) std::snprintf(info,sizeof(info),"NVS CODE 0x%08X",unsigned(d.code));
        else std::snprintf(info,sizeof(info),"GP75   INTERNAL RAM");
        row(4);
        std::snprintf(info,sizeof(info),"FW %s",GroovePuterBuild::kVersion); row(5);
        std::snprintf(info,sizeof(info),"%s",d.reboot?"REBOOT REQUIRED":"B BLE TOGGLE   M RAM   U/D BACK"); row(6);
      }
    }
  }
  char projInfo[64];
  std::snprintf(projInfo, sizeof(projInfo), "SCENE %s",
                mini_acid_.currentSceneName().c_str());
  char projStatus[32];
  std::snprintf(projStatus, sizeof(projStatus), "THEME: %s",
                UI::themeName(UI::currentStyle));
  // Keep all 32 name characters visible before spending space on the theme.
  const bool themeFits = gfx.measureText(projInfo) + gfx.measureText(projStatus) + 8
                         <= Layout::FOOTER.w - 2 * Layout::CONTENT_PAD_X;
  UI::publishShellInfo(projInfo, themeFits ? projStatus : nullptr);

  UI::drawStandardFooter(gfx, "[TAB]SECT [U/D]ITEM [L/R]VAL", "[ENT]SELECT [ESC]BACK");
}

int ProjectPage::firstFocusInSection(int sectionIdx) {
  if (sectionIdx == 0) return (int)ProjectPage::MainFocus::Load;
  if (sectionIdx == 1) return (int)ProjectPage::MainFocus::VisualStyle;
  if (sectionIdx == 2) return (int)ProjectPage::MainFocus::LedMode;
  if (sectionIdx == 3) return (int)ProjectPage::MainFocus::UsbRole;
  return 0;
}

int ProjectPage::lastFocusInSection(int sectionIdx) {
  if (sectionIdx == 0) return (int)ProjectPage::MainFocus::ClearProject;
  if (sectionIdx == 1) return (int)ProjectPage::MainFocus::Volume;
  if (sectionIdx == 2) return (int)ProjectPage::MainFocus::LedTest;
  if (sectionIdx == 3) return (int)ProjectPage::MainFocus::SeqtrakBoot;
  return 0;
}

bool ProjectPage::focusInSection(int sectionIdx, int focusIdx) {
  ProjectPage::MainFocus f = static_cast<ProjectPage::MainFocus>(focusIdx);
  if (sectionIdx == 0) return f >= ProjectPage::MainFocus::Load && f <= ProjectPage::MainFocus::ClearProject;
  if (sectionIdx == 1) return f >= ProjectPage::MainFocus::VisualStyle && f <= ProjectPage::MainFocus::Volume;
  if (sectionIdx == 2) return f >= ProjectPage::MainFocus::LedMode && f <= ProjectPage::MainFocus::LedTest;
  if (sectionIdx == 3) return f >= ProjectPage::MainFocus::UsbRole && f <= ProjectPage::MainFocus::SeqtrakBoot;
  return false;
}

int ProjectPage::sectionNextFocus(int section, int current, int delta) {
  int first = firstFocusInSection(section);
  int last = lastFocusInSection(section);
  int span = last - first + 1;
  if (span <= 0) return first;
  int idx = current;
  if (idx < first || idx > last) idx = first;
  idx -= first;
  idx = (idx + delta + span) % span;
  return first + idx;
}
