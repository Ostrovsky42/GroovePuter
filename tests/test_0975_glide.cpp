#include <cassert>
#include <cmath>
#include <cstdio>
#define private public
#include "src/dsp/miniacid_engine.h"
#undef private
#include "src/input/internal_synth_output.h"
#include "src/output/output_ownership.h"
#include "src/input/performance_keyboard.h"
#include "src/ui/pages/tb303_params_page.h"
#include "src/midi/midi_input_dispatcher.h"
#include "src/midi/midi_input_parser.h"
#include "sdl_display.h"
#include "src/ui/ui_common.h"

SerialMock Serial;
SDMock SD;

int main() {
  MiniAcid engine(44100.f,nullptr);
  engine.init();
  GroovePuterOutput::setMode(GroovePuterOutput::Track::SynthA,GroovePuterOutput::Mode::Internal);
  engine.setSynthEngine(0,"TB303");
  auto* voice=engine.tb303Voice(0);
  assert(voice);
  auto& scene=engine.sceneManager().currentScene();
  auto& glide=scene.tbGlide[0];
  AudioMutationGate gate;
  InternalSynthOutput sink(engine,gate);
  MusicalEventRouter router;
  assert(router.addSink(sink));
  auto send=[&](MusicalEventType type,int note) {
    router.route({type,MusicalEventSource::PerformanceKeyboard,MusicalEventTarget::SynthA,
                  0,uint8_t(note),100});
  };
  auto on=[&](int note){send(MusicalEventType::NoteOn,note);};
  auto off=[&](int note){send(MusicalEventType::NoteOff,note);};
  auto panic=[&]{send(MusicalEventType::AllNotesOff,0);};
  using Mode=LiveGlide::Mode;
  assert(glide.mode==Mode::Off);
  for (const auto mode : {Mode::Off,Mode::Full,Mode::Fingered}) {
    for (int ms : {0,500,1000}) for (bool overlap : {false,true}) {
      glide={mode,uint16_t(ms)};
      panic();
      on(48);
      const float first=voice->freq;
      assert(first==voice->targetFreq);
      if (!overlap) off(48);
      on(60);
      const bool sliding=ms && (mode==Mode::Full || (mode==Mode::Fingered && overlap));
      assert(voice->glideLeft_==(sliding ? ms*441/10 : 0));
      if (sliding) {
        assert(voice->freq==first);
        const int samples=voice->glideLeft_;
        for(int i=0;i<samples;++i) {
          const float sample=voice->process();
          assert(std::isfinite(sample));
          if (i==samples/2) assert(std::fabs(voice->freq/first-std::sqrt(2.f))<.004f);
        }
      }
      assert(voice->freq==voice->targetFreq);
      if (overlap) off(48);
      off(60);
    }
  }
  glide={Mode::Full,500};
  panic(); on(60); on(48); assert(voice->glideLeft_>0);
  panic(); on(55); assert(!voice->glideLeft_);
  off(55);
  using namespace GroovePuterMidi;
  MidiIoState io;
  io.setRoutes({true,false,false,false});
  io.requestUsbRole(UsbRole::Host); io.boot(); io.usbAttached(); io.usbReady(true,false);
  MidiInputParser parser; parser.reset({InputSource::Usb,io.usbInputGeneration()});
  MidiInputQueue q;
  MidiInputDispatcher dispatch(router,io);
  dispatch.setConfig({true,MidiInputChannelMode::Single,0,MidiInputTarget::SynthA});
  uint32_t stamp=1;
  auto usb=[&](uint8_t status,uint8_t key,uint8_t value) {
    uint8_t bytes[]={uint8_t(status>>4),status,key,value};
    assert(q.tryPush(parser.usbPacket(bytes,stamp+=5000).input));
    dispatch.service(q);
  };
  glide={Mode::Fingered,500};
  usb(0x90,48,100); assert(!voice->glideLeft_);
  usb(0x90,60,100); assert(voice->glideLeft_==22050);
  usb(0x80,48,0);
  usb(0xb0,64,127);
  usb(0x90,60,0);
  usb(0x90,52,100); assert(!voice->glideLeft_);
  usb(0x80,52,0); usb(0xb0,64,0);
  PerformanceKeyboard keyboard(router);
  keyboard.setVoiceMode(PerformanceVoiceMode::Mono);
  keyboard.panic();
  assert(keyboard.externalNoteOn(48,100));
  assert(!voice->glideLeft_);
  assert(keyboard.externalNoteOn(60,100));
  assert(voice->glideLeft_==22050);
  assert(keyboard.externalNoteOff(60));
  assert(keyboard.externalNoteOn(55,100)); // bottom key is still held
  assert(voice->glideLeft_==22050);
  keyboard.panic();
  glide={Mode::Full,1000};
  engine.allLiveNotesOff();
  on(60); assert(!voice->glideLeft_);
  on(48); assert(voice->glideLeft_);
  voice->startNote(220.f,false,true);
  assert(!voice->glideLeft_ && voice->slide);
  panic();
  SDLDisplay gfx(240,135,"Glide"); gfx.begin();
  TB303ParamsPage page(gfx,engine,{},0);
  auto press=[&](char key){
    UIEvent e{}; e.event_type=GROOVEPUTER_KEY_DOWN; e.key=key;
    assert(page.handleEvent(e));
  };
  press('l'); assert(glide.mode==Mode::Fingered);
  press('j'); assert(glide.ms==975);
  press('k'); assert(glide.ms==1000);
  press('k'); assert(glide.ms==1000);
  page.setBoundaries({0,16,240,93});
  UI::UiShellFrameModel shell{};
  UI::beginShellFrameModel(shell);
  page.draw(gfx);
  UI::endShellFrameModel();
  LayoutManager::drawHeader(gfx,"LIVE",120,"SYN A",false);
  assert(std::string(UI::publishedShellInfoLeft())=="L GLIDE FINGERED");
  assert(std::string(UI::publishedShellInfoRight())=="J/K 1000ms");
  UI::drawShellFooter(gfx,shell.footer);
  auto* renderer=SDL_GetRenderer(SDL_GetWindowFromID(1));
  assert(renderer && SDL_GetRenderTarget(renderer));
  auto* image=SDL_CreateRGBSurfaceWithFormat(0,240,135,32,SDL_PIXELFORMAT_ARGB8888);
  assert(image && !SDL_RenderReadPixels(renderer,nullptr,image->format->format,image->pixels,image->pitch));
  assert(!SDL_SaveBMP(image,"glide.bmp"));
  SDL_FreeSurface(image);
  scene.tbGlide[1]={Mode::Full,500};
  auto saved=engine.sceneManager().dumpCurrentScene();
  assert(engine.sceneManager().loadScene(saved));
  assert(engine.sceneManager().currentScene().tbGlide[0].mode==Mode::Fingered);
  assert(engine.sceneManager().loadSceneJson(saved));
  assert(engine.sceneManager().currentScene().tbGlide[1].ms==500);
  puts("TB303 live Glide: PASS");
}
