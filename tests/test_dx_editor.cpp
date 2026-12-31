#include "legacy_generation_fixture.h"
#include <cassert>
#include <cstdlib>
#include <cstring>
#include "src/audio/drum_worker.h"
#include "tests/seqtrak_ui_screen.h"
#include "src/input/musical_event_router.h"
#include "src/input/performance_keyboard.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/midi/clock_diagnostics.h"
#include "src/midi/pattern_route_view.h"
#include "src/midi/midi_out_destination.h"
#include "src/platform/cardputer_usb_midi_service.h"
#include "src/platform/cardputer_usb_role_runtime.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/ui_common.h"
#include "src/ui/arrangement_style.h"
#include "src/ui/screen_geometry.h"
#include "src/ui/workflow_mode.h"

SerialMock Serial;
SDMock SD;

int main() {
#ifdef GROOVEPUTER_DUAL_HOST
  DrumWorker worker;
  assert(worker.begin());
#endif
  MiniAcid e(SAMPLE_RATE,nullptr);
  e.init();
  e.setSongMode(false);
  Screen screen;
  screen.begin();
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay ui(screen,e,keyboard);
  ui.dismissSplash();
  ui.goToPage(WorkflowPages::kPattern);
  auto& scene=e.sceneManager().currentScene();
  auto& dx=scene.dx;
  GroovePuterMidi::PatternRouteView routes{};
  auto press=[&](char key,bool fn=false,bool ctrl=false,KeyScanCode code=KeyScanCode{},bool alt=false){
    UIEvent ev{};
    ev.event_type=GROOVEPUTER_KEY_DOWN;
    ev.key=key; ev.meta=fn; ev.ctrl=ctrl; ev.scancode=code; ev.alt=alt;
    if (!ui.handleEvent(ev)) {
      std::fprintf(stderr,"DX key %d fn %d ctrl %d alt %d was not handled\n",key,fn,ctrl,alt);
      std::abort();
    }
  };
  auto alt = [&](char key) { press(key,false,false,KeyScanCode{},true); };
  auto openMidi = [&]() {
    press('3',true);
    assert(ui.dxEditorVisible());
    alt('\t');
    press('o');
  };
  auto capture=[&](const char* name,const char* label){
    UI::showToast("",0);
    screen.text.clear();
    ui.update();
    if (screen.text.find(label) == std::string::npos) {
      std::fprintf(stderr,"Missing %s in %s\n%s\n",label,name,screen.text.c_str());
      std::abort();
    }
    if(auto* path=std::getenv("GP_DX_SCREEN")) screen.capture(std::string(path)+"/"+name+".bmp");
  };
  auto output=[&](const char* name,const char* route,const char* usb,const char* din,
                  const char* next=nullptr) {
    capture(name,route);
    auto shows=[&](const char* line) {
      return screen.text.find(std::string("\n")+line+"\n")!=std::string::npos;
    };
    assert(shows(usb) && shows(din));
    assert(next ? shows(next) : screen.text.find("\nNEXT ")==std::string::npos);
  };
  // A local UART can be open even with no DX binding. A missing USB host
  // must not prevent any of the editor and undo operations below.
  auto& ports=simulatedCardputerUsbMidiStatus();
  ports.registered=ports.started=true;
  ports.dinOutputEnabled=ports.dinOpen=true;
  // Before the hardware route snapshot is published, SDL uses the applied
  // settings. Both a disabled output and an unsupported profile are editable.
  using namespace GroovePuterMidi;
  for (auto profile : {MidiDeviceProfile::SeqtrakNative, MidiDeviceProfile::Reaper,
                       MidiDeviceProfile::GeneralMidi}) {
    auto settings = makeDefaultMidiOutputSettings(profile);
    settings.enabled = profile == MidiDeviceProfile::GeneralMidi;
    midiDeviceProfileRuntime().initialize(settings);
    openMidi();
    capture("offline",settings.enabled ? "NO ROUTE" : "MIDI OFF");
    press(27); press(27);  // ports -> controls -> notes
    press('5',true);
  }
  midiDeviceProfileRuntime().initialize(makeDefaultMidiOutputSettings(MidiDeviceProfile::SeqtrakNative));
  publishPatternRouteView(routes);
  UI::currentStyle=VisualStyle::MINIMAL;
  capture("hub","FN+3 DX");
  const auto drums=scene.drumBanks[0];
  const auto active=e.liveControlActiveMask();
  const auto volume=e.getTrackVolume(VoiceId::SynthA);
  press('3'); assert(dx.muted && (active ^ 1024)==e.liveControlActiveMask());
  assert(e.getTrackVolume(VoiceId::SynthA)==volume);
  press('-');
  assert(dx.muted && e.getTrackVolume(VoiceId::SynthA)<volume);
  screen.text.clear();
  screen.fills.clear();
  UI::drawMutesOverlay(screen,e);
  assert(screen.text=="1\n2\n3\n4\n5\n6\n7\n8\n9\n0\n");
  assert(!screen.fills.empty() && screen.fills.back().w==6 && screen.fills.back().h==1);
  assert(screen.fills.back().x == Layout::PERFORMANCE_MUTE_X + 18);
  const auto bpm=e.projectBpm();
  const auto reducedVolume=e.getTrackVolume(VoiceId::SynthA);
  press('-',false,true); assert(e.projectBpm()==bpm-1);
  press('=',false,true); assert(e.projectBpm()==bpm);
  alt('-'); assert(e.projectBpm()==bpm-5);
  alt('+'); assert(e.projectBpm()==bpm);
  assert(e.getTrackVolume(VoiceId::SynthA)==reducedVolume);
  press('='); assert(e.getTrackVolume(VoiceId::SynthA)==volume);
  press('3'); assert(!dx.muted);
  e.setTrackMuted(6,true);
  press('9'); assert(!e.isTrackActive(6) && !e.isTrackActive(8));
  press('9'); assert(!e.isTrackActive(6) && e.isTrackActive(8));
  e.setTrackMuted(6,false);
  press('6'); assert(!e.isTrackActive(9)); press('6');
  press('0'); assert(!e.isTrackActive(7)); press('0');
  auto up=[&]() { press(0,false,false,GROOVEPUTER_UP); };
  auto down=[&]() { press(0,false,false,GROOVEPUTER_DOWN); };
  down(); down();
  capture("hub-dx","3DX");
  press('\r'); assert(ui.dxEditorVisible());
  press('5',true); assert(!ui.dxEditorVisible());
  up(); up(); up(); up();
  capture("hub-percussion","9PR1");
  assert(screen.text.find("0PR2")!=std::string::npos);
  auto& pattern=e.sceneManager().editCurrentDrumPattern();
  const auto original=pattern;
  auto& mid=pattern.voices[4].steps[0];
  auto& rim=pattern.voices[6].steps[0];
  auto& high=pattern.voices[5].steps[0];
  mid.hit=false; rim.hit=true;
  mid.setPrefersRim(false);
  press('x'); assert(!mid.hit && !rim.hit);
  press('x'); assert(!mid.hit && rim.hit);
  press('\b'); press('x'); assert(!mid.hit && rim.hit);
  const auto kit = e.currentDrumEngineName();
  e.setDrumEngine("KPR77");
  press('x'); assert(!mid.hit && !rim.hit);
  press('x'); assert(mid.hit && !rim.hit);  // empty KPR-77 cells never select a silent Rim
  e.setDrumEngine(kit);
  rim.hit=true;
  high.hit=true;
  high.setCymbal(true);
  high.probability=37;
  capture("hub-layered","9PR1");
  press('x'); press('a'); press('\b');
  assert(mid.hit && rim.hit);
  press('c',false,true);
  high.setCymbal(false); high.probability=100;
  press('v',false,true);
  assert(high.isCymbal() && high.probability==37);
  alt('\b'); assert(!mid.hit && !rim.hit && high.hit);
  pattern=original;
  down(); down();
  const auto a = scene.synthABanks[0];
  const auto b = scene.synthBBanks[0];
  press('3',true);
  assert(ui.dxEditorVisible());
  capture("steps","MIDI ONLY  NO ROUTE");
  UI::currentStyle = VisualStyle::RETRO_CLASSIC;
  const auto palette = UI::arrangementStyle();
  assert(palette.track(GroovePuterUi::projectMuteTrack('3')).color24()==RetroTheme::DX_PURPLE);
  assert(palette.synth(2).color24()!=palette.track(GroovePuterUi::projectMuteTrack('4')).color24());
  press('\t');
  capture("knobs","OFF  ALT+O");
  for (const char* label : {"CUTOFF", "RESO", "ENV", "DECAY", "ALT+O"})
    assert(screen.text.find(label)!=std::string::npos);
  assert(!e.dxLocalEnabled());
  const auto dxBefore = scene.dxKnobs;
  float abBefore[2][4]{};
  for (int voice=0;voice<2;++voice) for (int i=0;i<4;++i)
    abBefore[voice][i]=e.synthParameter(voice,i).value();
  for (int i=0;i<4;++i) {
    press("asdf"[i]);
    assert(e.dxKnob(i)->value()>dxBefore[i]);
  }
  alt('o'); assert(e.dxLocalEnabled());
  capture("knobs-on","ON  ALT+O");
  assert(screen.text.find("\nSND\n") != std::string::npos);
  routes.dxChannel = 9;
  publishPatternRouteView(routes);
  capture("knobs-layer","BOTH");
  routes.dxChannel = -1;
  publishPatternRouteView(routes);
  for (int i=0;i<4;++i) {
    press("zxcv"[i]);
    press(0,false,false,GROOVEPUTER_UP);
    assert(e.dxKnob(i)->value()>dxBefore[i]);
    press('r',false,true,GROOVEPUTER_R);
    assert(e.dxKnob(i)->value()==dxBefore[i]);
    press(0,false,false,GROOVEPUTER_RIGHT);
  }
  assert(scene.dxKnobs==dxBefore);
  for (int voice=0;voice<2;++voice) for (int i=0;i<4;++i)
    assert(abBefore[voice][i]==e.synthParameter(voice,i).value());
  alt('o'); assert(!e.dxLocalEnabled());
  alt('\t'); capture("midi-after-knobs","REVERB");
  press('\b'); capture("knobs-back","CUTOFF");
  press('\b'); capture("steps-back","MIDI ONLY  NO ROUTE");
  UI::currentStyle = VisualStyle::MINIMAL;
  press('l'); assert(e.pairPlayActive(2));
  capture("pair","2BAR");
  press('1',true); press('3',true);
  capture("pair-return","32 STEPS");
  press('l'); assert(!e.pairPlayActive(2));
  assert(!e.dxLocalEnabled());
  alt('o'); assert(e.dxLocalEnabled());
  alt('o'); assert(!e.dxLocalEnabled());
  e.setSongMode(true);
  e.setSongPosition(0);
  e.sceneManager().editSong().positions[0].dx = 0;
  capture("unassigned","FN+6 ASSIGN");
  e.sceneManager().editSong().positions[0].dx = 9;
  capture("other-slot","SONG B1");
  e.sceneManager().editSong().positions[0].dx = 1;
  capture("assigned","MIDI ONLY  NO ROUTE");
  e.sceneManager().editSong().positions[0].dx = 0;
  e.setSongMode(false);
  press('g');
  capture("generated","DX");
  const auto generated = dx.patterns[0];
  int notes = 0;
  for (const auto& step : generated.steps) if (step.note) ++notes;
  assert(notes > 1);
  press(' '); assert(e.isPlaying());
  press(' '); assert(!e.isPlaying());
  alt('r');
  assert(scene.dxMelodyActive());
  auto melody = [&]() -> const auto& { return *scene.dxMelodies.active(dx.selected); };
  assert(melody().count == notes);
  capture("roll","BAR");
  press('v'); capture("list","DX"); press('v');
  alt('r');
  assert(!scene.dxMelodyActive());
  assert(!std::memcmp(&generated, &dx.patterns[0], sizeof generated));
  press('w'); assert(dx.selected==1);
  alt('n');
  assert(scene.dxMelodyActive() && melody().count==0);
  press('\n');
  assert(melody().count==1);
  press('z',false,true); assert(melody().count==0);
  press('z',false,true); assert(melody().count==1);
  alt('e'); capture("note-settings","VEL");
  assert(screen.text.find("SLIDE") == std::string::npos);
  press(27);
  alt('s');
  assert(!(melody().events[0].flags & PhraseRuntime::kEventSlide));
  UIEvent external{};
  external.event_type = GROOVEPUTER_APPLICATION_EVENT;
  external.app_event_type = GROOVEPUTER_APP_EVENT_EXTERNAL_NOTE;
  external.x = 67;
  external.y = 92;
  assert(ui.handleEvent(external));
  assert(melody().count == 2 && melody().events[1].note == 67);
  assert(e.liveNote(0) < 0 && e.liveNote(1) < 0);
  external.y = 0;
  assert(ui.handleEvent(external));
  press('l'); assert(melody().lengthTicks==768);
  press('g'); assert(melody().count>1 && melody().lengthTicks==768);
  const int generatedCount = melody().count;
  alt('l'); assert(melody().count == generatedCount && melody().lengthTicks == 768);
  press('q'); assert(!scene.dxMelodyActive() && dx.selected==0);
  alt('r'); assert(melody().count == notes);
  press('a',false,true);
  press('w'); assert(dx.selected == 1);
  press('\b');
  assert(melody().count + 1 >= generatedCount);
  press('q'); alt('r');
  press('w'); assert(scene.dxMelodyActive() && dx.selected==1);
  press('\t'); capture("knobs-melody","CUTOFF");
  alt('\t'); press('o');
  output("midi-offline","NO ROUTE","USB OFFLINE","DIN OPEN");
  press('m'); capture("memory","DX MEMORY"); press('m');
  auto& clock = GroovePuterMidi::clockDiagnostics();
  clock.begin(42);
  for (int i = 0; i < 6720; ++i) {
    clock.plan(true);
    if (i < 6717) clock.complete(42, GroovePuterMidi::ClockResult::Sent, true);
    else clock.complete(42, GroovePuterMidi::ClockResult::Stale);
  }
  clock.late(42, 7256);
  press(0,false,false,GROOVEPUTER_T); capture("clock","MIDI CLOCK");
  for (const char* item : {"6720", "6717", "7256", "USB ACCEPTED", "TOO LATE"}) {
    assert(screen.text.find(item) != std::string::npos);
  }
  press('t'); capture("clock-back","DX MIDI OUT");
  press('j'); capture("jobs-no-worker","NO WORKER");
  assert(screen.text.find("SELECT DUAL") == std::string::npos);
  press('j');
  auto& perf = e.perfStats;
  press('p'); capture("profile-empty","WAITING FOR AUDIO BLOCK"); press('p');
#ifdef GROOVEPUTER_DUAL_HOST
  e.attachDrumWorker(worker);
  press('j'); capture("jobs-empty","NO DUAL RUN"); press('j');
#endif
  press(0,false,false,GROOVEPUTER_C); capture("cores-empty","SERIAL");
#ifdef GROOVEPUTER_DUAL_HOST
  press('\r'); capture("cores-next-dual","DUAL READY");
  assert(e.renderMode() == RenderMode::Dual);
#endif
  press('\r'); capture("cores-next","DETAIL");
  assert(e.renderMode() == RenderMode::Detail);
  press('c');
  perf.blockMode = RenderMode::Detail;
  // Start ignores the stopped interval. Stop freezes the previous run.
  perf.recordPlaybackBlock(true, 23219, 900000, 500000);
  assert(perf.overBudgetBlocks == 0 && perf.maxBlockGapUs == 0);
  perf.recordPlaybackBlock(true, 23220, 24000, 3400);
  perf.renderParts = {12000, 16300, 3200, 23800, 12800};
  perf.renderParts[DspTiming::Kick] = 5210;
  perf.renderParts[DspTiming::Snare] = 3900;
  perf.renderParts[DspTiming::ClosedHat] = 2310;
  perf.renderParts[DspTiming::OpenHat] = 750;
  perf.renderParts[DspTiming::MidTom] = 2020;
  perf.renderParts[DspTiming::HighTom] = 1020;
  perf.renderParts[DspTiming::Rim] = 90;
  perf.renderParts[DspTiming::Clap] = 7840;
  perf.recordPlaybackBlock(true, 79200, 85123, 0);
  perf.recordPlaybackBlock(false, 99999, 99999, 99999);
  assert(perf.overBudgetBlocks == 2 && perf.maxRenderUs == 79200);
  assert(perf.playbackBlocks == 3);
  assert(perf.maxBlockGapUs == 85123 && perf.maxGateUs == 3400);
  perf.recordUiLoop(true, UINT32_MAX - 999);
  perf.recordUiLoop(true, 42000, 37000, 39500);
  perf.recordUiLoop(false, 200000);
  assert(perf.maxUiGapUs == 43000);
  press('d'); capture("timing","AUDIO TIMING");
  assert(screen.text.find("66.7%") != std::string::npos);
  assert(screen.text.find("43.0") != std::string::npos);
  perf.recordUiLoop(true, 200001);
  assert(perf.maxUiGapUs == 0);
  assert(screen.text.find("79.2") != std::string::npos);
  assert(screen.text.find("DSP 37  DRAW 39") != std::string::npos);
  press(0,false,false,GROOVEPUTER_P); capture("profile","DSP MS");
  for (const char* expected : {"AVG","WORST","SYNTH A","SYNTH B","DX","DRUMS",
                               "BUS FX","OTHER","BLOCK","12.0","23.8","79.2","41.8"}) {
    assert(screen.text.find(expected) != std::string::npos);
  }
  press(0,false,false,GROOVEPUTER_K); capture("kit","KIT MS");
  for (const char* expected : {"AVG","WORST","KICK","SNARE","CLOSED HAT","OPEN HAT",
                               "MID TOM","HIGH TOM","RIM","CLAP","5.21","1.73","0.09","7.84"}) {
    assert(screen.text.find(expected) != std::string::npos);
  }
  press('k'); capture("kit-back","DX MIDI OUT");
  press('k'); press('p'); capture("kit-profile","DSP MS");
  press('d'); capture("timing-return","AUDIO TIMING"); press('d');
  perf.recordPlaybackBlock(true, 1000, 500000, 12345);
  assert(perf.overBudgetBlocks == 0 && perf.maxRenderUs == 1000);
  assert(perf.playbackBlocks == 1);
  assert(perf.maxBlockGapUs == 0 && perf.maxGateUs == 0);
  press('c'); capture("cores-detail","DETAIL");
  press('\r'); capture("cores-selected","SERIAL");
  assert(e.renderMode() == RenderMode::Serial);
#ifdef GROOVEPUTER_DUAL_HOST
  press('\r');
  assert(e.renderMode() == RenderMode::Dual);
  perf.recordPlaybackBlock(false, 0, 0, 0);
  perf.blockMode = RenderMode::Dual;
  perf.renderParts[DspTiming::CoreDrums] = 10850;
  perf.renderParts[DspTiming::JoinWait] = 1123;
  perf.renderParts[DspTiming::ParallelFrames] = 492;
  perf.renderParts[DspTiming::Drums] = 1290;
  perf.jobTotals.add({100, 230, 8030, 11080}, 9960, 11130, 14);
  perf.recordPlaybackBlock(true, 16250, 0, 0);
  capture("cores","DUAL");
  for (const char* item : {"96.1%", "10.85", "1.12", "N/A"}) {
    assert(screen.text.find(item) != std::string::npos);
  }
  press(0,false,false,GROOVEPUTER_J); capture("jobs","DRUM VOICES");
  for (const char* item : {"0.13", "7.80", "3.05", "0.05", "PEAK 14"}) {
    assert(screen.text.find(item) != std::string::npos);
  }
  perf.jobTotals.add({100, 450, 18900, 24200}, 8250, 24500, 6);
  perf.renderParts[DspTiming::CoreDrums] = 23750;
  perf.renderParts[DspTiming::JoinWait] = 16250;
  perf.renderParts[DspTiming::Drums] = 16400;
  perf.renderParts[DspTiming::ParallelFrames] = 512;
  perf.recordPlaybackBlock(true, 27130, 25000, 0);
  perf.recordPlaybackBlock(false, 0, 0, 0);
  capture("jobs-late","LATE STEP 6  x1");
  assert(screen.text.find("PEAK 6") != std::string::npos);
  press('p'); capture("profile-dual","WAIT+LOCAL");
  press('k'); capture("kit-off","KIT TIMING OFF");
  press('k');
#else
  press('c');
#endif
  press('5',true); assert(!ui.dxEditorVisible());
  assert(!std::memcmp(&a,&scene.synthABanks[0],sizeof a));
  assert(!std::memcmp(&b,&scene.synthBBanks[0],sizeof b));
  press('3'); assert(dx.muted);
  std::string saved;
  assert(e.sceneManager().writeSceneJson(saved));
  dx=DxTrack{};
  scene.dxMelodies = {};
  assert(e.sceneManager().loadScene(saved));
  assert(dx.muted && dx.selected==1 && scene.dxMelodyActive() && melody().count>1);
  assert(!std::memcmp(&generated, &dx.patterns[0], sizeof generated));

  // PERFORM, text entry and MIDI PLAYER keep ownership of their keys.
  ui.goToPage(WorkflowPages::kPerform);
  const int octave=keyboard.octaveShift();
  press('-'); assert(keyboard.octaveShift()==octave-1 && dx.muted);
  ui.goToPage(WorkflowPages::kProject);
  press(0,false,false,GROOVEPUTER_DOWN);
  press('a');
  press('-'); press('-',true);
  capture("save-name","SAVE AS");
  assert(!ui.dxEditorVisible() && dx.muted);
  press(0,false,false,GROOVEPUTER_ESCAPE);
  ui.goToPage(WorkflowPages::kPlayer);
  for (bool fn : {false,true}) {
    UIEvent minus{};
    minus.event_type=GROOVEPUTER_KEY_DOWN;
    minus.key='-'; minus.meta=fn;
    ui.handleEvent(minus);
    assert(!ui.dxEditorVisible() && dx.muted);
  }
  ui.goToPage(WorkflowPages::kPattern);
  routes.dxChannel=9;
  publishPatternRouteView(routes);
  press('3',true);  // last tab was MIDI, leave diagnostics closed
  capture("restore-midi","REVERB");
  press('o');
  output("midi","SEQTRAK CH10","USB OFFLINE","DIN OPEN");
  assert(screen.text.find("MUTED")!=std::string::npos);
  // The assignment survives USB failure. Host input or an unregistered
  // dispatcher cannot make a device output ready, even with a stale mount.
  ports.mounted=true;
  ports.started=false;
  output("not-started","SEQTRAK CH10","USB OFFLINE","DIN OPEN");
  ports.started=true;
  ports.registered=false;
  output("unregistered","SEQTRAK CH10","USB OFFLINE","DIN OPEN");
  ports.registered=true;
  ports.suspended=true;
  output("suspended","SEQTRAK CH10","USB SLEEP","DIN OPEN");
  ports.suspended=false;
  ports.stalled=true;
  output("blocked","SEQTRAK CH10","USB BLOCKED","DIN OPEN");
  ports.stalled=false;
  assert(CardputerUsbRoleRuntime::setPendingRole(UsbBootRole::Host));
  output("ready","SEQTRAK CH10","USB READY","DIN OPEN");
  assert(CardputerUsbRoleRuntime::setPendingRole(UsbBootRole::Device));

  // Keep showing the applied outputs while a change is pending. An open
  // UART alone does not mean DIN is selected, nor does a mounted USB host.
  e.sceneManager().setMidiOutDestination(static_cast<int>(MidiOutDestination::Din));
  output("next-din","SEQTRAK CH10","USB READY","DIN OPEN","NEXT DIN");
  ports.usbOutputEnabled=false;
  output("din","SEQTRAK CH10","USB OFF","DIN OPEN");
  ports.dinOpen=false;
  output("din-wait","SEQTRAK CH10","USB OFF","DIN WAIT");
  ports.dinOpen=true;
  e.sceneManager().setMidiOutDestination(static_cast<int>(MidiOutDestination::Usb));
  ports.usbOutputEnabled=true;
  ports.dinOutputEnabled=false;
  output("usb","SEQTRAK CH10","USB READY","DIN OFF");
  e.sceneManager().setMidiOutDestination(static_cast<int>(MidiOutDestination::UsbAndDin));
  ports.mounted=false;
  output("next-both","SEQTRAK CH10","USB OFFLINE","DIN OFF","NEXT USB+DIN");
  ports.dinOutputEnabled=true;
  press('3'); assert(!dx.muted);
  press('5',true);
  UI::currentStyle=VisualStyle::RETRO_CLASSIC;
  routes.dxChannel=2;
  GroovePuterMidi::publishPatternRouteView(routes);
  ui.goToPage(WorkflowPages::kArrange);
  press('3',true);
  capture("restore-reaper","REVERB");
  press('o');
  output("reaper","REAPER CH3","USB OFFLINE","DIN OPEN");
  press('3'); assert(dx.muted);
  capture("muted","MUTED");
  press('5',true); assert(!ui.dxEditorVisible());
  assert(!std::memcmp(&drums,&scene.drumBanks[0],sizeof drums));
  UI::currentStyle = VisualStyle::MINIMAL;
  e.setSongMode(false);
  dx.selected = 0;
  dx.patterns[0].steps[0] = {60, 93, 17};
  ui.goToPage(WorkflowPages::kPattern);
  assert(dx.muted);
  for (auto stage : {"rest", "pulse", "audible"}) {
    if (!std::strcmp(stage, "audible")) { e.stop(); press('3'); assert(!dx.muted); }
    if (std::strcmp(stage, "rest")) {
      e.start();
      int16_t block[96]{};
      e.generateAudioBuffer(block, 96);
      assert(e.trackPulseMask() & (1<<10));
    }
    screen.fills.clear();
    capture(stage, "FN+3 DX");
    assert(screen.text.find("-/+ VOL")==std::string::npos);
    bool cell=false, line=false;
    for(const auto& r : screen.fills) {
      if (r.y == Layout::PERFORMANCE_HUD.y && r.x==Layout::PERFORMANCE_MUTE_X+17 && r.w==8 && r.h==8) cell=true;
      if (r.y == Layout::PERFORMANCE_HUD.y+Layout::PERFORMANCE_HUD.h-1 && r.x==Layout::PERFORMANCE_MUTE_X+18 && r.w==6 && r.h==1) line=true;
    }
    assert(line==dx.muted && cell==e.isPlaying());
  }
  e.stop();
  std::puts("DX binding, applied outputs, USB health and local DIN state PASS");
  std::puts("DX third HUD cell pulses while muted and after unmute PASS");
  std::puts("DX offline editing, save/reload, key ownership, Undo, SONG and both routes PASS");
}
