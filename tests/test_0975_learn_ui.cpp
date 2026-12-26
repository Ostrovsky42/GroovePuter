#include <cassert>
#include "src/input/performance_control.h"
#include <cstdio>
#include <string>
#include "sdl_display.h"
#include "src/input/live_parameter.h"
#include "src/ui/pages/perform_page.h"
#include "src/ui/midi_learn_view.h"
#include "src/midi/midi_learn.h"
#include "src/platform/cardputer_midi_settings_session.h"

SerialMock Serial;
SDMock SD;

struct Screen : SDLDisplay {
    Screen() : SDLDisplay(240,135,"Learn") {}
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
        auto* renderer = SDL_GetRenderer(SDL_GetWindowFromID(1));
        assert(renderer && SDL_GetRenderTarget(renderer));
        auto* surface = SDL_CreateRGBSurfaceWithFormat(0,240,135,32,SDL_PIXELFORMAT_ARGB8888);
        assert(surface);
        assert(!SDL_RenderReadPixels(renderer,nullptr,surface->format->format,surface->pixels,surface->pitch));
        assert(!SDL_SaveBMP(surface,path));
        SDL_FreeSurface(surface);
    }
};
int main() {
    Screen gfx;
    gfx.begin();
    MiniAcid engine(44100.f,nullptr);
    MusicalEventRouter router;
    PerformanceKeyboard keyboard(router);
    PerformPage page(gfx,engine,keyboard);
    auto send = [&](char c, KeyScanCode code=KeyScanCode{}, bool repeat=false) {
        UIEvent e{};
        e.event_type=GROOVEPUTER_KEY_DOWN;
        e.key=c;
        e.scancode=code;
        e.repeat=repeat;
        assert(page.handleEvent(e));
    };
    auto frame = [&]{
        gfx.labels.clear();
        UI::UiShellFrameModel shell{};
        UI::beginShellFrameModel(shell);
        page.draw(gfx);
        UI::endShellFrameModel();
        LayoutManager::drawHeader(gfx,"TEST",120,"PERFORM",false);
        LayoutManager::drawFooter(gfx,shell.footer.left,shell.footer.right);
    };
    for (int i=0;i<5;++i) send('\t');
    frame();
    assert(gfx.labels.find("LEARN")!=std::string::npos);
    send(0,GROOVEPUTER_RIGHT);
    assert(GroovePuterPlatform::cardputerMidiInputRoutingConfig().enabled);
    send('\n');
    assert(GroovePuterUi::midiLearnOpen());
    auto& state=LiveLearn::state();
    if(!state.groove()) send('p');
    frame();
    assert(gfx.labels.find("CC74")!=std::string::npos);
    assert(gfx.labels.find("CC72")!=std::string::npos);
    gfx.save("learn.bmp");
    send('f');send('s');send('\n');send('n');send('h');send('a');send('l');send('l');send('\n');
    send('c');send(0,GROOVEPUTER_DOWN);send('\n');frame();gfx.save("fxbank.bmp");
    auto& fx=engine.sceneManager().currentScene().liveFx;
    assert(fx.slots[1].used && std::string(fx.slots[1].name)=="hall");
    engine.tempoDelay(0).setMix(1);send('\n');
    for(int i=0;i<12;i++)LiveLearn::serviceSpace(engine,nullptr);
    assert(LiveLearn::captureSpace(engine).v[0]==fx.slots[1].patch.v[0]);send(27);
    send('l');send('r');frame();gfx.save("automation.bmp");
    assert(KnobMotion::recorder().armed && KnobMotion::recorder().bars==2);
    send('r');send('l');send('l');send('l');
    assert(KnobMotion::recorder().bars==1 && !KnobMotion::recorder().armed);
    const char* banks[]={"SOUND","GEN","MIX","FX","PERF","EUCLID"};
    for(int b=1;b<=6;++b){
        send('b'); frame(); assert(state.bank()==b%6);
        assert(gfx.labels.find(banks[b%6])!=std::string::npos);
        gfx.save((std::string(banks[b%6])+".bmp").c_str());
    }
    auto apply=[&](int p,int v){
        assert(LiveLearn::applyLiveParameter(engine,{0,uint8_t(p)},v,LiveLearn::ChangeOrigin::Local));
    };
    apply(5,81);apply(7,99);
    assert(int(GroovePuterState::generationLiveliness())==1 && int(GroovePuterState::currentGenerationLevel())==2);
    apply(21,127); apply(20,95); apply(22,119); apply(21,17);
    assert(keyboard.euclideanLength()==3 && keyboard.euclideanPulses()==3 && keyboard.euclideanRotation()==2);
    for(int p=8;p<24;++p) for(int v:{0,64,127}){
        if(p==18 && keyboard.arpeggiatorEnabled())continue;
        apply(p,v);
        int result=LiveLearn::readParameter(engine,0,p);assert(result>=0 && result<=127);
    }
    assert(engine.tempoDelay(0).feedbackValue()<=.95f);
    send('\t');
    assert(state.target()==1);
    send('p');
    assert(!state.groove());
    send(0,GROOVEPUTER_DOWN);
    send('\n');
    assert(state.armedRow()==1);
    frame();
    gfx.save("waiting.bmp");
    send(27);
    assert(GroovePuterUi::midiLearnOpen() && state.armedRow()<0);
    send(0,GROOVEPUTER_LEFT);
    assert(state.binding(1).param==1);
    send(0,GROOVEPUTER_LEFT);
    frame(); assert(gfx.labels.find("MASTER")!=std::string::npos);
    frame();
    const int before=LiveLearn::readParameter(engine,1,LiveLearn::kMaster);
    GroovePuterMidi::ExternalNoteQueue::Event cc{};
    cc.controlChange=cc.hasInputIdentity=true;
    cc.input.source=1;
    cc.controller=7;
    cc.velocity=127;
    assert(!LiveLearn::deliver(engine,cc));
    send('\n');
    cc.stampUs=micros()+10;
    assert(LiveLearn::deliver(engine,cc));
    assert(state.confirming() && state.masterLocked());
    send('\n',KeyScanCode{},true);
    assert(state.confirming() && state.masterLocked());
    frame();
    assert(gfx.labels.find("MASTER? ENTER")!=std::string::npos);
    gfx.save("master.bmp");
    send('\n');
    assert(!state.masterLocked() && state.binding(1).cc==7);
    assert(LiveLearn::readParameter(engine,1,LiveLearn::kMaster)==before);
    cc.velocity=before;
    cc.stampUs+=25000;
    assert(LiveLearn::deliver(engine,cc));
    cc.velocity=before>63 ? 0 : 127;
    cc.stampUs+=25000;
    assert(LiveLearn::deliver(engine,cc));
    const int after=LiveLearn::readParameter(engine,1,LiveLearn::kMaster);
    assert(after!=before && std::abs(after-before)<=4);
    send('p');
    send('x');
    assert(state.binding(1).cc==255 && state.binding(0).cc==74);
    send('\n');
    page.onExit();
    assert(!GroovePuterUi::midiLearnOpen() && state.armedRow()<0);
    send(0,GROOVEPUTER_DOWN);
    send('\n');
    send('p');
    frame();
    assert(gfx.labels.find("MULTI")!=std::string::npos && gfx.labels.find("DRUMS")!=std::string::npos);
    gfx.save("multi.bmp");
    send('\t');
    send(0,GROOVEPUTER_UP);
    send(0,GROOVEPUTER_LEFT);
    send('\n');
    auto config = GroovePuterPlatform::cardputerMidiInputRoutingConfig();
    assert(config.multi && config.routes[0][9]==GroovePuterMidi::RouteDrums);
    assert(config.routes[1][15]==GroovePuterMidi::RouteCC);
    send('\n');
    send('p');
    send(27);
    assert(config==GroovePuterPlatform::cardputerMidiInputRoutingConfig());
    send(0,GROOVEPUTER_DOWN);
    send('\n');
    assert(!GroovePuterPlatform::cardputerMidiInputRoutingConfig().stepEntry);
    PerformanceInputIdentity sender{2,1,2,80,0};
    PerformanceIntent toggle{};
    for (uint8_t cc : {80,81}) {
        sender.inputNote = cc;
        assert(GroovePuterPerformance::makeGenericMidiToggleIntent(cc,127,sender,toggle));
        assert(keyboard.dispatchIntent(toggle));
    }
    assert(keyboard.latchEnabled() && keyboard.arpeggiatorEnabled());
    keyboard.service(1000000);
    keyboard.externalSustain(true,sender);
    for (uint8_t note : {60,64,67}) {
        sender.inputNote=note;
        assert(keyboard.externalNoteOn(note,100,sender));
    }
    assert(keyboard.externalHeldCount()==3);
    keyboard.service(1100000);
    for (uint8_t note : {60,64,67}) {
        sender.inputNote=note;
        assert(keyboard.externalNoteOff(note,sender));
    }
    keyboard.service(1300000);
    assert(!keyboard.externalHeldCount() && keyboard.latchedCount()==3);
    keyboard.externalSustain(false,sender);
    assert(keyboard.latchEnabled());
    puts("PERFORM > INPUT > LEARN / MULTI / ARP SDL: PASS");
}
