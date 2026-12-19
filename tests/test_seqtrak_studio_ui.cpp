#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <vector>

#include "platform_sdl/scene_storage_sdl.h"
#include "seqtrak_drum_fixture.h"
#include "seqtrak_ui_screen.h"
#include "src/input/performance_keyboard.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/midi/seqtrak/quick_midi.h"
#include "src/platform/cardputer_midi_settings_session.h"
#include "src/platform/cardputer_ui_session.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/pages/project_page.h"
#include "src/ui/seqtrak_studio.h"
#include "src/ui/workflow_mode.h"

SerialMock Serial;
SDMock SD;

using namespace seqtrak;

namespace {

struct StudioDevice {
  Assembler assembler{0};
  seqtrak::Frame response{};
  std::vector<std::array<uint8_t, 8>> notesByPart[3];
  uint8_t project{1};

  StudioDevice() {
    notesByPart[0].push_back({0, 60, 0, 60, 100, 64, 0, 120});
    notesByPart[1].push_back({0, 60, 0, 64, 90, 64, 0, 120});
    notesByPart[2].push_back({0, 60, 0, 67, 95, 64, 0, 120});
  }

  bool send(Packet packet) {
    if (assembler.consume(packet) != AssembleResult::Complete) return true;
    auto f = assembler.frame();
    if (f.bytes[2] == 0x10) return true;
    response = f;
    response.bytes[2] = 0x10;
    response.size = 9;
    if (f.bytes[6] == 0x75) {
      const uint8_t p = static_cast<uint8_t>(f.bytes[7] >> 4);
      const uint8_t idx = f.bytes[8];
      if (p < 3 && idx < notesByPart[p].size()) {
        for (auto b : notesByPart[p][idx]) response.bytes[response.size++] = b;
      }
    } else if (f.bytes[6] == 1 && f.bytes[8] == 0x15) {
      response.bytes[response.size++] = project;
    } else if (f.bytes[8] == 0x16) {
      response.bytes[response.size++] = 0;
      response.bytes[response.size++] = 16;
    } else {
      response.bytes[response.size++] = 0;
    }
    response.bytes[response.size++] = 0xf7;
    return true;
  }

  void deliver(Reader& r, unsigned t, unsigned gen) {
    if (!response.size) return;
    for (unsigned i = 0; i < response.size; i += 3) {
      unsigned n = response.size - i;
      Packet p{};
      p.bytes[0] = n > 3 ? 4 : 4 + n;
      for (unsigned j = 0; j < 3 && j < n; ++j) p.bytes[j + 1] = response.bytes[i + j];
      r.receive(p, t, gen);
    }
    response = {};
  }
};

UIEvent makeKey(char k, bool alt = false, bool ctrl = false, bool meta = false) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.key = k;
  e.alt = alt;
  e.ctrl = ctrl;
  e.meta = meta;
  return e;
}

UIEvent makeScan(KeyScanCode sc, bool alt = false, bool ctrl = false, bool meta = false) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.scancode = sc;
  e.alt = alt;
  e.ctrl = ctrl;
  e.meta = meta;
  return e;
}

}  // namespace

int main() {
  Screen gfx;
  gfx.begin();
  auto dir = (std::filesystem::temp_directory_path() / "gp-seqtrak-studio-XXXXXX").string();
  const auto* created = mkdtemp(dir.data());
  assert(created);
  const std::filesystem::path root(created);
  std::filesystem::current_path(root);
  SD.setRoot(root);
  assert(PatternPagingService::setProjectName("test"));

  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine{44100, &storage};
  engine.init();
  AudioGuard guard{[](void*) {}, [](void*) {}, &engine};

  auto& profile = GroovePuterMidi::midiDeviceProfileRuntime();
  profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
  GroovePuterPlatform::selectCardputerMidiDeviceProfileForNextBoot(
      GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
  GroovePuterPlatform::saveCardputerSeqtrakBootView(
      GroovePuterPlatform::SeqtrakBootView::Off);

  auto& reader = deviceReader();
  StudioDevice dev;
  unsigned now = 1;
  auto pumpMelody = [&]() {
    for (unsigned i = 0; i < 1500 && !reader.view(); ++i) {
      reader.service(now, 1, true, true, true, [&](Packet p) { return dev.send(p); });
      dev.deliver(reader, now++, 1);
      seqtrak::editor().tick(false, now);
    }
  };

  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  display.setAudioGuard(guard);
  display.dismissSplash();

  // 1) SEQTRAK HUB rendering, channel navigation, CC7 volume & CC23 mute, Enter into Melody & Drums.
  display.goToPage(WorkflowPages::kGenre);
  assert(display.currentPageIndex() == WorkflowPages::kGenre);

  // Alt+T from kGenre opens Studio (default lastView = Hub).
  assert(display.handleEvent(makeKey('t', true)));
  assert(seqtrak::studio().hubOpen() && seqtrak::studio().anyOpen());
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("SEQTRAK HUB") != std::string::npos);
  assert(gfx.text.find("CH08 SYNTH 1") != std::string::npos);
  assert(gfx.text.find("M? V?") != std::string::npos);

  // QuickMidi drain helper.
  std::vector<std::array<uint8_t, 3>> sentCc;
  uint32_t quickMs = 1000;
  auto drainQuick = [&]() {
    quickMs += 20;
    seqtrak::quickMidi().service(
        quickMs, true, false,
        [](uint8_t, uint8_t, uint8_t) { return true; },
        [](uint8_t, uint8_t, uint8_t) { return true; },
        [&](uint8_t ch, uint8_t cc, uint8_t val) {
          sentCc.push_back({ch, cc, val});
          return true;
        });
  };
  drainQuick();
  sentCc.clear();

  // Default selectedTrack is 7 (CH08 SYNTH 1).
  // Honest status when USB is not ready: reports NO USB and does not send.
  seqtrak::quickMidi().service(
      quickMs++, false, false, false,
      [](uint8_t, uint8_t, uint8_t) { return true; },
      [](uint8_t, uint8_t, uint8_t) { return true; },
      [&](uint8_t ch, uint8_t cc, uint8_t val) {
        sentCc.push_back({ch, cc, val});
        return true;
      });
  assert(display.handleEvent(makeScan(GROOVEPUTER_RIGHT)));
  assert(sentCc.empty());
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("NO USB") != std::string::npos);

  // Initial values are unknown. Confirm the first absolute volume.
  drainQuick();
  sentCc.clear();
  assert(display.handleEvent(makeScan(GROOVEPUTER_LEFT, false, true)));
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("SET V99?") != std::string::npos);
  assert(sentCc.empty());
  assert(display.handleEvent(makeScan(GROOVEPUTER_LEFT, false, true)));
  drainQuick();
  assert(sentCc.back() == (std::array<uint8_t, 3>{7, 7, 99}));

  // The first mute needs confirmation, and subsequent CC commands stay independent.
  sentCc.clear();
  assert(display.handleEvent(makeScan(GROOVEPUTER_RIGHT)));
  assert(display.handleEvent(makeKey('m')));
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("SET MUTE ON?") != std::string::npos);
  assert(display.handleEvent(makeKey('m')));
  drainQuick();
  assert(sentCc.size() == 2);
  assert(sentCc[0] == (std::array<uint8_t, 3>{7, 7, 104}));
  assert(sentCc[1] == (std::array<uint8_t, 3>{7, 23, 127}));
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("M> V>104") != std::string::npos);

  // Move down to CH11 SAMPLER (7 -> 8 -> 9 -> 10) and press Enter -> "SAMPLER: 1-7 PADS".
  for (int i = 0; i < 3; ++i) assert(display.handleEvent(makeScan(GROOVEPUTER_DOWN)));
  assert(seqtrak::studio().hubOpen());
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("CH11 SAMPLER") != std::string::npos);

  std::vector<std::array<uint8_t, 3>> samplerOn, samplerOff;
  auto samplerService = [&](uint32_t now) {
    seqtrak::quickMidi().service(now, true, false,
      [&](uint8_t ch, uint8_t note, uint8_t vel) { samplerOn.push_back({ch, note, vel}); return true; },
      [&](uint8_t ch, uint8_t note, uint8_t vel) { samplerOff.push_back({ch, note, vel}); return true; },
      [](uint8_t, uint8_t, uint8_t) { return true; });
  };
  for (int i = 0; i < 7; ++i) {
    assert(display.handleEvent(makeKey(char('1' + i))));
    samplerService(quickMs += 200);
    samplerService(quickMs += 14000);
    assert(samplerOn.size() == unsigned(i + 1) && samplerOff.size() == unsigned(i));
    UIEvent released{};
    released.event_type = GROOVEPUTER_KEY_UP;
    released.key = char('1' + i);
    assert(display.handleEvent(released));
    samplerService(++quickMs);
    assert(samplerOn.back() == (std::array<uint8_t, 3>{10, uint8_t(60 + i), 100}));
    assert(samplerOff.back() == (std::array<uint8_t, 3>{10, uint8_t(60 + i), 0}));
  }
  assert(samplerOn.size() == 7 && samplerOff.size() == 7);

  assert(display.handleEvent(makeKey('\n')));
  assert(seqtrak::editor().open() && !seqtrak::studio().hubOpen());
  gfx.text.clear(); display.update();
  assert(gfx.text.find("SAMPLER") != std::string::npos);
  assert(display.handleEvent(makeKey('[')));
  assert(seqtrak::studio().hubOpen());

  // Wrap down to CH01 KICK (0), then down twice to CH03 CLAP (2), press Enter -> Drums lane 2.
  assert(display.handleEvent(makeScan(GROOVEPUTER_DOWN)));
  assert(display.handleEvent(makeScan(GROOVEPUTER_DOWN)));
  assert(display.handleEvent(makeScan(GROOVEPUTER_DOWN)));
  assert(display.handleEvent(makeKey('\n')));
  assert(!seqtrak::studio().hubOpen() && seqtrak::drumPatterns().open());
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("CLAP STEP 1/") != std::string::npos);

  // Forward to Hub from Drums via ']', select CH09 SYNTH 2 (index 8) and Enter -> Melody S2 (localPart == 1).
  assert(display.handleEvent(makeKey(']')));
  assert(seqtrak::studio().hubOpen() && !seqtrak::drumPatterns().open());
  // Currently at 2 (CLAP); move down 6 steps to 8 (CH09 SYNTH 2).
  for (int i = 0; i < 6; ++i) assert(display.handleEvent(makeScan(GROOVEPUTER_DOWN)));
  assert(display.handleEvent(makeKey('\n')));
  assert(!seqtrak::studio().hubOpen() && seqtrak::editor().open());
  pumpMelody();
  assert(reader.view() && reader.view()->localPart == 1);
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("S2 P1") != std::string::npos);

  // 2) '[' and ']' cycling HUB <-> MELODY <-> DRUMS + refusal during Melody draft.
  // Currently in MELODY. 'N' starts an insert draft (unless step is occupied; move right 1 step first).
  assert(display.handleEvent(makeScan(GROOVEPUTER_RIGHT)));
  assert(display.handleEvent(makeKey('n')));
  assert(!seqtrak::editor().canSwitchToDrums());
  // ']' must refuse switch while draft is active!
  assert(display.handleEvent(makeKey(']')));
  assert(seqtrak::editor().open() && !seqtrak::drumPatterns().open() && !seqtrak::studio().hubOpen());
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("FINISH MELODY EDIT") != std::string::npos);

  // Cancel draft with Esc, then cycle Melody -> Drums -> Hub -> Melody via ']' and '['.
  assert(display.handleEvent(makeKey(27)));
  assert(seqtrak::editor().canSwitchToDrums());
  assert(display.handleEvent(makeKey(']')));
  assert(seqtrak::drumPatterns().open() && !seqtrak::editor().open());
  assert(display.handleEvent(makeKey(']')));
  assert(seqtrak::studio().hubOpen() && !seqtrak::drumPatterns().open());
  assert(display.handleEvent(makeKey('[')));
  assert(seqtrak::drumPatterns().open() && !seqtrak::studio().hubOpen());
  assert(display.handleEvent(makeKey('[')));
  assert(seqtrak::editor().open() && !seqtrak::drumPatterns().open());
  pumpMelody();

  // 5) Alt+H contextual help inside SEQTRAK STUDIO shows "HELP: SEQTRAK".
  assert(display.handleEvent(makeKey('h', true)));
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("HELP: SEQTRAK") != std::string::npos);
  assert(gfx.text.find("=== SEQTRAK STUDIO ===") != std::string::npos);
  // Close help with Esc, then close Studio with Alt+T back to kGenre.
  assert(display.handleEvent(makeKey(27)));
  assert(display.handleEvent(makeKey('t', true)));
  assert(!seqtrak::studio().anyOpen());

  // 2b) Stage 1 isolation: DRUMS -> Alt+T -> '1'..'7' (inc '4' HAT1) -> '[' (MELODY) -> Enter -> Esc.
  {
    auto snapshotTree = [](const std::filesystem::path& dir) {
      std::vector<std::string> entries;
      if (std::filesystem::exists(dir)) {
        for (const auto& entry : std::filesystem::recursive_directory_iterator(dir)) {
          std::string item = entry.path().lexically_relative(dir).string();
          if (entry.is_regular_file()) {
            item += ":" + std::to_string(entry.file_size());
          }
          entries.push_back(std::move(item));
        }
        std::sort(entries.begin(), entries.end());
      }
      return entries;
    };
    const DrumPatternSet localDrumsBefore = engine.sceneManager().getCurrentDrumPattern();
    const uint32_t revBefore = GroovePuterState::sceneRevisionSnapshot().currentRevision;
    const auto undoKindBefore = GroovePuterUndo::undoOwner().kind();
    const uint32_t undoRevBefore = GroovePuterUndo::undoOwner().committedRevision();
    const bool undoHasBefore = GroovePuterUndo::undoOwner().hasUndo();
    const auto filesBefore = snapshotTree(root);

    display.goToPage(WorkflowPages::kDrums);
    display.update();
    assert(display.handleEvent(makeKey('t', true)));
    assert(seqtrak::drumPatterns().open() && !seqtrak::editor().open() &&
           !seqtrak::studio().hubOpen());
    for (int k = '1'; k <= '7'; ++k) {
      assert(display.handleEvent(makeKey(k)));
      assert(seqtrak::drumPatterns().open());
    }
    assert(display.handleEvent(makeKey('4')));
    assert(seqtrak::drumPatterns().open());
    gfx.text.clear();
    display.update();
    assert(gfx.text.find("HAT1 STEP ") != std::string::npos);

    assert(display.handleEvent(makeKey('[')));
    assert(seqtrak::editor().open() && !seqtrak::drumPatterns().open() &&
           !seqtrak::studio().hubOpen());
    pumpMelody();
    gfx.text.clear();
    display.update();
    assert((gfx.text.find("S1 P1") != std::string::npos ||
            gfx.text.find("S2 P1") != std::string::npos ||
            gfx.text.find("DX P1") != std::string::npos) &&
           gfx.text.find("B1.") != std::string::npos &&
           gfx.text.find("DRUMS") == std::string::npos);

    assert(display.handleEvent(makeKey('\n')));
    assert(display.handleEvent(makeKey(27)));
    if (seqtrak::editor().open()) {
      // If Enter started or toggled an editor state that took Esc to cancel, Esc again closes.
      assert(display.handleEvent(makeKey(27)));
    }
    assert(!seqtrak::studio().anyOpen());
    assert(display.currentPageIndex() == WorkflowPages::kDrums);

    const DrumPatternSet& localDrumsAfter = engine.sceneManager().getCurrentDrumPattern();
    for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
      for (int s = 0; s < DrumPattern::kSteps; ++s) {
        assert(localDrumsAfter.voices[v].steps[s].hit ==
               localDrumsBefore.voices[v].steps[s].hit);
        assert(localDrumsAfter.voices[v].steps[s].accent ==
               localDrumsBefore.voices[v].steps[s].accent);
        assert(localDrumsAfter.voices[v].steps[s].velocity ==
               localDrumsBefore.voices[v].steps[s].velocity);
      }
    }
    assert(GroovePuterState::sceneRevisionSnapshot().currentRevision == revBefore);
    assert(GroovePuterUndo::undoOwner().kind() == undoKindBefore);
    assert(GroovePuterUndo::undoOwner().committedRevision() == undoRevBefore);
    assert(GroovePuterUndo::undoOwner().hasUndo() == undoHasBefore);
    assert(snapshotTree(root) == filesBefore);
    display.goToPage(WorkflowPages::kGenre);
  }

  // 2c) Space & external sync (SeqtrakExternal) across HUB, MELODY and DRUMS.
  {
    auto& clock = GroovePuterMidi::transportClockRuntime();
    clock.setSource(GroovePuterMidi::TransportClockSource::GroovePuterInternal);
    clock.setExternalFollowEnabled(true);
    clock.setFollowOutputMuted(false);

    // Hub: Space starts/stops internal transport; SeqtrakExternal toggles follow mute.
    seqtrak::studio().openView(seqtrak::StudioView::Hub, engine, guard, 0);
    assert(seqtrak::studio().hubOpen());
    assert(display.handleEvent(makeKey(' ')) && engine.isPlaying());
    assert(display.handleEvent(makeKey(' ')) && !engine.isPlaying());
    clock.setSource(GroovePuterMidi::TransportClockSource::SeqtrakExternal);
    assert(!clock.followOutputMuted());
    assert(display.handleEvent(makeKey(' ')) && !engine.isPlaying() && clock.followOutputMuted());
    assert(display.handleEvent(makeKey(' ')) && !engine.isPlaying() && !clock.followOutputMuted());
    clock.setSource(GroovePuterMidi::TransportClockSource::GroovePuterInternal);

    // Cycle to Drums: Space toggles Play/Stop without closing DRUMS!
    assert(display.handleEvent(makeKey('[')));
    assert(seqtrak::drumPatterns().open());
    assert(display.handleEvent(makeKey(' ')) && engine.isPlaying());
    display.update();
    assert(seqtrak::drumPatterns().open());
    assert(display.handleEvent(makeKey(' ')) && !engine.isPlaying());
    clock.setSource(GroovePuterMidi::TransportClockSource::SeqtrakExternal);
    assert(display.handleEvent(makeKey(' ')) && !engine.isPlaying() && clock.followOutputMuted());
    clock.setFollowOutputMuted(false);
    clock.setSource(GroovePuterMidi::TransportClockSource::GroovePuterInternal);

    // Cycle to Melody: Space toggles Play/Stop and SeqtrakExternal follow mute.
    assert(display.handleEvent(makeKey('[')));
    assert(seqtrak::editor().open());
    assert(display.handleEvent(makeKey(' ')) && engine.isPlaying());
    assert(display.handleEvent(makeKey(' ')) && !engine.isPlaying());
    clock.setSource(GroovePuterMidi::TransportClockSource::SeqtrakExternal);
    assert(display.handleEvent(makeKey(' ')) && !engine.isPlaying() && clock.followOutputMuted());
    clock.setFollowOutputMuted(false);
    clock.setSource(GroovePuterMidi::TransportClockSource::GroovePuterInternal);
    seqtrak::studio().closeAll();
  }
  assert(display.currentPageIndex() == WorkflowPages::kGenre);

  // 2d) Full Display path: DRUMS -> Alt+T -> 7-lane scan -> Enter Edit -> Alt+R Rhythm Browser import -> Esc.
  // Proves local DrumPatternSet, SceneRevision, UndoOwner and SD files stay untouched.
  {
    auto snapshotTree = [](const std::filesystem::path& dir) {
      std::vector<std::string> entries;
      if (std::filesystem::exists(dir)) {
        for (const auto& entry : std::filesystem::recursive_directory_iterator(dir)) {
          std::string item = entry.path().lexically_relative(dir).string();
          if (entry.is_regular_file()) item += ":" + std::to_string(entry.file_size());
          entries.push_back(std::move(item));
        }
        std::sort(entries.begin(), entries.end());
      }
      return entries;
    };
    const DrumPatternSet localDrumsBefore = engine.sceneManager().getCurrentDrumPattern();
    const uint32_t revBefore = GroovePuterState::sceneRevisionSnapshot().currentRevision;
    const auto undoKindBefore = GroovePuterUndo::undoOwner().kind();
    const uint32_t undoRevBefore = GroovePuterUndo::undoOwner().committedRevision();
    const bool undoHasBefore = GroovePuterUndo::undoOwner().hasUndo();
    const auto filesBefore = snapshotTree(root);

    struct StudioDrumPeer {
      std::array<std::array<bool, 128>, kDrumLanes> hits{};
      Assembler rx{0};
      std::vector<Packet> replies;
      unsigned writes{0};
      void step(Reader& r, uint32_t& t) {
        r.service(t, 1, true, true, true, [&](const Packet& p) {
          if (rx.consume(p) != AssembleResult::Complete) return true;
          const seqtrak::Frame f = rx.frame();
          if (f.bytes[2] == 0x30) {
            seqtrak::Frame rep{};
            rep.bytes = {0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c, f.bytes[6], f.bytes[7], f.bytes[8]};
            rep.size = 9;
            const Address a{f.bytes[6], f.bytes[7], f.bytes[8]};
            if (a == statusAddress()) rep.bytes[rep.size++] = 0;
            else if (a == projectAddress()) rep.bytes[rep.size++] = 1;
            else if (a == modeAddress()) rep.bytes[rep.size++] = 1;
            else if (a.high == 0x01 && a.low == 0x3c) rep.bytes[rep.size++] = 1;
            else if (a.high == 0x30 && a.middle >= 0x50) {
              if (a.low == 0x0f) rep.bytes[rep.size++] = 0;
              else { rep.bytes[rep.size++] = 0; rep.bytes[rep.size++] = 16; }
            } else if (a.high == 0x70 && (a.middle & 0xf0) == 0x40) {
              const uint8_t ln = uint8_t(a.middle & 0x0f);
              if (hits[ln][a.low]) {
                for (uint8_t b : std::array<uint8_t, 6>{60, 100, 0, 60, 0, 120}) {
                  rep.bytes[rep.size++] = b;
                }
              }
            }
            rep.bytes[rep.size++] = 0xf7;
            for (size_t pos = 0; pos < rep.size;) {
              const size_t rem = rep.size - pos;
              const size_t cnt = rem > 3 ? 3 : rem;
              Packet pk{};
              pk.bytes[0] = uint8_t(rem > 3 ? 4 : 4 + cnt);
              for (size_t i = 0; i < cnt; ++i) pk.bytes[i + 1] = rep.bytes[pos++];
              replies.push_back(pk);
            }
          } else {
            ++writes;
            const uint8_t grp = uint8_t(f.bytes[7] & 0xf0);
            const uint8_t ln = uint8_t(f.bytes[7] & 0x0f);
            hits[ln][f.bytes[9]] = (grp == 0x00);
            for (size_t pos = 0; pos < f.size;) {
              const size_t rem = f.size - pos;
              const size_t cnt = rem > 3 ? 3 : rem;
              Packet pk{};
              pk.bytes[0] = uint8_t(rem > 3 ? 4 : 4 + cnt);
              for (size_t i = 0; i < cnt; ++i) pk.bytes[i + 1] = f.bytes[pos++];
              replies.push_back(pk);
            }
          }
          return true;
        });
        auto q = std::move(replies);
        replies.clear();
        for (const auto& p : q) r.receive(p, t, 1);
        t += 2;
      }
    } drumDev;

    display.goToPage(WorkflowPages::kDrums);
    display.update();
    assert(display.handleEvent(makeKey('t', true)));
    assert(seqtrak::drumPatterns().open());
    uint32_t dt = 9000;
    for (int i = 0; i < 4000; ++i) {
      drumDev.step(reader, dt);
      gfx.text.clear();
      display.update();
      if (gfx.text.find("PERC2") != std::string::npos &&
          gfx.text.find("SCANNING") == std::string::npos) break;
    }
    assert(display.handleEvent(makeKey('\n')));  // Add hit on KICK step 0
    for (int i = 0; i < 1000 && !seqtrak::drumPatterns().canSwitchView(); ++i) {
      drumDev.step(reader, dt);
      display.update();
    }
    assert(drumDev.hits[0][0] && drumDev.writes == 1);

    // Alt+R -> Preview -> Import!
    assert(display.handleEvent(makeKey('r', true)));
    assert(display.handleEvent(makeKey('\n')));
    assert(display.handleEvent(makeKey('\n')));
    for (int i = 0; i < 20000; ++i) {
      drumDev.step(reader, dt);
      gfx.text.clear();
      display.update();
      if (gfx.text.find("IMPORT COMPLETE") != std::string::npos) break;
    }
    assert(gfx.text.find("IMPORT COMPLETE") != std::string::npos);
    assert(display.handleEvent(makeKey(27)));
    assert(display.handleEvent(makeKey(27)));
    assert(!seqtrak::studio().anyOpen());

    const DrumPatternSet& localDrumsAfter = engine.sceneManager().getCurrentDrumPattern();
    for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
      for (int s = 0; s < DrumPattern::kSteps; ++s) {
        assert(localDrumsAfter.voices[v].steps[s].hit == localDrumsBefore.voices[v].steps[s].hit);
        assert(localDrumsAfter.voices[v].steps[s].accent == localDrumsBefore.voices[v].steps[s].accent);
        assert(localDrumsAfter.voices[v].steps[s].velocity == localDrumsBefore.voices[v].steps[s].velocity);
      }
    }
    assert(GroovePuterState::sceneRevisionSnapshot().currentRevision == revBefore);
    assert(GroovePuterUndo::undoOwner().kind() == undoKindBefore);
    assert(GroovePuterUndo::undoOwner().committedRevision() == undoRevBefore);
    assert(GroovePuterUndo::undoOwner().hasUndo() == undoHasBefore);
    assert(snapshotTree(root) == filesBefore);
    display.goToPage(WorkflowPages::kGenre);
  }

  // 3) Global Alt+T teleport: works on kGenre when SeqtrakNative is active,
  // ignored on kGenre when GeneralMidi is active, and NOT hijacked on kArrange (SONG).
  profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::GeneralMidi);
  assert(!display.handleEvent(makeKey('t', true)));
  assert(!seqtrak::studio().anyOpen());

  profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
  display.goToPage(WorkflowPages::kArrange);
  assert(display.currentPageIndex() == WorkflowPages::kArrange);
  assert(display.handleEvent(makeKey('t', true)));
  assert(!seqtrak::studio().anyOpen());  // SongPage marker 4 consumed Alt+T.
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("Mark 4:") != std::string::npos);

  // 4) Fn+M (WorkspaceLauncherOverlay): exposes "SEQTRAK" ONLY when SeqtrakNative is active.
  profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::GeneralMidi);
  display.goToPage(WorkflowPages::kGenre);
  assert(display.handleEvent(makeKey('m', false, false, true)));
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("SEQTRAK") == std::string::npos);
  assert(display.handleEvent(makeKey(27)));  // Close launcher.

  profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
  assert(display.handleEvent(makeKey('m', false, false, true)));
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("SEQTRAK") != std::string::npos);
  // Move up once from GENERATE (1) -> PERFORM (0) -> wrap to SEQTRAK (7).
  assert(display.handleEvent(makeScan(GROOVEPUTER_UP)));
  assert(display.handleEvent(makeScan(GROOVEPUTER_UP)));
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("USB SEQTRAK Studio") != std::string::npos);
  assert(gfx.text.find("HUB") != std::string::npos);
  // Right -> MELODY, Right -> DRUMS, Left -> MELODY, Enter launches MELODY.
  assert(display.handleEvent(makeScan(GROOVEPUTER_RIGHT)));
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("MELODY") != std::string::npos);
  assert(display.handleEvent(makeKey('\n')));
  assert(seqtrak::editor().open() && !seqtrak::studio().hubOpen());
  seqtrak::studio().closeAll();
  assert(!seqtrak::studio().anyOpen());

  // 6) SeqtrakBootView persistence, ProjectPage row, and auto-open after splash.
  assert(GroovePuterPlatform::loadCardputerSeqtrakBootView() ==
         GroovePuterPlatform::SeqtrakBootView::Off);
  assert(GroovePuterPlatform::saveCardputerSeqtrakBootView(
      static_cast<GroovePuterPlatform::SeqtrakBootView>(99)));
  assert(GroovePuterPlatform::loadCardputerSeqtrakBootView() ==
         GroovePuterPlatform::SeqtrakBootView::Off);

  {
    ProjectPage proj(gfx, engine, guard);
    proj.onEnter();
    // Tab 3 times to reach section 3 (MIDI), then wrap Up once to SeqtrakBoot.
    for (int i = 0; i < 3; ++i) {
      UIEvent tab = makeKey('\t');
      assert(proj.handleEvent(tab));
    }
    UIEvent up = makeScan(GROOVEPUTER_UP);
    assert(proj.handleEvent(up));

    // When GeneralMidi is selected + active, shows "SEQTRAK ONLY" and refuses change.
    profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::GeneralMidi);
    GroovePuterPlatform::selectCardputerMidiDeviceProfileForNextBoot(
        GroovePuterMidi::MidiDeviceProfile::GeneralMidi);
    gfx.text.clear();
    proj.draw(gfx);
    assert(gfx.text.find("SEQTRAK Boot") != std::string::npos);
    assert(gfx.text.find("SEQTRAK ONLY") != std::string::npos);
    UIEvent right = makeScan(GROOVEPUTER_RIGHT);
    assert(proj.handleEvent(right));
    assert(GroovePuterPlatform::loadCardputerSeqtrakBootView() ==
           GroovePuterPlatform::SeqtrakBootView::Off);

    // Under SeqtrakNative, cycles OFF -> HUB -> MELODY -> DRUMS -> OFF.
    profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
    GroovePuterPlatform::selectCardputerMidiDeviceProfileForNextBoot(
        GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
    assert(proj.handleEvent(right));
    assert(GroovePuterPlatform::loadCardputerSeqtrakBootView() ==
           GroovePuterPlatform::SeqtrakBootView::Hub);
    gfx.text.clear();
    proj.draw(gfx);
    assert(gfx.text.find("HUB") != std::string::npos);

    UIEvent enter = makeKey('\n');
    assert(proj.handleEvent(enter));
    assert(GroovePuterPlatform::loadCardputerSeqtrakBootView() ==
           GroovePuterPlatform::SeqtrakBootView::Melody);
    assert(proj.handleEvent(enter));
    assert(GroovePuterPlatform::loadCardputerSeqtrakBootView() ==
           GroovePuterPlatform::SeqtrakBootView::Drums);
    UIEvent left = makeScan(GROOVEPUTER_LEFT);
    assert(proj.handleEvent(left));
    assert(GroovePuterPlatform::loadCardputerSeqtrakBootView() ==
           GroovePuterPlatform::SeqtrakBootView::Melody);
    assert(proj.handleEvent(left));
    assert(GroovePuterPlatform::loadCardputerSeqtrakBootView() ==
           GroovePuterPlatform::SeqtrakBootView::Hub);
  }

  // Auto-open Hub after splash on fresh MiniAcidDisplay.
  {
    GroovePuterPlatform::saveCardputerSeqtrakBootView(
        GroovePuterPlatform::SeqtrakBootView::Hub);
    MiniAcidDisplay bootDisplay(gfx, engine, keyboard);
    bootDisplay.setAudioGuard(guard);
    // While splash is active, Studio has not auto-opened yet.
    bootDisplay.update();
    assert(!seqtrak::studio().anyOpen());
    bootDisplay.dismissSplash();
    bootDisplay.update();
    assert(seqtrak::studio().hubOpen());
    seqtrak::studio().closeAll();
  }

  // Auto-open Melody after splash on fresh MiniAcidDisplay.
  {
    GroovePuterPlatform::saveCardputerSeqtrakBootView(
        GroovePuterPlatform::SeqtrakBootView::Melody);
    MiniAcidDisplay bootDisplay(gfx, engine, keyboard);
    bootDisplay.setAudioGuard(guard);
    bootDisplay.dismissSplash();
    bootDisplay.update();
    assert(seqtrak::editor().open() && !seqtrak::studio().hubOpen());
    seqtrak::studio().closeAll();
  }

  GroovePuterPlatform::saveCardputerSeqtrakBootView(
      GroovePuterPlatform::SeqtrakBootView::Off);
  std::puts("SEQTRAK studio UI stage 3 PASS");
  return 0;
}
