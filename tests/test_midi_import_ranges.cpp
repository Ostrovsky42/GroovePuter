// Regression tests for PROJECT > Import MIDI. Exercise the real AutoFind and
// Execute handlers, the SDL storage adapter and a project reload. Each case
// owns a fresh directory under the host runner's isolated working directory.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

#define private public
#include "src/ui/pages/project_page.h"
#undef private
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/midi_importer.h"
#include "src/audio/pattern_paging.h"
#include "tools/gen_probe/probe_display.h"

SerialMock Serial;
SDMock SD;

namespace {
namespace fs = std::filesystem;
constexpr uint16_t kDrums = 1u << 9;

class Storage : public SceneStorageSdl {
 public:
  int writes = 0;
  bool writeScene(const SceneManager& manager) override {
    ++writes;
    return SceneStorageSdl::writeScene(manager);
  }
};

// 96 PPQ. A on channel 1, kick on 10. A second kick (when present)
// lands exactly on the next bar. An optional later event has no route.
bool writeFile(bool secondKick, bool unroutedTail) {
  std::vector<unsigned char> events{0, 0x90, 60, 100, 0, 0x99, 36, 100};
  if (secondKick) events.insert(events.end(), {0x83, 0, 0x99, 36, 90});
  if (unroutedTail) events.insert(events.end(), {0x86, 0, 0x9f, 65, 90});
  events.insert(events.end(), {0, 0xff, 0x2f, 0});
  const unsigned char header[] = {
      'M','T','h','d',0,0,0,6,0,0,0,1,0,96,
      'M','T','r','k',0,0,0,static_cast<unsigned char>(events.size())};
  std::ofstream out("input.mid", std::ios::binary);
  out.write(reinterpret_cast<const char*>(header), sizeof header);
  out.write(reinterpret_cast<const char*>(events.data()), events.size());
  out.close();
  return out.good();
}

enum class Protect { Snare, Tones, SynthB, AfterFind, DamagedPage, Manual, SongRef };
struct Case {
  const char* name;
  int start;
  int length;  // zero selects AUTO
  int markedSlot;
  int expected; // -1 means no import is allowed
  Protect protect = Protect::Snare;
  bool routeA = false;
  bool secondKick = false;
  bool unroutedTail = false;
};

constexpr Case cases[] = {
    {"control",          0, 1, 16,  0},
    {"silent-timbres",   0, 1,  0,  1, Protect::Tones},
    {"A-and-drums",      0, 1,  0,  1, Protect::Snare, true},
    {"other-bank",       8, 1,  8,  9},
    {"auto",             0, 0, 16,  0},
    {"song-reference",   0, 1, 16,  1, Protect::SongRef},
    {"unrouted-B",       0, 1,  0,  0, Protect::SynthB},
    {"unrouted-tail",    0, 0,  1,  0, Protect::Snare, false, false, true},
    {"cross-page",      15, 0, 17, 15, Protect::Snare, false, true},
    {"skip-busy-page",  15, 0, 16, 17, Protect::Snare, false, true},
    {"no-space",       255, 1,255, -1},
    {"no-partial-copy",255, 0,254, -1, Protect::Snare, false, true},
    {"changed-target",   0, 1,  0, -1, Protect::AfterFind},
    {"damaged-page",    15, 0,  0, -1, Protect::DamagedPage, false, true},
    {"manual-confirm",   0, 1,  0,  0, Protect::Manual},
};

#define CHECK(cond) do {                                                       \
  if (!(cond)) {                                                               \
    std::fprintf(stderr, "FAIL %s line %d: %s\n", test.name, __LINE__, #cond); \
    return false;                                                              \
  }                                                                            \
} while (0)

bool run(const Case& test) {
  CHECK(fs::create_directory(test.name));
  fs::current_path(test.name);
  SD.setRoot(fs::current_path());
  PatternPagingService::resetLoadedPageIndex();
  CHECK(PatternPagingService::setProjectName(test.name));
  Storage storage;
  MiniAcid engine(44100.0f, &storage);
  engine.init();
  auto& manager = engine.sceneManager();
  manager.wipeToZero();
  CHECK(engine.saveSceneAs(test.name));
  auto select = [&](int global) {
    manager.setPage(songPatternPage(global));
    return manager.currentPageIndex() == songPatternPage(global);
  };
  auto drums = [&](int global) -> DrumPatternSet& {
    return manager.currentScene().drumBanks[songPatternBank(global)]
        .patterns[songPatternIndexInBank(global)];
  };
  auto& scene = manager.currentScene();
  const int marker = test.markedSlot;
  auto synthB = [&]() -> SynthPattern& {
    return scene.synthBBanks[songPatternBank(marker)].patterns[songPatternIndexInBank(marker)];
  };
  auto preserved = [&]() {
    if (test.protect == Protect::Tones)
      return drums(marker).rimChoiceMask() == 8 && drums(marker).cymbalMask() == 128;
    if (test.protect == Protect::SynthB) return synthB().steps[4].note == 63;
    return bool(drums(marker).voices[1].steps[5].hit);
  };
  if (test.protect != Protect::AfterFind) {
    CHECK(select(marker));
    if (test.protect == Protect::Tones) {
      drums(marker).voices[4].steps[3].setPrefersRim(true);
      drums(marker).voices[5].steps[7].setCymbal(true);
    } else if (test.protect == Protect::SynthB) {
      synthB().steps[4].note = 63;
    } else {
      drums(marker).voices[1].steps[5].hit = true;
    }
    CHECK(manager.saveCurrentPage());
    CHECK(select(0));
    CHECK(engine.saveSceneAs(test.name));
    CHECK(engine.loadSceneByName(test.name));
    CHECK(select(marker) && preserved());
    CHECK(select(0));
  }
  // A loaded project may select slot zero for row 0. Isolate content checks
  // from reference checks, then create an explicit reference in the latter.
  for (auto track : {SongTrack::SynthA, SongTrack::SynthB, SongTrack::Drums})
    manager.clearSongPattern(0, track);
  if (test.protect == Protect::SongRef)
    manager.setSongPattern(1, SongTrack::Drums, 0);
  const fs::path damaged = fs::path("grooveputer/patterns") / test.name / "page_01.gpp";
  if (test.protect == Protect::DamagedPage) {
    CHECK(!PatternPagingService::pageExists(1));
    std::ofstream(damaged) << "invalid";
    CHECK(PatternPagingService::pageExists(1));
  }
  CHECK(writeFile(test.secondKick, test.unroutedTail));
  // A single note at tick zero occupies one bar. The first tick of the
  // following bar must extend the selectable slice before AutoFind.
  const auto scan = MidiImporter(engine).scanFile("input.mid");
  CHECK(scan.valid);
  CHECK(scan.estimatedBars == (test.unroutedTail ? 3 : test.secondKick ? 2 : 1));
  CHECK(scan.channels[9].barMask == (test.secondKick ? 3u : 1u));
  NullGfx gfx;
  ProjectPage page(gfx, engine, AudioGuard{});
  page.dialog_type_ = ProjectPage::DialogType::MidiAdvance;
  page.midi_selected_path_ = "input.mid";
  page.midi_import_start_pattern_ = test.start;
  page.midi_import_length_bars_ = test.length;
  page.midi_mask_a_ = test.routeA ? 1 : 0;
  page.midi_mask_b_ = 0;
  page.midi_mask_d_ = kDrums;
  auto press = [&](ProjectPage::MidiAdvanceFocus focus, char key) {
    page.midi_advance_focus_ = focus;
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = key;
    return page.handleEvent(e);
  };
  const int before = storage.writes;
  if (test.protect == Protect::Manual) {
    // A deliberate manual replacement is still available, but an accidental
    // Enter on an occupied slot cannot perform it.
    CHECK(press(ProjectPage::MidiAdvanceFocus::Import, '\r'));
    CHECK(storage.writes == before && preserved());
    CHECK(page.dialog_type_ == ProjectPage::DialogType::MidiAdvance);
    CHECK(press(ProjectPage::MidiAdvanceFocus::Import, '\r'));
    CHECK(storage.writes == before && preserved());
    CHECK(press(ProjectPage::MidiAdvanceFocus::Import, 'r'));
    CHECK(storage.writes > before && page.dialog_type_ == ProjectPage::DialogType::None);
    CHECK(engine.loadSceneByName(test.name));
    CHECK(!preserved() && drums(test.start).voices[0].steps[0].hit);
    return true;
  }
  CHECK(press(ProjectPage::MidiAdvanceFocus::AutoFind, 'f'));
  const int chosen = page.midi_import_start_pattern_;
  CHECK(manager.currentPageIndex() == 0 && storage.writes == before);
  if (test.protect == Protect::AfterFind) {
    CHECK(chosen == 0);
    drums(marker).voices[1].steps[5].hit = true;
  }
  CHECK(press(ProjectPage::MidiAdvanceFocus::Import, '\r'));
  CHECK(manager.currentPageIndex() == 0);
  if (test.expected < 0) {
    CHECK(chosen == test.start);
    CHECK(storage.writes == before);
    CHECK(page.dialog_type_ == ProjectPage::DialogType::MidiAdvance);
    CHECK(select(test.start));
    CHECK(!drums(test.start).voices[0].steps[0].hit);
    CHECK(select(marker) && preserved());
    if (test.protect == Protect::AfterFind) return true; // unsaved edit stays live
    if (test.protect == Protect::DamagedPage) {
      CHECK(fs::file_size(damaged) == 7);
      CHECK(fs::remove(damaged)); // remove the synthetic fault before reload
    }
    CHECK(select(0));
  } else {
    CHECK(storage.writes > before);
    CHECK(page.dialog_type_ == ProjectPage::DialogType::None);
  }
  CHECK(engine.loadSceneByName(test.name));
  CHECK(select(marker) && preserved());
  if (test.expected < 0) {
    CHECK(select(test.start));
    CHECK(!drums(test.start).voices[0].steps[0].hit);
  } else {
    CHECK(chosen == test.expected);
    CHECK(select(chosen));
    CHECK(drums(chosen).voices[0].steps[0].hit);
    if (test.routeA) {
      const auto& a = scene.synthABanks[songPatternBank(chosen)].patterns[songPatternIndexInBank(chosen)];
      CHECK(a.steps[0].note == 60);
    }
    if (test.secondKick) {
      CHECK(select(chosen + 1));
      CHECK(drums(chosen + 1).voices[0].steps[0].hit);
    }
  }
  return true;
}
} // namespace

int main() {
  const auto root = std::filesystem::current_path();
  int failures = 0;
  for (const auto& test : cases) {
    if (!run(test)) ++failures;
    else std::printf("MIDI import %s PASS\n", test.name);
    std::filesystem::current_path(root);
  }
  return failures ? 1 : 0;
}
