// Drive the real PROJECT page with recorded (and explicitly synthetic) heap
// samples. Only the platform interface in this translation unit is replaced.
#include <cassert>
#include <cstdio>
#include <string>
#include "sdl_display.h"
#include "src/build_identity_generated.h"
#include "src/ui/ui_common.h"
#include "src/platform/cardputer_ble_midi.h"
#include "src/ui/display_framebuffer.h"
namespace SimulatedBle {
using CardputerBle::Point;
using CardputerBle::HeapSample;
using CardputerBle::Diagnostics;
int toggles = 0;
const char* status() { return toggles==0 ? "OFF" : toggles==1 ? "ERROR" : "WAIT"; }
void toggle() { ++toggles; }
HeapSample memory(Point p) {
  if (p==Point::BeforeBle) return toggles ? HeapSample{8952,7668} : HeapSample{};
  if (p==Point::Nimble) return {};
  return {131072u-unsigned(p)*10000u,90112u-unsigned(p)*9000u};
}
Diagnostics diagnostics() {
  if (!toggles) return {};
  if (toggles==1) return {"PRE FREE",8952,7668,2748,20480,0,false};
  return {"WAIT",16000,8336,7200,0,0,false};
}
}
#define CardputerBle SimulatedBle
#include "../src/ui/pages/project_page.cpp"
#undef CardputerBle

SerialMock Serial;
SDMock SD;
struct DiagScreen : SDLDisplay {
  DiagScreen(): SDLDisplay(240,135,"RAM test") {}
  std::string labels;
  void drawText(int x,int y,const char* t) override {
    if (y>=16 && y<109) {
      assert(x>=0 && x+textWidth(t)<=240 && y+fontHeight()<=109);
      labels+=t;
      labels+=' ';
    }
    SDLDisplay::drawText(x,y,t);
  }
  void save(const char* path) {
    auto* r=SDL_GetRenderer(SDL_GetWindowFromID(1));
    assert(r && SDL_GetRenderTarget(r));
    auto* s=SDL_CreateRGBSurfaceWithFormat(0,240,135,32,SDL_PIXELFORMAT_ARGB8888);
    assert(s && !SDL_RenderReadPixels(r,nullptr,s->format->format,s->pixels,s->pitch));
    assert(!SDL_SaveBMP(s,path));
    SDL_FreeSurface(s);
  }
};
int main(int argc,char** argv) {
  DiagScreen screen;
  screen.begin();
  MiniAcid engine(22050.f,nullptr);
  ProjectPage page(screen,engine,{});
  page.onEnter();
  auto send = [&](char c,KeyScanCode code=KeyScanCode{},bool repeat=false) {
    UIEvent e{};
    e.event_type=GROOVEPUTER_KEY_DOWN;
    e.key=c;
    e.scancode=code;
    e.repeat=repeat;
    assert(page.handleEvent(e));
  };
  auto draw = [&](const char* label,const char* file) {
    screen.labels.clear();
    UI::UiShellFrameModel shell{};
    UI::beginShellFrameModel(shell);
    screen.clear(IGfxColor::Black());
    page.draw(screen);
    UI::endShellFrameModel();
    LayoutManager::drawHeader(screen,"SIM",120,"PROJECT",false);
    LayoutManager::drawFooter(screen,shell.footer.left,shell.footer.right);
    assert(screen.labels.find(label)!=std::string::npos);
    screen.save(file);
  };
  for(int i=0;i<3;++i) send('\t');
  for(int i=0;i<3;++i) send(0,GROOVEPUTER_DOWN);
  draw("M RAM","ram-off.bmp");
  send('m'); send('m',{},true);
  draw("RAM 1/2","ram-boot.bmp");
  send('m');
  draw("RAM 2/2","ram-before.bmp");
  send('b'); send('b',{},true);
  draw("PRE FREE","ram-error.bmp");
  assert(screen.labels.find("20480")!=std::string::npos);
  send('M'); send('m');
  draw("8952","ram-after.bmp");
  send('m');
  draw("BLE DIAG  ERROR","ram-return.bmp");
  assert(screen.labels.find(std::string("FW ") + GroovePuterBuild::kVersion) != std::string::npos);
  assert(screen.labels.find("PRE FREE") != std::string::npos);
  send('B');
  draw("WAIT","ram-wait.bmp");
  assert(SimulatedBle::toggles==2);
  send('m'); send(0,GROOVEPUTER_UP); send(0,GROOVEPUTER_DOWN);
  draw("WAIT","ram-back.bmp");
  puts("PROJECT / MIDI input simulation: M pages, B, repeat, error, WAIT and exit PASS");
  // Re-encode SDL captures at the physical display's RGB565 precision.
  CardputerFrame frame;
  assert(frame.assignScreen(240,135,0));
  for(int i=1;i<argc;++i) {
    auto* src=SDL_LoadBMP(argv[i]);
    assert(src);
    auto* raw=SDL_ConvertSurfaceFormat(src,SDL_PIXELFORMAT_RGB565,0);
    assert(raw && raw->w==240 && raw->h==135 && raw->pitch==480);
    auto* rgb=static_cast<uint16_t*>(raw->pixels);
    frame.fill(0);
    for (int j=0;j<240*135;++j) frame.set(j,(rgb[j]>>8)|(rgb[j]<<8));
    for (int j=0;j<240*135;++j) assert(frame.indexedPixel(j)==uint16_t((rgb[j]>>8)|(rgb[j]<<8)));
    SDL_FreeSurface(raw);
    SDL_FreeSurface(src);
  }
  std::printf("PASS: %d input frames match RGB565 pixel for pixel\n",argc-1);
}
