#include <cassert>
#include <cstdio>
#include <cstdlib>
#include "tests/seqtrak_ui_screen.h"
#include "src/input/musical_event_router.h"
#include "src/input/performance_keyboard.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/midi/pattern_route_view.h"
#include "src/midi/cutoff_sweep.h"
#include "src/output/output_ownership.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/ui_common.h"
#include "src/ui/arrangement_style.h"
#include "src/ui/workflow_mode.h"

SerialMock Serial;
SDMock SD;

int main() {
  using namespace GroovePuterMidi;
  MiniAcid e(SAMPLE_RATE, nullptr);
  e.init();
  e.setSongMode(false);
  e.setBpm(97);
  Screen screen;
  screen.begin();
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay ui(screen,e,keyboard);
  ui.dismissSplash();
  midiDeviceProfileRuntime().initialize(makeDefaultMidiOutputSettings(MidiDeviceProfile::SeqtrakNative));
  PatternRouteView routes{};
  routes.dxChannel = 9;
  publishPatternRouteView(routes);
  UI::currentStyle = VisualStyle::RETRO_CLASSIC;
  auto key = [&](int ch, bool alt=false, bool ctrl=false, bool repeat=false) {
    UIEvent ev{};
    ev.event_type = GROOVEPUTER_KEY_DOWN;
    if (ch == GROOVEPUTER_LEFT || ch == GROOVEPUTER_RIGHT ||
        ch == GROOVEPUTER_UP || ch == GROOVEPUTER_DOWN)
      ev.scancode = static_cast<KeyScanCode>(ch);
    else ev.key = static_cast<char>(ch);
    ev.alt = alt; ev.ctrl = ctrl; ev.repeat = repeat;
    assert(ui.handleEvent(ev));
  };
  auto draw = [&](const char* must) {
    UI::showToast("",0);
    screen.text.clear();
    screen.fills.clear();
    ui.update();
    if (screen.text.find(must) == std::string::npos) {
      std::fprintf(stderr, "Missing '%s' in %s\n",must,screen.text.c_str());
      std::abort();
    }
  };
  auto capture = [&](int v, const char* name) {
    if (const char* dir = std::getenv("GP_DX_SCREEN"))
      screen.capture(std::string(dir) + "/" + std::to_string(v) + "-" + name + ".bmp");
  };
  for (int v=0;v<3;++v) {
    const auto page = v==0 ? WorkflowPages::kSynthA : v==1 ? WorkflowPages::kSynthB : WorkflowPages::kDx;
    ui.goToPage(page);
    key('\t');
    draw("LOCAL");
    auto local=[&]{return v==2 ? e.dxKnob(1)->value() : e.synthParameter(v,1).value();};
    const float initial=local();
    key(GROOVEPUTER_RIGHT);
    key(GROOVEPUTER_UP);
    assert(local()>initial);
    key('\t',false,false,true);
    draw("RESO");
    capture(v,"local");
    key('\t',true);
    draw("REVERB");
    assert(screen.text.find("CONTROLLER")==std::string::npos);
    auto& cc=gCutoffControl[v];
    const auto before=cc.loadRequest();
    key(GROOVEPUTER_RIGHT);
    assert(cc.loadRequest()==before);
    key(GROOVEPUTER_UP,false,true);
    const auto req=cc.loadRequest();
    assert(CutoffRequest::op(req)==CutoffRequest::kManual);
    assert(kControllers[CutoffRequest::controller(req)].number==71);
    assert(CutoffRequest::value(req)==65);
    assert(local()>initial);
    draw("DELAY");
    capture(v,"midi");
    if (v<2) {
      using namespace GroovePuterOutput;
      const auto track = v == 0 ? Track::SynthA : Track::SynthB;
      const auto prior = persistedModeValue(track);
      for (int i=0; i<3 && mode(track)!=Mode::Internal; ++i) key('o',true);
      assert(mode(track)==Mode::Internal);
      draw("MIDI OFF");
      key(GROOVEPUTER_UP);
      key('\r');
      assert(cc.loadRequest()==req);
      assert(restorePersistedModeValue(track,prior));
      draw("REVERB");
    }
    key('\r');
    draw("SWEEP");
    key(27);
    draw("REVERB");
    key('\r');
    ui.goToPage(WorkflowPages::kPattern);
    ui.goToPage(WorkflowPages::kDrums);
    ui.goToPage(page);
    draw("REVERB");
    assert(screen.text.find("SHAPE")==std::string::npos);
    key(27);
    draw(v==2 ? "DX" : "SYNTH");
    key('\t',true);
    draw("REVERB");
    key('\t');
    draw("LOCAL");
    key('\t');
    draw(v==2 ? "DX" : "SYNTH");
    assert(screen.text.find("CUTOFF")==std::string::npos);
    key('\t',true);
    draw("REVERB");
    key('\t',true);
    draw("LOCAL");
    if (v<2) {
      key('\r');
      draw("TYPE");
      key(27);
      draw("LOCAL");
    }
    key('\b');
  }
  puts("A/B/DX focus, rapid tab switches, local vs MIDI and non-modal sweep PASS");
}
