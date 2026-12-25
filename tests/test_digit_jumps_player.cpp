// Alt/Fn+digit through MiniAcidDisplay::handleEvent. Final table: 1 SYNTH A,
// 2 SYNTH B, 3 DRUMS, 4 HUB OVERVIEW, 5 SONG, 6 PERFORM, 7 TEMPO (the Alt+Y MIDI
// sync overlay, not a page), 8 MIDI PLAYER, 9 GENRE, 0 PROJECT.
// On MIDI PLAYER, plain 1..9 mute tracks outside the file browser (inside it
// they do nothing); Fn/Alt+digit jumps like everywhere else. With the TEMPO
// overlay open, Alt/Fn+digit closes it and jumps (7 only closes). A rename
// typed in the browser owns the digits.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include "src/midi/smf_track_inspector.h"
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

UIEvent alt(char k) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.key = k;
  e.alt = true;
  return e;
}
UIEvent fn(char k) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.key = k;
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
  bool requestLoad(const char*) override { return false; }
  bool togglePlayPause() override { ++toggles; return true; }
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

  // 1. From SYNTH A: every Alt+digit goes where the table says.
  const char* digits = "1234567890";
  for (const char* d = digits; *d; ++d) {
    const char k = *d;
    ui.goToPage(WorkflowPages::kSynthA);
    closeOverlay();
    CHECK(ui.handleEvent(alt(k)));
    const int want = WorkflowPages::directJumpPage(k);
    if (want == WorkflowPages::kTempoOverlayJump) {
      CHECK(overlayOpen());
      CHECK(ui.currentPageIndex() == WorkflowPages::kSynthA);  // TEMPO is not a page
    } else {
      CHECK(!overlayOpen());
      CHECK(ui.currentPageIndex() == want);
    }
  }

  // 2. Fn+7 is TEMPO too, from a page with digit jumps.
  ui.goToPage(WorkflowPages::kSynthA);
  closeOverlay();
  CHECK(ui.handleEvent(fn('7')));
  CHECK(overlayOpen());
  CHECK(ui.currentPageIndex() == WorkflowPages::kSynthA);
  closeOverlay();

  // 3. On MIDI PLAYER, Alt+digit leaves (except 8, which is the player itself,
  //    and 7, which opens TEMPO over the player).
  for (const char* d = digits; *d; ++d) {
    const char k = *d;
    ui.goToPage(WorkflowPages::kPlayer);
    closeOverlay();
    CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    CHECK(ui.handleEvent(alt(k)));
    const int want = WorkflowPages::directJumpPage(k);
    if (want == WorkflowPages::kTempoOverlayJump) {
      CHECK(overlayOpen());
      CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    } else if (want == WorkflowPages::kPlayer) {
      CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    } else {
      CHECK(ui.currentPageIndex() == want);
    }
    closeOverlay();
  }

  // 4. On MIDI PLAYER, Fn+digit jumps like every other page (Fn+8 stays).
  //    Fn+7 opens TEMPO over the player, as on any page.
  for (const char* d = digits; *d; ++d) {
    const char k = *d;
    ui.goToPage(WorkflowPages::kPlayer);
    closeOverlay();
    CHECK(ui.handleEvent(fn(k)));
    const int want = WorkflowPages::directJumpPage(k);
    if (want == WorkflowPages::kTempoOverlayJump) {
      CHECK(overlayOpen());
      CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    } else {
      CHECK(!overlayOpen());
      CHECK(ui.currentPageIndex() == want);
    }
    closeOverlay();
  }
  // Fn+1 on the player is the table entry (SYNTH A), checked explicitly.
  ui.goToPage(WorkflowPages::kPlayer);
  closeOverlay();
  CHECK(ui.handleEvent(fn('1')));
  CHECK(ui.currentPageIndex() == WorkflowPages::kSynthA);

  // 5. Plain digits on MIDI PLAYER. Inside the file browser they are swallowed:
  //    no mute, no jump. Outside it they are track mutes and never jump.
  //    (Without a loaded file no MIDI track exists to toggle, so this checks
  //    only that the page keeps the digit: no page change and no overlay.)
  auto* player = dynamic_cast<SmfPlayerPageBase*>(ui.getPage_(WorkflowPages::kPlayer));
  CHECK(player != nullptr);
  for (const char* d = "1234567890"; *d; ++d) {
    ui.goToPage(WorkflowPages::kPlayer);
    closeOverlay();
    CHECK(player->browserVisible_);
    bool activeBefore[10];
    for (int t = 0; t < 10; ++t) activeBefore[t] = engine.isTrackActive(t);
    UIEvent plain{};
    plain.event_type = GROOVEPUTER_KEY_DOWN;
    plain.key = *d;
    CHECK(ui.handleEvent(plain));
    CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    CHECK(!overlayOpen());
    // No internal track changes state: '1' must not fall through to the global
    // SYN-A mute (a mutant without the browser swallow fails here).
    for (int t = 0; t < 10; ++t) CHECK(engine.isTrackActive(t) == activeBefore[t]);
  }
  for (const char* d = "1234567890"; *d; ++d) {
    ui.goToPage(WorkflowPages::kPlayer);
    player->browserVisible_ = false;  // set after onEnter, which shows the browser when no file is loaded
    closeOverlay();
    UIEvent plain{};
    plain.event_type = GROOVEPUTER_KEY_DOWN;
    plain.key = *d;
    CHECK(ui.handleEvent(plain));
    CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    CHECK(!overlayOpen());
  }
  ui.goToPage(WorkflowPages::kPlayer);
  player->browserVisible_ = true;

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

  // 6. TEMPO open: Fn/Alt+digit closes it and jumps; Fn/Alt+7 only closes.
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
  CHECK(ui.currentPageIndex() == WorkflowPages::kDrums);
  CHECK(engine.projectBpm() == bpmBefore);

  ui.goToPage(WorkflowPages::kSynthA);
  ui.global_midi_sync_overlay_.open();
  CHECK(ui.handleEvent(alt('7')));
  CHECK(!overlayOpen());
  CHECK(ui.currentPageIndex() == WorkflowPages::kSynthA);
  CHECK(engine.projectBpm() == bpmBefore);

  ui.global_midi_sync_overlay_.open();
  CHECK(ui.handleEvent(fn('7')));
  CHECK(!overlayOpen());
  CHECK(ui.currentPageIndex() == WorkflowPages::kSynthA);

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
  CHECK(!player->browserVisible_);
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
  for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
    UI::currentStyle = style;
    smf.bpmX10 = 1225;
    frame();
    CHECK(shows("MIDI PLAYER") && shows("122.5 BPM FILE"));
    CHECK(shows("BAR 19.3 / 48   38%") && shows("A-B 17-24"));
    CHECK(shows("TRK 02/02 MUTE") && !shows("1/16 1BAR"));
    CHECK(shows("SPACE PAUSE") && !shows("REJECT"));
    ++smf.bpmX10;
    frame();
    CHECK(shows("122.6 BPM FILE"));
    key('d');
    frame();
    CHECK(shows("REJECT") && shows("STALL") && shows("D PLAYER"));
    key('d');
  }
  smf.state = SmfPlayerState::Paused;
  smf.loopMode = SmfLoopMode::Off;
  auto& runtime = transportClockRuntime();
  const auto originalClock = runtime.source();
  const bool originalFollow = runtime.externalFollowEnabled();
  const bool originalMute = runtime.followOutputMuted();
  runtime.setSource(TransportClockSource::SeqtrakExternal);
  runtime.setExternalFollowEnabled(true);
  runtime.setFollowOutputMuted(true);
  frame();
  CHECK(shows("OFF  A 17  E END") && shows("GP MUTED") && !shows("SPACE SOUND"));
  smf.state = SmfPlayerState::Playing;
  frame();
  CHECK(shows("SPACE SOUND"));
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
  CHECK(player->browserVisible_);
  for (auto state : {SmfPlayerState::Loading, SmfPlayerState::Error}) {
    smf.state = state;
    frame();
    CHECK(!shows("LOADED") && !shows("Night Shift.mid"));
  }
  smf.state = SmfPlayerState::Playing;
  smf.message[0] = '\0';
  frame();
  CHECK(shows("MIDI FILES") && shows("LOADED") && shows("Night Shift.mid"));
  CHECK(!shows("SPACE PAUSE") && !shows("1/16 1BAR"));
  rename();
  const auto clock = transportClockRuntime().source();
  const auto playing = engine.isPlaying();
  for (const char* p = "1c gh"; *p; ++p) key(*p);
  CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
  CHECK(std::strcmp(files.renameBuffer_, "beat1c gh") == 0);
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

  // Esc closes a panel, then leaves; with no earlier page it opens SONG.
  UIEvent esc{};
  esc.event_type = GROOVEPUTER_KEY_DOWN;
  esc.key = '`';
  esc.scancode = GROOVEPUTER_ESCAPE;
  service.loaded = true;
  ui.goToPage(WorkflowPages::kSynthB);
  ui.goToPage(WorkflowPages::kPlayer);
  player = dynamic_cast<SmfPlayerPage*>(ui.getPage_(WorkflowPages::kPlayer));
  CHECK(player);
  player->browserVisible_ = false;
  const auto structure = [&] { return static_cast<SmfPlayerPage*>(player)->structuralInspectorVisible_; };
  for (char panel : {'u', 'i', 'd', 's'}) {
    key(panel);
    CHECK(structure() || player->muteMixerVisible_ || player->channelInspectorVisible_ || player->performanceVisible_);
    frame();
    CHECK(shows("ESC BACK"));
    CHECK(ui.handleEvent(esc));
    CHECK(!structure() && !player->muteMixerVisible_ && !player->channelInspectorVisible_ && !player->performanceVisible_);
    CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
  }
  frame();
  CHECK(shows("ESC BACK"));
  CHECK(ui.handleEvent(esc));
  CHECK(ui.currentPageIndex() == WorkflowPages::kSynthB);
  ui.goToPage(WorkflowPages::kPlayer);
  ui.previous_page_index_ = WorkflowPages::kPlayer;  // as after power-on
  CHECK(ui.handleEvent(esc));
  CHECK(ui.currentPageIndex() == WorkflowPages::kArrange);
  // The page restores its last view: leave it with the file list open.
  ui.goToPage(WorkflowPages::kPlayer);
  player = dynamic_cast<SmfPlayerPage*>(ui.getPage_(WorkflowPages::kPlayer));
  player->browserVisible_ = true;
  ui.goToPage(WorkflowPages::kSynthB);

  // 10. M/T can be the first command, before the playback task exists.
  service.loaded = false;
  ui.goToPage(WorkflowPages::kPlayer);
  player = dynamic_cast<SmfPlayerPage*>(ui.getPage_(WorkflowPages::kPlayer));
  CHECK(player && player->browserVisible_);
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
  registerSmfPlayerService(nullptr);
  std::puts("digit jumps (table, TEMPO, MIDI PLAYER): PASS");
  return 0;
}
