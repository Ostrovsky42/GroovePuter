#include <cassert>
#include <cstdlib>
#include <cstring>
#include "tests/seqtrak_ui_screen.h"
#include "src/input/musical_event_router.h"
#include "src/input/performance_keyboard.h"
#include "src/midi/pattern_route_view.h"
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
  GroovePuterMidi::publishPatternRouteView(routes);
  press('-',true);
  assert(!ui.dxEditorVisible());
  UI::currentStyle=VisualStyle::MINIMAL;
  capture("original","-/+ VOL");
  routes.dxChannel=9;
  GroovePuterMidi::publishPatternRouteView(routes);
  const auto drums=scene.drumBanks[0];
  const auto active=e.liveControlActiveMask();
  press('-'); assert(dx.muted && active==e.liveControlActiveMask());
  screen.text.clear();
  screen.fills.clear();
  UI::drawMutesOverlay(screen,e);
  assert(screen.text=="1\n2\n3\n4\n5\n6\n7\n8\n9\n0\n-\n");
  assert(!screen.fills.empty() && screen.fills.back().w==6 && screen.fills.back().h==1);
  press('-'); assert(!dx.muted);
  press('-',true);
  assert(ui.dxEditorVisible());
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
  capture("steps","SEQTRAK CH10");
  press('s'); press('\n');
  assert(e.sceneManager().song().positions[0].dx==2);
  capture("song","DX SONG");
  press('\b'); assert(e.sceneManager().song().positions[0].dx==0);
  press('z',false,true); assert(e.sceneManager().song().positions[0].dx==2);
  const int previous=e.sceneManager().songLength();
  for(int i=0;i<previous;++i) press(0,false,false,GROOVEPUTER_DOWN);
  press('\n'); assert(e.sceneManager().songLength()==previous+1);
  press('z',false,true); assert(e.sceneManager().songLength()==previous);
  press('z',false,true); assert(e.sceneManager().songLength()==previous+1);
  press('m'); capture("memory","DX MEMORY");
  press('m'); press(27); assert(!ui.dxEditorVisible());
  UI::currentStyle=VisualStyle::RETRO_CLASSIC;
  routes.dxChannel=2;
  GroovePuterMidi::publishPatternRouteView(routes);
  ui.goToPage(WorkflowPages::kArrange);
  press('-',true);
  capture("reaper","REAPER CH3");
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
  std::puts("DX eleventh HUD cell pulses while muted and after unmute PASS");
  std::puts("DX editor, global mute, generation, Undo, SONG and both profiles PASS");
}
