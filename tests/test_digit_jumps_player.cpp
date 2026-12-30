// Modified digits jump to pages even from MIDI PLAYER or the Alt+Y panel.
// Plain digits still mute MIDI tracks outside the browser. A rename owns
// keyboard input until the user leaves the text field.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include "src/midi/smf_track_inspector.h"
#include "src/platform/cardputer_usb_midi_service.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/midi/smf_track_mute.h"
#include "src/midi/transport_clock_runtime.h"

#define private public
#define protected public
#include "src/dsp/miniacid_engine.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/midi_file_manager.h"
#include "src/ui/pages/project_page.h"
#include "src/ui/pages/smf_player_page.h"
#undef protected
#undef private

#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/input/global_panic.h"
#include "src/input/performance_keyboard.h"
#include "src/input/musical_event_router.h"
#include "src/ui/ui_common.h"
#include "src/ui/workflow_mode.h"

SerialMock Serial;
SDMock SD;

namespace {

class DigitGfx : public IGfx {
 public:
  void begin() override {}
  void clear(IGfxColor) override {}
  void drawPixel(int, int, IGfxColor) override {}
  std::string lastText;
  std::string frameText;
  bool clipped = false;
  void drawText(int x, int y, const char* text) override {
    lastText = text ? text : "";
    frameText += lastText + "\n";
    clipped |= x < 0 || y < 0 || x + textWidth(text) > width() || y + fontHeight() > height();
  }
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
  int textWidth(const char* value) const override { return value ? 6 * std::strlen(value) : 0; }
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

UIEvent keyDown(char k) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.key = k;
  return e;
}
UIEvent alt(char k) {
  UIEvent e = keyDown(k);
  e.alt = true;
  return e;
}
UIEvent fn(char k) {
  UIEvent e = keyDown(k);
  e.meta = true;
  return e;
}

using namespace GroovePuterMidi;

struct TestPlayer : ISmfPlayerService {
  bool loaded{true};
  SmfPlayerSnapshot transport{};
  int toggles{0};
  mutable int snapshots{0};
  const char* failure{nullptr};
  const char* lastStartFailure() const override { return failure; }
  // Commands in the order the player task would see them.
  bool accept{false};
  std::string log;
  bool requestLoad(const char* path) override {
    log += std::string("load ") + path + "\n";
    return accept;
  }
  bool play() override { log += "play\n"; return accept; }
  bool togglePlayPause() override { ++toggles; log += "toggle\n"; return true; }
  bool pause() override { return true; }
  bool restart(SmfPlayerRestartOrigin) override { return true; }
  bool stop() override { return true; }
  bool panic() override { return true; }
  bool seekBars(int) override { return false; }
  bool toggleRouting() override { return false; }
  bool toggleTempoMode() override { return false; }
  bool adjustTempoBpm(int) override { return false; }
  bool resetTempo() override { return false; }
  bool cycleVelocityBoost() override { return false; }
  SmfPlayerSnapshot snapshot() const override {
    ++snapshots;
    SmfPlayerSnapshot s = transport;
    s.state = !loaded ? SmfPlayerState::Unloaded :
              s.state == SmfPlayerState::Unloaded ? SmfPlayerState::Playing : s.state;
    return s;
  }
  SmfChannelInspectorSnapshot channelInspector() const override { return {}; }
};

}  // namespace

int main() {
  SceneStorageSdl storage;
  MiniAcid engine{44100.0f, &storage};
  CHECK(PatternPagingService::setProjectName("digit-jumps"));
  CHECK(PatternPagingService::clearProjectPages());
  engine.init();
  CHECK(engine.saveSceneAs("digit-jumps"));

  DigitGfx gfx;
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay ui(gfx, engine, keyboard);
  AudioGuard guard;
  guard.lock = [](void*) {};
  guard.unlock = [](void*) {};
  guard.context = nullptr;
  ui.setAudioGuard(guard);
  ui.dismissSplash();

  auto overlayOpen = [&]() { return ui.global_midi_sync_overlay_.isVisible(); };
  auto closeOverlay = [&]() {
    if (overlayOpen()) ui.global_midi_sync_overlay_.close();
  };

  // Check actual page identities independently of the jump-table implementation.
  const int pages[] = {
    WorkflowPages::kProject, WorkflowPages::kSynthA, WorkflowPages::kSynthB,
    WorkflowPages::kDx, WorkflowPages::kDrums, WorkflowPages::kPattern, WorkflowPages::kArrange,
    WorkflowPages::kPerform, WorkflowPages::kPlayer, WorkflowPages::kGenre,
  };
  for (const int from : {WorkflowPages::kSynthA, WorkflowPages::kPlayer, WorkflowPages::kDx}) {
    for (char digit = '0'; digit <= '9'; ++digit) {
      for (auto shortcut : {alt, fn}) {
        ui.goToPage(from);
        CHECK(ui.currentPageIndex() == from);
        CHECK(ui.handleEvent(shortcut(digit)));
        CHECK(!overlayOpen());
        CHECK(ui.currentPageIndex() == pages[digit - '0']);
      }
    }
  }

  // The HUB launcher and the bracket cycle agree on B -> DX -> DRUMS.
  ui.goToPage(WorkflowPages::kSynthB);
  CHECK(ui.handleEvent(keyDown(']')));
  CHECK(ui.currentPageIndex() == WorkflowPages::kDx);
  CHECK(ui.handleEvent(keyDown(']')));
  CHECK(ui.currentPageIndex() == WorkflowPages::kDrums);
  CHECK(ui.handleEvent(keyDown('[')));
  CHECK(ui.currentPageIndex() == WorkflowPages::kDx);
  CHECK(ui.handleEvent(keyDown('[')));
  CHECK(ui.currentPageIndex() == WorkflowPages::kSynthB);
  CHECK(ui.handleEvent(fn('m')));
  UIEvent nav{};
  nav.event_type = GROOVEPUTER_KEY_DOWN;
  nav.scancode = GROOVEPUTER_RIGHT;
  CHECK(ui.handleEvent(nav));
  nav.scancode = GROOVEPUTER_NO_SCANCODE;
  nav.key = '\n';
  CHECK(ui.handleEvent(nav));
  CHECK(ui.currentPageIndex() == WorkflowPages::kDx);
  CHECK(ui.handleEvent(fn(']')) && ui.currentPageIndex() == WorkflowPages::kArrange);
  CHECK(ui.handleEvent(fn('[')) && ui.currentPageIndex() == WorkflowPages::kDx);

  CHECK(ui.handleEvent(alt('y')) && overlayOpen());
  CHECK(ui.handleEvent(alt('3')) && !overlayOpen());
  CHECK(ui.currentPageIndex() == WorkflowPages::kDx);
  CHECK(ui.handleEvent(alt('h')) && ui.global_help_overlay_.isVisible());
  gfx.frameText.clear();
  ui.update();
  CHECK(gfx.frameText.find("HELP: DX") != std::string::npos);
  CHECK(ui.handleEvent(alt('h')) && !ui.global_help_overlay_.isVisible());

  // The DX slot address is project-wide. An internal voice's page or slot
  // must never appear in the DX header, even when its route is disconnected.
  auto& dx = engine.sceneManager().currentScene().dx;
  const auto originalSlot = dx.selected;
  dx.selected = 15;
  gfx.frameText.clear();
  ui.update();
  CHECK(gfx.frameText.find("DX\n") != std::string::npos);
  CHECK(gfx.frameText.find("B8  ") != std::string::npos);
  CHECK(gfx.frameText.find("MIDI\n") != std::string::npos);
  dx.selected = originalSlot;

  // The DX MIDI tab must leave the global shortcuts available.
  for (auto shortcut : {alt, fn}) {
    CHECK(ui.handleEvent(shortcut('3')) && ui.dxEditorVisible());
    CHECK(ui.handleEvent(keyDown('\t')));
    gfx.frameText.clear();
    ui.update();
    CHECK(gfx.frameText.find("CUTOFF") != std::string::npos);
    CHECK(gfx.frameText.find("DX MIDI OUT") == std::string::npos);
    CHECK(ui.handleEvent(alt('\t')));
    gfx.frameText.clear();
    ui.update();
    CHECK(gfx.frameText.find("REVERB") != std::string::npos);
    CHECK(ui.handleEvent(keyDown('o')));
    gfx.frameText.clear();
    ui.update();
    CHECK(gfx.frameText.find("DX MIDI OUT") != std::string::npos);
    CHECK(ui.handleEvent(alt('y')) && overlayOpen());
    CHECK(ui.handleEvent(alt('y')) && !overlayOpen());
    CHECK(ui.handleEvent(shortcut('4')) && ui.currentPageIndex() == WorkflowPages::kDrums);
  }

  // Each digit controls one lane. PERC 1 includes Mid Tom and Rim. Repeat and modifier
  // shortcuts must never leak into the project mixer.
  ui.goToPage(WorkflowPages::kPattern);
  auto activeTracks = [&]() {
    unsigned mask = 0;
    for (int track = 0; track <= 10; ++track)
      if (engine.isTrackActive(track)) mask |= 1u << track;
    return mask;
  };
  const auto originalKit = engine.currentDrumEngineName();
  const float volumeBefore = engine.getTrackVolume(VoiceId::SynthA);
  for (const char* kit : {"808", "606", "SP12"}) {
    engine.setDrumEngine(kit);
    CHECK(engine.currentDrumEngineName() == kit);
    const int tracks[] = {0, 1, 10, 2, 3, 9, 4, 5, 6, 7};
    for (int i = 0; i < 10; ++i) {
      auto key = keyDown("1234567890"[i]);
      const auto before = activeTracks();
      const unsigned mask = (1u << tracks[i]) | (i == 8 ? 1u << 8 : 0u);
      const auto after = (before & mask) ? (before & ~mask) : (before | mask);
      CHECK(ui.handleEvent(key) && activeTracks() == after);
      key.repeat = true;
      CHECK(ui.handleEvent(key) && activeTracks() == after);
      key.repeat = false;
      CHECK(ui.handleEvent(key) && activeTracks() == before);
    }
  }
  engine.setDrumEngine(originalKit);
  const auto beforeShortcuts = activeTracks();
  // Neither Fn glyph is a project mute or a DX shortcut.
  for (const char glyph : {'-', '_'}) {
    ui.handleEvent(fn(glyph));
    CHECK(activeTracks() == beforeShortcuts);
  }
  CHECK(ui.currentPageIndex() == WorkflowPages::kPattern && !ui.dxEditorVisible());
  CHECK(engine.getTrackVolume(VoiceId::SynthA) == volumeBefore);
  const auto hubBpmBefore = engine.projectBpm();
  UIEvent minus = keyDown('-');
  minus.ctrl = true;
  CHECK(ui.handleEvent(minus) && activeTracks() == beforeShortcuts);
  CHECK(engine.projectBpm() == hubBpmBefore - 1);
  CHECK(engine.getTrackVolume(VoiceId::SynthA) == volumeBefore);
  minus.key = '=';
  CHECK(ui.handleEvent(minus) && engine.projectBpm() == hubBpmBefore);
  CHECK(ui.handleEvent(keyDown('-')) && activeTracks() == beforeShortcuts);
  CHECK(engine.getTrackVolume(VoiceId::SynthA) < volumeBefore);
  engine.setTrackVolume(VoiceId::SynthA, volumeBefore);
  CHECK(ui.handleEvent(fn('3')) && ui.dxEditorVisible());
  CHECK(ui.handleEvent(alt('3')) && activeTracks() == beforeShortcuts);
  CHECK(ui.handleEvent(keyDown('3')) && activeTracks() == (beforeShortcuts ^ (1u << 10)));
  CHECK(ui.handleEvent(keyDown('3')) && activeTracks() == beforeShortcuts);

  // Plain digits on MIDI PLAYER. Inside the file browser they are swallowed:
  //    no mute, no jump. Outside it they are track mutes and never jump.
  //    (Without a loaded file no MIDI track exists to toggle, so this checks
  //    only that the page keeps the digit: no page change and no overlay.)
  // The page cache may evict PLAYER when navigating through other pages.
  auto currentPlayer = [&]() {
    CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    auto* page = dynamic_cast<SmfPlayerPageBase*>(ui.getPage_(WorkflowPages::kPlayer));
    CHECK(page != nullptr);
    return page;
  };
  for (const char* d = "1234567890"; *d; ++d) {
    ui.goToPage(WorkflowPages::kPlayer);
    closeOverlay();
    CHECK(currentPlayer()->browserVisible_);
    bool activeBefore[11];
    for (int t = 0; t < 11; ++t) activeBefore[t] = engine.isTrackActive(t);
    UIEvent plain{};
    plain.event_type = GROOVEPUTER_KEY_DOWN;
    plain.key = *d;
    CHECK(ui.handleEvent(plain));
    CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    CHECK(!overlayOpen());
    // No internal track changes state: '1' must not fall through to the global
    // SYN-A mute (a mutant without the browser swallow fails here).
    for (int t = 0; t < 11; ++t) CHECK(engine.isTrackActive(t) == activeBefore[t]);
  }
  for (const char* d = "1234567890"; *d; ++d) {
    ui.goToPage(WorkflowPages::kPlayer);
    currentPlayer()->browserVisible_ = false;  // set after onEnter, which shows the browser when no file is loaded
    closeOverlay();
    UIEvent plain{};
    plain.event_type = GROOVEPUTER_KEY_DOWN;
    plain.key = *d;
    CHECK(ui.handleEvent(plain));
    CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    CHECK(!overlayOpen());
  }
  ui.goToPage(WorkflowPages::kPlayer);
  currentPlayer()->browserVisible_ = true;

  // 5b. A rename typed in the browser is text entry: Fn+digit does not jump
  //     (on the page or from over TEMPO) and the name stays as it is.
  auto& files = GroovePuterUi::midiFileManager();
  files.mode_ = GroovePuterUi::MidiFileManager::Mode::Rename;
  std::strcpy(files.renameBuffer_, "abc");
  CHECK(ui.getPage_(WorkflowPages::kPlayer)->capturesTextEntry());
  CHECK(ui.handleEvent(fn('1')));
  CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
  CHECK(std::strcmp(files.renameBuffer_, "abc") == 0);
  CHECK(files.mode() == GroovePuterUi::MidiFileManager::Mode::Rename);
  ui.global_midi_sync_overlay_.open();
  CHECK(ui.handleEvent(fn('3')));
  CHECK(overlayOpen());                       // TEMPO over a name dialog stays open
  CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
  CHECK(std::strcmp(files.renameBuffer_, "abc") == 0);
  closeOverlay();
  files.mode_ = GroovePuterUi::MidiFileManager::Mode::Browse;
  CHECK(!ui.getPage_(WorkflowPages::kPlayer)->capturesTextEntry());

  // TEMPO open: Fn/Alt+digit closes it and jumps, including 7.
  //    The digit must not reach the overlay, so the tempo does not move.
  const float bpmBefore = engine.projectBpm();
  ui.goToPage(WorkflowPages::kSynthA);
  closeOverlay();
  CHECK(ui.handleEvent(alt('Y')));  // Alt+Y opens the overlay from any page
  CHECK(overlayOpen());
  closeOverlay();
  ui.global_midi_sync_overlay_.open();
  CHECK(ui.handleEvent(fn('3')));
  CHECK(!overlayOpen());
  CHECK(ui.currentPageIndex() == WorkflowPages::kDx);
  CHECK(engine.projectBpm() == bpmBefore);

  ui.goToPage(WorkflowPages::kSynthA);
  ui.global_midi_sync_overlay_.open();
  CHECK(ui.handleEvent(alt('7')));
  CHECK(!overlayOpen());
  CHECK(ui.currentPageIndex() == WorkflowPages::kPerform);
  CHECK(engine.projectBpm() == bpmBefore);

  ui.global_midi_sync_overlay_.open();
  CHECK(ui.handleEvent(fn('7')));
  CHECK(!overlayOpen());
  CHECK(ui.currentPageIndex() == WorkflowPages::kPerform);

  ui.goToPage(WorkflowPages::kSynthA);
  ui.global_midi_sync_overlay_.open();
  CHECK(ui.handleEvent(alt('8')));
  CHECK(!overlayOpen());
  CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);

  // Plain arrows still change the overlay's tempo (unchanged overlay keys).
  ui.goToPage(WorkflowPages::kSynthA);
  ui.global_midi_sync_overlay_.open();
  UIEvent right{};
  right.event_type = GROOVEPUTER_KEY_DOWN;
  right.scancode = GROOVEPUTER_RIGHT;
  CHECK(ui.handleEvent(right));
  CHECK(overlayOpen());
  closeOverlay();

  // 7. A loaded file has a silent metadata track and one audible track.
  TestPlayer service;
  registerSmfPlayerService(&service);
  const auto generation = smfBeginSessionOpen();
  smfTrackInspectorState().reset(2);
  smfTrackMuteState().reset(2);
  SmfEvent on{};
  on.kind = SmfEventKind::NoteOn;
  smfTrackInspectorState().observe(1, on);
  CHECK(smfCompleteSessionOpen(generation));
  ui.goToPage(WorkflowPages::kPlayer);
  CHECK(!currentPlayer()->browserVisible_);
  auto key = [&](char ch) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = ch;
    CHECK(ui.handleEvent(e));
  };
  bool active[10];
  for (int i = 0; i < 10; ++i) active[i] = engine.isTrackActive(i);
  const int snapshots = service.snapshots;
  key('1');
  CHECK(smfTrackMuteState().snapshot().mutedMask == 2u);
  key('0');
  CHECK(smfTrackMuteState().snapshot().mutedMask == 2u);
  for (int i = 0; i < 10; ++i) CHECK(engine.isTrackActive(i) == active[i]);
  CHECK(service.snapshots == snapshots);

  // The file can have its own tempo, independent of the project underneath.
  // Fractional changes must invalidate the cached header even within one BPM.
  auto frame = [&]() {
    gfx.frameText.clear();
    gfx.clipped = false;
    ui.update();
    CHECK(!gfx.clipped);
  };
  auto shows = [&](const char* s) { return gfx.frameText.find(s) != std::string::npos; };
  auto checkHealthRows = [&]() {
    struct HealthGfx : DigitGfx {
      int nextY = Layout::CONTENT.y;
      void drawText(int x, int y, const char* text) override {
        DigitGfx::drawText(x, y, text);
        CHECK(y >= nextY);
        nextY = y + fontHeight();
        CHECK(nextY <= Layout::PERFORMANCE_HUD.y);
      }
    } health;
    currentPlayer()->drawPerformance(health);
    CHECK(!health.clipped);
  };
  auto& smf = service.transport;
  std::strcpy(smf.filename, "Night Shift.mid");
  smf.bpmX10 = 1225;
  smf.loopMode = SmfLoopMode::Section;
  smf.loopStartBar = 17;
  smf.loopEndBar = 24;
  smf.velocityBoost = 10;
  smf.bar = 19;
  smf.beat = 3;
  smf.totalBars = 48;
  smf.currentTick = 3700;
  smf.endTick = 9600;
  CardputerUsbMidiStatusSnapshot status{};
  CHECK(std::strcmp(status.dinStatus(), "OFF") == 0);
  status.dinOutputEnabled = true;
  CHECK(std::strcmp(status.dinStatus(), "WAIT") == 0);
  status.dinOpen = true;
  CHECK(std::strcmp(status.dinStatus(), "OPEN") == 0);
  status.dinOutputEnabled = false;
  CHECK(std::strcmp(status.dinStatus(), "OFF") == 0);
  const auto previousProfile = midiDeviceProfileRuntime().profile();
  midiDeviceProfileRuntime().applyProfile(MidiDeviceProfile::Reaper);
  for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
    UI::currentStyle = style;
    smf.bpmX10 = 1225;
    frame();
    CHECK(shows("MIDI PLAYER") && shows("122.5 BPM FILE"));
    CHECK(shows("BAR 19.3 / 48   38%") && shows("A-B 17-24"));
    // The number is the key that mutes the track, not its place in the file.
    CHECK(shows("TRK 1/1 MUTE") && !shows("1/16 1BAR"));
    CHECK(shows("NO MIDI OUT: CONNECT USB") && shows("H ROUTES"));
    CHECK(shows("SPC PAUSE") && !shows("REJECT"));
    ++smf.bpmX10;
    frame();
    CHECK(shows("122.6 BPM FILE"));
    key('d');
    frame();
    CHECK(shows("REJECT") && shows("STALL") && shows("D PLAYER"));
    CHECK(shows("REAPER  CLK INT") && shows("DIN OFF") && !shows("CONNECTED"));
    CHECK(shows("USB TX 0  RX 0") && shows("QMIN") && shows("SCHED"));
    key('d');
  }
  midiDeviceProfileRuntime().applyProfile(previousProfile);
  smf.state = SmfPlayerState::Paused;
  smf.loopMode = SmfLoopMode::Off;
  auto& runtime = transportClockRuntime();
  const auto originalClock = runtime.source();
  const bool originalFollow = runtime.externalFollowEnabled();
  const bool originalMute = runtime.followOutputMuted();
  runtime.setSource(TransportClockSource::GroovePuterInternal);
  runtime.setExternalFollowEnabled(true);
  smf.tempoMode = SmfTempoMode::Project;
  auto& endpoint = simulatedCardputerUsbMidiStatus();
  endpoint.registered = endpoint.mounted = true;
  endpoint.externalRxOtherPortIgnored = UINT32_MAX;
  smf.performance.trackCount = 32;
  smf.performance.cacheBytesPerTrack = 128;
  smf.performance.maxScheduleMicros = UINT32_MAX;
  smf.performance.lookaheadMs = UINT16_MAX;
  for (auto source : {TransportClockSource::UsbExternal, TransportClockSource::DinExternal}) {
    const bool usb = source == TransportClockSource::UsbExternal;
    key('c');
    CHECK(runtime.source() == source);
    smf.state = SmfPlayerState::Paused;
    runtime.setFollowOutputMuted(false);
    key('d');
    frame();
    CHECK(shows(usb ? "CLK USB WAIT" : "CLK DIN WAIT"));
    CHECK(shows("SCHED") && shows("AHEAD") && shows("QMIN"));
    CHECK(shows("OTHER PORT IGNORED 4294967295") && shows("32 TRK  128 B/TRK  PROJECT"));
    CHECK(shows("MAX 4294967295 US  AHEAD 65535 MS"));
    checkHealthRows();
    key('d');
    frame();
    CHECK(shows(usb ? "USB MASTER: WAIT" : "DIN MASTER: WAIT"));
    CHECK(shows("SPC ARM") && !shows("G START"));
    const float bpm = engine.projectBpm();
    // The audio block may still report the last followed tempo when G turns
    // FOLLOW off. The first local nudge must start at the saved project BPM.
    engine.setExternalClockBpm(50.0f);
    CHECK(engine.bpm() == 50.0f && engine.projectBpm() == bpm && bpm != 50.0f);
    UIEvent up{};
    up.event_type = GROOVEPUTER_KEY_DOWN;
    up.scancode = GROOVEPUTER_UP;
    CHECK(ui.handleEvent(up) && engine.projectBpm() == bpm && engine.bpm() == 50.0f);
    const bool playing = engine.isPlaying();
    key('g');
    CHECK(!runtime.externalFollowEnabled() && engine.isPlaying() == playing);
    frame();
    CHECK(shows(usb ? "USB MASTER: FOLLOW OFF" : "DIN MASTER: FOLLOW OFF"));
    CHECK(shows("G FOLLOW"));
    CHECK(ui.handleEvent(up) && engine.projectBpm() == bpm + 1.0f);
    UIEvent down = up;
    down.scancode = GROOVEPUTER_DOWN;
    CHECK(ui.handleEvent(down) && engine.projectBpm() == bpm);
    key('g');
    CHECK(runtime.externalFollowEnabled() && engine.isPlaying() == playing);
    for (auto mode : {SmfTempoMode::Original, SmfTempoMode::Project}) {
      smf.tempoMode = mode;
      runtime.setFollowOutputMuted(false);
      smf.state = SmfPlayerState::Playing;
      key(' ');
      CHECK(runtime.followOutputMuted() && service.toggles == 0);
      frame();
      CHECK(shows("SPC SOUND"));
      smf.state = SmfPlayerState::Paused;
      frame();
      CHECK(shows("OFF  A 17  E END") && shows("GP MUTED") && !shows("SPC SOUND"));
    }
  }
  key('c');
  CHECK(runtime.source() == TransportClockSource::GroovePuterInternal);
  smf.tempoMode = SmfTempoMode::Original;
  endpoint = {};
  runtime.setSource(originalClock);
  runtime.setExternalFollowEnabled(originalFollow);
  runtime.setFollowOutputMuted(originalMute);
  smf.state = SmfPlayerState::Error;
  std::strcpy(smf.message, "Cannot open MIDI");
  frame();
  CHECK(shows("Cannot open MIDI") && !shows("Night Shift.mid") && !shows("BAR 19"));

  // 8. While typing, even a loaded player must leave transport, clock and HUB alone.
  using Manager = GroovePuterUi::MidiFileManager;
  auto rename = [&]() {
    files.entryCount_ = files.windowCount_ = 1;
    files.windowStart_ = files.selection_ = 0;
    files.workspace_.entries[0].kind = Manager::EntryKind::MidiFile;
    std::strcpy(files.workspace_.entries[0].name, "beat.mid");
    key('r');
    CHECK(files.mode() == Manager::Mode::Rename);
  };
  key('b');
  CHECK(currentPlayer()->browserVisible_);
  for (auto state : {SmfPlayerState::Loading, SmfPlayerState::Error}) {
    smf.state = state;
    frame();
    CHECK(!shows("LOADED") && !shows("Night Shift.mid"));
  }
  smf.state = SmfPlayerState::Playing;
  smf.message[0] = '\0';
  frame();
  CHECK(shows("MIDI FILES") && shows("LOADED") && shows("Night Shift.mid"));
  CHECK(!shows("SPC PAUSE") && !shows("1/16 1BAR"));
  rename();
  const auto clock = transportClockRuntime().source();
  const auto playing = engine.isPlaying();
  for (const char* p = "1c ghd"; *p; ++p) key(*p);
  CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
  CHECK(std::strcmp(files.renameBuffer_, "beat1c ghd") == 0);
  CHECK(transportClockRuntime().source() == clock);
  CHECK(service.toggles == 0 && engine.isPlaying() == playing);
  files.cancelOperation();
  files.mode_ = Manager::Mode::ConfirmDelete;
  key(' ');
  key('c');
  key('h');
  CHECK(ui.handleEvent(fn(' ')));
  CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
  CHECK(files.mode() == Manager::Mode::ConfirmDelete);
  CHECK(transportClockRuntime().source() == clock);
  CHECK(service.toggles == 0 && engine.isPlaying() == playing);
  key('\b');
  CHECK(files.mode() == Manager::Mode::Browse);

  // 9. The same file manager also opens from PROJECT > IMPORT MIDI.
  ui.goToPage(WorkflowPages::kProject);
  auto* project = dynamic_cast<ProjectPage*>(ui.getPage_(WorkflowPages::kProject));
  CHECK(project);
  project->openImportMidiDialog();
  rename();
  key('\t');
  CHECK(project->capturesTextEntry());
  for (bool tempo : {false, true}) {
    if (tempo) ui.global_midi_sync_overlay_.open();
    CHECK(ui.handleEvent(fn('1')));
    CHECK(ui.handleEvent(alt('2')));
    CHECK(overlayOpen() == tempo);
    CHECK(ui.currentPageIndex() == WorkflowPages::kProject);
    CHECK(std::strcmp(files.renameBuffer_, "beat") == 0);
    closeOverlay();
  }
  files.cancelOperation();
  CHECK(!project->capturesTextEntry());

  // 10. M/T can be the first command, before the playback task exists.
  service.loaded = false;
  ui.goToPage(WorkflowPages::kPlayer);
  CHECK(currentPlayer()->browserVisible_);
  for (char command : {'m', 't'}) {
    service.failure = "SMF memory unavailable";
    key(command);
    UI::drawToast(gfx);
    CHECK(gfx.lastText == service.failure);
    service.failure = nullptr;
    key(command);
    UI::drawToast(gfx);
    CHECK(gfx.lastText == "MIDI PLAYER BUSY");
  }

  // 11. Enter on a file plays it: the load, then its own Play behind it.
  auto toast = [&]() { UI::drawToast(gfx); return gfx.lastText; };
  auto selectFile = [&](const char* name) {
    files.entryCount_ = files.windowCount_ = 1;
    files.windowStart_ = files.selection_ = 0;
    files.workspace_.entries[0].kind = Manager::EntryKind::MidiFile;
    std::strcpy(files.workspace_.entries[0].name, name);
  };
  runtime.setSource(TransportClockSource::GroovePuterInternal);
  service.accept = true;
  smf.tempoMode = SmfTempoMode::Original;
  smf.message[0] = '\0';
  for (char start : {'\n', ' '}) {
    service.loaded = false;
    ui.goToPage(WorkflowPages::kSynthA);
    ui.goToPage(WorkflowPages::kPlayer);
    if (!currentPlayer()->browserVisible_) key('b');
    selectFile("beat.mid");
    service.log.clear();
    key(start);
    CHECK(service.log == "load " GROOVEPUTER_DATA_ROOT "/midi/beat.mid\nplay\n");
    CHECK(!currentPlayer()->browserVisible_);
    CHECK(toast() == "NO MIDI OUT: CONNECT USB");
  }
  // Space during the load is kept, and a second one does not take it back.
  service.loaded = true;
  smf.state = SmfPlayerState::Loading;
  service.log.clear();
  key(' ');
  key(' ');
  CHECK(service.log == "play\nplay\n" && toast() == "LOADING / WILL PLAY");
  // The audio task may finish starting between the key press and the command.
  smf.state = SmfPlayerState::Stopped;
  std::strcpy(smf.message, kSmfStarting);
  service.log.clear();
  key(' ');
  key('\n');
  CHECK(service.log == "play\nplay\n");
  smf.message[0] = '\0';
  // A file driven by a stopped project cannot start: load only and say what is next.
  engine.stop();
  service.loaded = false;
  smf.tempoMode = SmfTempoMode::Project;
  ui.goToPage(WorkflowPages::kSynthA);
  ui.goToPage(WorkflowPages::kPlayer);
  if (!currentPlayer()->browserVisible_) key('b');
  selectFile("beat.mid");
  service.log.clear();
  key('\n');
  CHECK(service.log == "load " GROOVEPUTER_DATA_ROOT "/midi/beat.mid\n" && toast() == "LOADING / G THEN SPACE");
  smf.tempoMode = SmfTempoMode::Original;

  // On the player screen Enter plays too. It never pauses or opens the files.
  service.loaded = true;
  smf.state = SmfPlayerState::Stopped;
  service.log.clear();
  key('\n');
  CHECK(service.log == "play\n");
  smf.state = SmfPlayerState::Playing;
  key('\n');
  CHECK(service.log == "play\n" && !currentPlayer()->browserVisible_);

  key(' ');
  CHECK(service.log == "play\ntoggle\n");

  // The status line names the reason for silence, the most serious one first.
  smf.tempoScalePermille = 1000;
  endpoint = {};
  auto status_is = [&](const char* text) { frame(); return shows(text); };
  endpoint.dinOutputEnabled = true;
  CHECK(status_is("NO MIDI OUT: CONNECT USB OR DIN"));
  endpoint.dinOpen = true;
  CHECK(status_is("NO USB. SOUND ONLY ON DIN") && shows("USB WAIT"));
  smf.state = SmfPlayerState::Stopped;
  key(' ');
  CHECK(toast() == "NO USB. SOUND ONLY ON DIN");
  UI::showToast("", 0);
  endpoint.usbOutputEnabled = false;
  CHECK(status_is("DIN OPEN") && !shows("NO USB"));
  endpoint.dinOpen = false;
  CHECK(status_is("NO MIDI OUT: DIN PORT CLOSED"));
  endpoint = {};
  endpoint.registered = endpoint.mounted = true;
  CHECK(status_is("USB READY") && !shows("NO MIDI OUT") && !shows("NO OUTPUT"));
  // The active External MIDI switch overrides even physically open ports.
  const auto enabledProfile = midiDeviceProfileRuntime().settings();
  auto disabledProfile = enabledProfile;
  disabledProfile.enabled = false;
  midiDeviceProfileRuntime().initialize(disabledProfile);
  CHECK(status_is("NO MIDI OUT: EXTERNAL MIDI OFF") && !shows("USB READY"));
  key(' ');
  CHECK(toast() == "NO MIDI OUT: EXTERNAL MIDI OFF");
  smf.tempoMode = SmfTempoMode::Project;
  service.log.clear();
  key(' ');
  CHECK(service.log.empty() && toast() == "NO MIDI OUT: EXTERNAL MIDI OFF");
  smf.tempoMode = SmfTempoMode::Original;
  smf.state = SmfPlayerState::Loading;
  key(' ');
  CHECK(service.log == "play\n" && toast() == "NO MIDI OUT: EXTERNAL MIDI OFF");
  smf.state = SmfPlayerState::Stopped;
  UI::showToast("", 0);
  endpoint.dinOutputEnabled = endpoint.dinOpen = true;
  CHECK(status_is("NO MIDI OUT: EXTERNAL MIDI OFF") && !shows("USB+DIN"));
  endpoint.usbOutputEnabled = false;
  CHECK(status_is("NO MIDI OUT: EXTERNAL MIDI OFF") && !shows("DIN OPEN"));
  endpoint.usbOutputEnabled = true;
  endpoint.dinOutputEnabled = endpoint.dinOpen = false;
  midiDeviceProfileRuntime().initialize(enabledProfile);
  CHECK(status_is("USB READY") && !shows("NO MIDI OUT"));
  endpoint.suspended = true;
  CHECK(status_is("NO MIDI OUT: USB ASLEEP"));
  endpoint.suspended = false;
  endpoint.stalled = true;
  CHECK(status_is("NO MIDI OUT: USB NOT READING"));
  endpoint.stalled = false;
  std::strcpy(smf.message, kSmfStarting);
  CHECK(status_is("STARTING..."));
  std::strcpy(smf.message, kSmfRoutesMissing);
  CHECK(status_is("NO TRACK ROUTES - LOAD AGAIN"));
  smf.message[0] = '\0';

  // SEQTRAK has no output for source channel 6: the notes would just vanish.
  const auto routed = smfBeginSessionOpen();
  smfTrackInspectorState().reset(12);
  smfTrackMuteState().reset(12);
  for (uint16_t track = 0; track < 12; ++track) {
    on.channel = track == 0 ? 0 : 5;
    smfTrackInspectorState().observe(track, on);
  }
  CHECK(smfCompleteSessionOpen(routed));
  for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
    UI::currentStyle = style;
    smf.rawRouting = false;
    CHECK(status_is("11 OF 12 TRACKS: NO OUTPUT") && shows("USB READY") && shows("+3"));
    smf.rawRouting = true;
    CHECK(status_is("T USE PROJECT BPM") && !shows("NO OUTPUT") && shows("M RAW"));
    smf.rawRouting = false;
    key('u');
    CHECK(status_is("MIDI TRACKS") && shows("SYN1") && shows("OFF") && shows("LOADED"));
    key('u');
    key('i');
    CHECK(status_is("MIDI CHANNELS"));
    key('i');
    key('s');
    CHECK(status_is("MIDI STRUCTURE"));
    key('s');
  }
  // One track with several channels can lose only some of them.
  const auto merged = smfBeginSessionOpen();
  smfTrackInspectorState().reset(1);
  smfTrackMuteState().reset(1);
  for (uint8_t channel : {0, 5}) {
    on.channel = channel;
    smfTrackInspectorState().observe(0, on);
  }
  CHECK(smfCompleteSessionOpen(merged));
  CHECK(status_is("SOME CHANNELS: NO OUTPUT"));

  // CH1 only sets a program. The notes are all on unrouted CH6.
  const auto programOnly = smfBeginSessionOpen();
  smfTrackInspectorState().reset(1);
  smfTrackMuteState().reset(1);
  on.kind = SmfEventKind::ProgramChange;
  on.channel = 0;
  smfTrackInspectorState().observe(0, on);
  on.kind = SmfEventKind::NoteOn;
  on.channel = 5;
  smfTrackInspectorState().observe(0, on);
  CHECK(smfCompleteSessionOpen(programOnly));
  CHECK(status_is("1 OF 1 TRACKS: NO OUTPUT") && !shows("SOME CHANNELS"));
  key('u');
  CHECK(status_is("MIDI TRACKS") && shows("OFF"));
  key('u');
  key('b');
  smf = {};
  endpoint = {};
  runtime.setSource(originalClock);

  registerSmfPlayerService(nullptr);
  // Setup diagnostics must work even without a card or a loaded SMF.
  ui.goToPage(WorkflowPages::kProject);
  CHECK(ui.handleEvent(alt('p')));
  CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
  frame();
  CHECK(shows("D HEALTH"));
  key('d');
  frame();
  CHECK(shows("D FILES") && shows("DIN OFF") && shows("USB TX 0  RX 0"));
  CHECK(shows("USB WAIT") && shows("1 RECONNECT CABLE"));
  CHECK(shows("2 PROJECT > MIDI > MIDI OUT") && shows("3 ALT+SPACE PANIC"));
  CHECK(!shows("SCHED") && !shows("CONNECTED"));

  endpoint.registered = endpoint.started = endpoint.mounted = true;
  endpoint.dinOutputEnabled = endpoint.dinOpen = true;
  endpoint.txAccepted = UINT32_MAX;
  endpoint.rxPackets = UINT32_MAX - 1;
  endpoint.txRejected = 35;
  endpoint.txRejectedEndpointBusy = 12;
  endpoint.txRejectedEndpointStalled = 23;
  endpoint.queuedSmfEvents = 17;
  endpoint.externalRxOtherPortIgnored = 47;
  midiDeviceProfileRuntime().applyProfile(MidiDeviceProfile::Reaper);
  runtime.setSource(TransportClockSource::DinExternal);
  runtime.setExternalFollowEnabled(true);
  frame();
  CHECK(shows("REAPER  CLK DIN WAIT") && shows("USB READY M1  DIN OPEN  Q17"));
  CHECK(shows("USB TX 4294967295  RX 4294967294"));
  CHECK(shows("REJECT 35") && shows("BUSY 12  STALL 23"));
  CHECK(shows("OTHER PORT IGNORED 47"));
  checkHealthRows();
  CHECK(shows("DIN OPEN = LOCAL PORT ONLY") && !shows("CONNECTED"));
  const auto reaperProfile = midiDeviceProfileRuntime().settings();
  midiDeviceProfileRuntime().initialize(disabledProfile);
  CHECK(status_is("NO MIDI OUT: EXTERNAL MIDI OFF") && !shows("USB READY") && !shows("DIN OPEN"));
  CHECK(shows("INT + MIDI") && shows("REBOOT"));
  checkHealthRows();
  midiDeviceProfileRuntime().initialize(reaperProfile);
  endpoint.suspended = true;
  frame();
  CHECK(shows("USB SLEEP"));
  endpoint.suspended = false;
  endpoint.stalled = true;
  frame();
  CHECK(shows("USB BLOCKED"));
  endpoint.usbOutputEnabled = false;
  endpoint.dinOpen = false;
  frame();
  CHECK(shows("USB OFF M1  DIN WAIT") && !shows("CONNECTED"));
  endpoint = {};

  // The advertised shortcut must reach the dispatcher even over Health and
  // its Help overlay. Plain Space stops or mutes without a global panic.
  MidiIoState io;
  MidiInputQueue input;
  MidiInputDispatcher dispatcher(router, io);
  CHECK(!GlobalPanic::drain(input, dispatcher));
  runtime.setFollowOutputMuted(false);
  CHECK(ui.handleEvent(alt(' ')));
  CHECK(GlobalPanic::drain(input, dispatcher) && !GlobalPanic::drain(input, dispatcher));
  CHECK(runtime.followOutputMuted());
  CHECK(ui.handleEvent(alt('h')) && ui.global_help_overlay_.isVisible());
  key(' ');
  CHECK(!GlobalPanic::drain(input, dispatcher));
  CHECK(ui.handleEvent(alt(' ')));
  CHECK(GlobalPanic::drain(input, dispatcher) && !GlobalPanic::drain(input, dispatcher));
  CHECK(ui.handleEvent(alt('h')) && !ui.global_help_overlay_.isVisible());
  runtime.setFollowOutputMuted(originalMute);
  runtime.setSource(originalClock);
  runtime.setExternalFollowEnabled(originalFollow);
  midiDeviceProfileRuntime().applyProfile(previousProfile);
  key('x');
  CHECK(files.mode() == Manager::Mode::Browse);
  key('d');
  frame();
  CHECK(shows("MIDI FILES") && !shows("QMIN"));

  ui.goToPage(WorkflowPages::kSynthA);
  runtime.setSource(TransportClockSource::GroovePuterInternal);
  engine.start();
  CHECK(engine.isPlaying());
  key(' ');
  CHECK(!engine.isPlaying() && !GlobalPanic::drain(input, dispatcher));
  runtime.setSource(originalClock);
  std::puts("digit jumps (table, TEMPO, MIDI PLAYER): PASS");
  return 0;
}
