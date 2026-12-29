#include <cassert>
#include <cstdlib>
#include <cstring>
#include "tests/seqtrak_ui_screen.h"
#include "src/input/musical_event_router.h"
#include "src/input/performance_keyboard.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/midi/pattern_route_view.h"
#include "src/midi/midi_out_destination.h"
#include "src/platform/cardputer_usb_midi_service.h"
#include "src/platform/cardputer_usb_role_runtime.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/ui_common.h"
#include "src/ui/screen_geometry.h"
#include "src/ui/workflow_mode.h"

SerialMock Serial;
SDMock SD;

int main() {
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
  auto press=[&](char key,bool fn=false,bool ctrl=false,KeyScanCode code=KeyScanCode{}){
    UIEvent ev{};
    ev.event_type=GROOVEPUTER_KEY_DOWN;
    ev.key=key; ev.meta=fn; ev.ctrl=ctrl; ev.scancode=code;
    assert(ui.handleEvent(ev));
  };
  auto capture=[&](const char* name,const char* label){
    UI::showToast("",0);
    screen.text.clear();
    ui.update();
    assert(screen.text.find(label)!=std::string::npos);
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
    press('-',true);
    assert(ui.dxEditorVisible());
    capture("offline","NO ROUTE");
    press(27);
  }
  // An explicitly unassigned binding wins over a nominally routable profile.
  midiDeviceProfileRuntime().initialize(makeDefaultMidiOutputSettings(MidiDeviceProfile::SeqtrakNative));
  publishPatternRouteView(routes);
  e.setDraftPreview(0,1);
  press('-',true);
  assert(!ui.dxEditorVisible());
  e.setDraftPreview(0,0);
  e.setPageLoading(true);
  press('-',true);
  assert(!ui.dxEditorVisible());
  e.setPageLoading(false);
  UI::currentStyle=VisualStyle::MINIMAL;
  capture("hub","FN+- DX");
  const auto drums=scene.drumBanks[0];
  const auto active=e.liveControlActiveMask();
  const auto volume=e.getTrackVolume(VoiceId::SynthA);
  press('-'); assert(dx.muted && active==e.liveControlActiveMask());
  assert(e.getTrackVolume(VoiceId::SynthA)==volume);
  press('-',false,true);
  assert(dx.muted && e.getTrackVolume(VoiceId::SynthA)<volume);
  screen.text.clear();
  screen.fills.clear();
  UI::drawMutesOverlay(screen,e);
  assert(screen.text=="1\n2\n3\n4\n5\n6\n7\n8\n9\n0\n-\n");
  assert(!screen.fills.empty() && screen.fills.back().w==6 && screen.fills.back().h==1);
  press('-'); assert(!dx.muted);
  press('-',true);
  assert(ui.dxEditorVisible());
  output("steps-offline","NO ROUTE","USB OFFLINE","DIN OPEN");
  press('\n'); assert(dx.patterns[0].steps[0].note==60);
  press(0,false,false,GROOVEPUTER_UP);
  assert(dx.patterns[0].steps[0].note==61);
  press('z',false,true); assert(dx.patterns[0].steps[0].note==60);
  press('z',false,true); assert(dx.patterns[0].steps[0].note==61);
  press('g'); assert(dx.patterns[0].steps[0].note==61);
  press(']'); assert(dx.selected==1);
  press('g');
  int count=0;
  for(auto step:dx.patterns[1].steps) if(step.note) ++count;
  assert(count>1);
  press(' '); assert(e.isPlaying());
  press(' '); assert(!e.isPlaying());
  const auto rowBefore=e.sceneManager().song().positions[0];
  press('s'); press('\n');
  assert(e.sceneManager().song().positions[0].dx==2);
  assert(!std::memcmp(rowBefore.patterns,e.sceneManager().song().positions[0].patterns,
                      sizeof rowBefore.patterns));
  capture("song","DX SONG");
  assert(screen.text.find("NO ROUTE")!=std::string::npos);
  press('\b'); assert(e.sceneManager().song().positions[0].dx==0);
  press('z',false,true); assert(e.sceneManager().song().positions[0].dx==2);
  const int previous=e.sceneManager().songLength();
  for(int i=0;i<previous;++i) press(0,false,false,GROOVEPUTER_DOWN);
  press('\n'); assert(e.sceneManager().songLength()==previous+1);
  press('z',false,true); assert(e.sceneManager().songLength()==previous);
  press('z',false,true); assert(e.sceneManager().songLength()==previous+1);
  press('m'); capture("memory","DX MEMORY");
  press('m'); press(27); assert(!ui.dxEditorVisible());
  press('-'); assert(dx.muted);
  std::string saved;
  assert(e.sceneManager().writeSceneJson(saved));
  dx=DxTrack{};
  e.sceneManager().editSong().positions[0].dx=0;
  assert(e.sceneManager().loadScene(saved));
  assert(dx.muted && dx.selected==1 && dx.patterns[0].steps[0].note==61);
  assert(e.sceneManager().song().positions[0].dx==2);
  assert(!std::memcmp(rowBefore.patterns,e.sceneManager().song().positions[0].patterns,
                      sizeof rowBefore.patterns));
  // The ordinary SONG grid uses the global mute fallback. Fn+- starts at
  // the selected row even when the song is stopped and there is no route.
  ui.goToPage(WorkflowPages::kArrange);
  press('-'); assert(!dx.muted);
  press('-'); assert(dx.muted);
  press(0,false,false,GROOVEPUTER_DOWN);
  const auto rowTwo=e.sceneManager().song().positions[1].dx;
  press('-',true);
  capture("song-cursor","DX SONG");
  press(']'); press('\n');
  assert(e.sceneManager().song().positions[0].dx==2);
  assert(e.sceneManager().song().positions[1].dx==3);
  press('z',false,true);
  assert(e.sceneManager().song().positions[1].dx==rowTwo);
  press(27);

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
  press('-',true);
  output("steps","SEQTRAK CH10","USB OFFLINE","DIN OPEN");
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
  press('-'); assert(!dx.muted);
  press(27);
  UI::currentStyle=VisualStyle::RETRO_CLASSIC;
  routes.dxChannel=2;
  GroovePuterMidi::publishPatternRouteView(routes);
  ui.goToPage(WorkflowPages::kArrange);
  press('-',true);
  output("reaper","REAPER CH3","USB OFFLINE","DIN OPEN");
  press('s');
  press('-'); assert(dx.muted);
  capture("muted","MUTED");
  press('-',true); assert(!ui.dxEditorVisible());
  assert(!std::memcmp(&drums,&scene.drumBanks[0],sizeof drums));
  UI::currentStyle = VisualStyle::MINIMAL;
  e.setSongMode(false);
  dx.selected = 0;
  ui.goToPage(WorkflowPages::kPattern);
  assert(dx.muted);
  for (auto stage : {"rest", "pulse", "audible"}) {
    if (!std::strcmp(stage, "audible")) { e.stop(); press('-'); assert(!dx.muted); }
    if (std::strcmp(stage, "rest")) {
      e.start();
      int16_t block[96]{};
      e.generateAudioBuffer(block, 96);
      assert(e.trackPulseMask() & (1<<10));
    }
    screen.fills.clear();
    capture(stage, "FN+- DX");
    assert(screen.text.find("-/+ VOL")==std::string::npos);
    bool cell=false, line=false;
    for(const auto& r : screen.fills) {
      if (r.y == Layout::PERFORMANCE_HUD.y && r.x==Layout::PERFORMANCE_MUTE_X+89 && r.w==8 && r.h==8) cell=true;
      if (r.y == Layout::PERFORMANCE_HUD.y+Layout::PERFORMANCE_HUD.h-1 && r.x==Layout::PERFORMANCE_MUTE_X+90 && r.w==6 && r.h==1) line=true;
    }
    assert(line==dx.muted && cell==e.isPlaying());
  }
  e.stop();
  std::puts("DX binding, applied outputs, USB health and local DIN state PASS");
  std::puts("DX eleventh HUD cell pulses while muted and after unmute PASS");
  std::puts("DX offline editing, save/reload, key ownership, Undo, SONG and both routes PASS");
}
