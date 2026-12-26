#include "src/midi/project_transport_timeline.h"
// Linked SDL integration. Only the packet transports are simulated. Run in a
// scratch directory with GROOVEPUTER_LEARN_PATH pointing at an empty test file.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "sdl_display.h"
#include "src/input/live_parameter.h"
#include "src/midi/ble_midi_input.h"
#include "src/platform/cardputer_midi_settings_session.h"
#include "src/ui/pages/perform_page.h"
#include "src/ui/midi_learn_view.h"

SerialMock Serial;
SDMock SD;
using namespace GroovePuterMidi;

struct RadioScreen final : SDLDisplay {
    RadioScreen() : SDLDisplay(240,135,"BLE MIDI replay") {}
    std::string labels;
    void drawText(int x,int y,const char* t) override {
        if (y>=16 && y<109) {
            assert(x>=0 && x+textWidth(t)<=240 && y+fontHeight()<=109);
            labels+=t;
            labels+=' ';
        }
        SDLDisplay::drawText(x,y,t);
    }
    void capture(PerformPage& page,const char* filename,const char* expected) {
        labels.clear();
        UI::UiShellFrameModel shell{};
        UI::beginShellFrameModel(shell);
        page.draw(*this);
        UI::endShellFrameModel();
        LayoutManager::drawHeader(*this,"BLE SIM",120,"PERFORM",false);
        LayoutManager::drawFooter(*this,shell.footer.left,shell.footer.right);
        assert(labels.find("CC74")!=std::string::npos && labels.find("CUTOFF")!=std::string::npos);
        assert(labels.find(expected)!=std::string::npos);
        auto* r=SDL_GetRenderer(SDL_GetWindowFromID(1));
        assert(r && SDL_GetRenderTarget(r));
        auto* s=SDL_CreateRGBSurfaceWithFormat(0,240,135,32,SDL_PIXELFORMAT_ARGB8888);
        assert(s && !SDL_RenderReadPixels(r,nullptr,s->format->format,s->pixels,s->pitch));
        assert(!SDL_SaveBMP(s,filename));
        SDL_FreeSurface(s);
    }
};

struct RadioNotes final : IMusicalEventSink {
    std::vector<MusicalEvent> events;
    void handleMusicalEvent(const MusicalEvent& event) override {
        if (event.source==MusicalEventSource::MidiInput) events.push_back(event);
    }
};

int main() {
    if (!std::getenv("GROOVEPUTER_LEARN_PATH"))
        assert(setenv("GROOVEPUTER_LEARN_PATH","radio-session.settings",1)==0);
    RadioScreen screen;
    screen.begin();
    MiniAcid engine(44100.f,nullptr);
    engine.init();
    engine.setSynthEngine(0,"TB303");
    MusicalEventRouter router;
    RadioNotes notes;
    assert(router.addSink(notes));
    PerformanceKeyboard keyboard(router);
    PerformPage page(screen,engine,keyboard);
    MidiIoState io;
    io.setRoutes({true,false,false,false});
    io.requestUsbRole(UsbRole::Host);
    io.boot(); io.usbAttached(); io.usbReady(true,false);
    MidiInputParser usb;
    usb.reset({InputSource::Usb,io.usbInputGeneration()});
    BleMidiInbox radio;
    radio.link(true);
    MidiInputQueue queue;
    ExternalNoteQueue remote;
    MidiInputDispatcher dispatch(router,io);
    dispatch.setPerformSink(&remote);
    MidiInputRoutingConfig config{};
    config.enabled=config.multi=true;
    config.routes[0][0]=RouteA;
    config.routes[1][0]=RouteB;
    assert(GroovePuterPlatform::setCardputerMidiInputRoutingConfig(config));
    assert(dispatch.setConfig(config));
    auto& learn=LiveLearn::state();
    learn.setTarget(0);
    learn.setBank(0);
    auto key=[&](char c) {
        UIEvent e{};
        e.event_type=GROOVEPUTER_KEY_DOWN;
        e.key=c;
        assert(page.handleEvent(e));
    };
    for(int i=0;i<5;++i) key('\t');
    key('\n');
    assert(GroovePuterUi::midiLearnOpen());
    uint32_t us=micros()+1000;
    auto drain=[&] {
        radio.drain(io,queue);
        dispatch.service(queue);
        ExternalNoteQueue::Event e{};
        while(remote.pop(e)) {
            assert(e.hasInputIdentity && e.controlChange);
            if (!io.acceptsInputIdentity(InputSource(e.input.source),e.input.generation)) continue;
            assert(config.route(e.input.source,e.input.channel));
            LiveLearn::deliver(engine,e);
        }
    };
    auto send=[&](bool ble,uint8_t status,uint8_t id,uint8_t value) {
        us+=25000;
        if (ble) {
            const uint32_t ms=us/1000;
            const uint8_t encoded[]={uint8_t(0x80|((ms>>7)&63)),uint8_t(0x80|(ms&127)),
                                     status,id,value};
            assert(radio.receive(encoded,sizeof(encoded),us));
        } else {
            const uint8_t raw[]={uint8_t(status>>4),status,id,value};
            const auto parsed=usb.usbPacket(raw,us);
            assert(parsed.hasInput && queue.tryPush(parsed.input));
        }
        drain();
    };
    auto filter=[&] {return LiveLearn::readParameter(engine,0,0);};
    const auto vol=engine.mainVolume();
    const uint8_t usbId=uint8_t(InputSource::Usb), bleId=uint8_t(InputSource::Ble);
    // GrooveFM v1 virtual capture: C4 down/up and K1-K4, channel 1.
    const uint8_t capture[][3]={{0x90,60,100},{0x80,60,0},{0xb0,74,65},
                               {0xb0,71,65},{0xb0,73,65},{0xb0,72,65}};
    for(bool ble:{false,true}) {
        learn.setGroove(true,ble?bleId:usbId);
        engine.set303ParameterNormalized(TB303ParamId::Cutoff,84.f/127,0);
        notes.events.clear();
        for(const auto& m:capture) send(ble,m[0],m[1],m[2]);
        assert(notes.events.size()==2 && notes.events[0].type==MusicalEventType::NoteOn);
        assert(notes.events[1].type==MusicalEventType::NoteOff);
        assert(notes.events[0].target==(ble?MusicalEventTarget::SynthB:MusicalEventTarget::SynthA));
        assert(filter()==84 && learn.direction(0)==1);
        if (ble) screen.capture(page,"ble-pickup.bmp","084");
        send(!ble,0xb0,74,85); // same CC/channel, wrong physical source
        assert(filter()==84 && learn.direction(0)==1);
        send(ble,0xb0,74,84);
        send(ble,0xb0,74,96);
        assert(filter()==96 && learn.direction(0)==0);
        if (ble) screen.capture(page,"ble-applied.bmp","096");
        send(ble,0xb0,7,127);
        assert(engine.mainVolume()==vol);
    }
    // The v1 file contains raw MIDI messages from the sender's simulator.
    // Replay its bytes through USB and wrap the same messages in BLE timestamps.
    if (const char* path=std::getenv("GROOVEFM_V1_CAPTURE")) {
        constexpr int param[]={0,1,2,3,9,10,11,4,5,6,7,8};
        for(bool ble:{false,true}) {
            learn.setGroove(true,ble?bleId:usbId);
            auto* fp=std::fopen(path,"r");
            assert(fp);
            char row[128];
            assert(std::fgets(row,sizeof(row),fp));
            int n=0;
            while (std::fgets(row,sizeof(row),fp)) {
                unsigned cc,value,status,id,v;
                assert(n<12 && std::sscanf(row,"%*s %*s %u %u %x %x %x",
                       &cc,&value,&status,&id,&v)==5);
                assert(status==0xb0 && id==cc && value==v);
                auto read=[&]{return LiveLearn::readParameter(engine,0,param[n]);};
                assert(read()>=0 && read()<=127);
                // Meet pickup at the current value before sending the captured turn.
                send(ble,status,id,read());
                send(ble,status,id,v);
                assert(engine.mainVolume()==vol && learn.masterLocked());
                if (id!=23) {
                    int expected=v;
                    if (id==24 || id==26) expected=LiveLearn::scale7(LiveLearn::thirds(v),2);
                    if (id==27) expected=LiveLearn::scale7((v*25+63)/127,25);
                    assert(learn.bank()==(n<4?0:n<8?2:1));
                    assert(std::abs(read()-expected)<=1);
                }
                ++n;
            }
            assert(n==12 && !std::ferror(fp));
            std::fclose(fp);
            std::printf("GrooveFM v1 TSV %s: 11 controls + CC23 blocked: PASS\n",
                        ble?"BLE simulation":"USB");
        }
    }
    learn.setBank(0);
    learn.setGroove(false);
    learn.arm(3,us,LiveLearn::kMaster);
    send(true,0xb0,7,127);
    assert(learn.confirming() && learn.masterLocked() && engine.mainVolume()==vol);
    learn.confirm();
    send(true,0xb0,7,LiveLearn::readParameter(engine,0,LiveLearn::kMaster));
    send(false,0xb0,7,127);
    assert(!learn.masterLocked() && engine.mainVolume()==vol);
    send(true,0xb0,7,127);
    const float adjusted=engine.mainVolume();
    assert(adjusted>vol && engine.persistedMasterVolume()==vol);
    notes.events.clear();
    send(false,0x90,60,100);
    send(true,0x90,60,100);
    const auto old=radio.session();
    radio.link(false);
    drain();
    learn.disconnectSource(bleId);
    assert(learn.masterLocked() && !io.acceptsInputIdentity(InputSource::Ble,old));
    assert(notes.events.size()==3 && notes.events.back().type==MusicalEventType::NoteOff &&
           notes.events.back().target==MusicalEventTarget::SynthB);
    radio.link(true);
    send(true,0xb0,7,0);
    send(true,0xb0,7,127);
    assert(engine.mainVolume()==adjusted && learn.masterLocked());
    send(false,0x90,60,0);
    assert(notes.events.size()==4 && notes.events.back().type==MusicalEventType::NoteOff &&
           notes.events.back().target==MusicalEventTarget::SynthA);
    puts("SDL GrooveFM v1 USB/BLE packet replay, pickup 84->96, Master and ownership: PASS");

    // Deterministic transport time, not a radio or wall-clock benchmark.
    struct ArpTrace final : IMusicalEventSink {
        unsigned attacks{}, releases{};
        void handleMusicalEvent(const MusicalEvent& e) override {
            if(e.source!=MusicalEventSource::Arpeggiator) return;
            attacks+=e.type==MusicalEventType::NoteOn;
            releases+=e.type==MusicalEventType::NoteOff;
        }
    } trace;
    assert(router.addSink(trace));
    config.routes[0][0]=config.routes[1][0]=RoutePerform;
    assert(dispatch.setConfig(config));
    keyboard.setEnabled(true);
    keyboard.setNoteModeEnabled(true);
    PerformanceInputIdentity pedal{radio.session(),bleId,0,64,0};
    assert(keyboard.externalSustain(true,pedal) && keyboard.externalSustainDown());
    assert(keyboard.externalSustain(false,pedal) && !keyboard.externalSustainDown());
    pedal.source=4;
    assert(!keyboard.externalSustain(true,pedal));
    keyboard.setArpeggiatorEnabled(true);
    auto& timeline=projectTransportTimeline();
    constexpr unsigned frames=30*60*60;
    constexpr uint8_t knobs[]={74,71,73,72};
    for(bool ble:{false,true}) {
        learn.setGroove(true,ble?bleId:usbId);
        timeline.resetPublisher();
        timeline.publishBlock(0,400,0.f,120.f,24000.f,false);
        keyboard.setTransportPlaying(true);
        trace.attacks=trace.releases=0;
        unsigned delivered=0,edges=0;
        size_t highWater=0;
        for(unsigned frame=0;frame<frames;++frame) {
            uint32_t now=uint32_t(uint64_t(frame)*1000000/60)+1;
            timeline.publishBlock(frame+1,400,(frame%120)*16.f/120,120.f,24000.f,true);
            const unsigned ms=now/1000;
            uint8_t batch[32]{uint8_t(128|((ms>>7)&63))};
            size_t length=1;
            auto push=[&](uint8_t status,uint8_t id,uint8_t value) {
                if(ble) {
                    batch[length++]=uint8_t(128|(ms&127));batch[length++]=status;
                    batch[length++]=id;batch[length++]=value;
                } else {
                    const uint8_t raw[]={uint8_t(status>>4),status,id,value};
                    auto parsed=usb.usbPacket(raw,now);
                    assert(parsed.hasInput && queue.tryPush(parsed.input));
                }
            };
            for(unsigned k=0;k<4;k++) push(0xb0,knobs[k],(frame+k*13)%128);
            if(frame%60==0 || frame%60==45)
                for(uint8_t pitch:{60,64,67})push(0x90,pitch,frame%60==0?96:0);
            if(ble) {
                assert(radio.receive(batch,length,now));
                radio.drain(io,queue);
            }
            highWater=std::max(highWater,queue.approximateSize());
            dispatch.service(queue);
            ExternalNoteQueue::Event e{};
            while(remote.pop(e)) {
                if(e.controlChange) {
                    assert(LiveLearn::deliver(engine,e));
                    ++delivered;
                } else {
                    if(e.on) assert(keyboard.externalNoteOn(e.note,e.velocity,e.input));
                    else assert(keyboard.externalNoteOff(e.note,e.input));
                    ++edges;
                }
            }
            keyboard.service(now);
            if(frame%60==59) assert(!keyboard.externalHeldCount());
        }
        keyboard.setTransportPlaying(false);
        assert(delivered==frames*4 && edges==frames/60*6);
        assert(trace.attacks && trace.attacks==trace.releases);
        assert(!queue.droppedNoteOnCount() && !queue.droppedOptionalCount() &&
               !queue.droppedCriticalCount() && !remote.dropped() && !radio.drops);
        for(int k=0;k<4;k++)
            assert(abs(LiveLearn::readParameter(engine,0,k)-int((frames-1+k*13)%128))<=1);
        std::printf("30 min logical %s: %u CC, %u note edges, %u arp pairs, max queue %zu, drops 0, final values OK: PASS\n",
                    ble?"BLE":"USB",delivered,edges,trace.attacks,highWater);
    }
    // Same control-loop release order as GroovePuter.ino. Keep one USB
    // key depressed through ten BLE pedal/chord connection losses.
    keyboard.setArpeggiatorEnabled(false);
    auto consumeNotes=[&] {
        radio.drain(io,queue);
        dispatch.service(queue);
        ExternalNoteQueue::Event event{};
        while(remote.pop(event)) {
            assert(event.hasInputIdentity);
            if(!io.acceptsInputIdentity(InputSource(event.input.source),event.input.generation)) continue;
            if(event.sustain) keyboard.externalSustain(event.on,event.input);
            else if(event.on) assert(keyboard.externalNoteOn(event.note,event.velocity,event.input));
            else assert(keyboard.externalNoteOff(event.note,event.input));
        }
    };
    auto usbKey=[&](uint8_t velocity) {
        const uint8_t bytes[]={9,0x90,48,velocity};
        assert(queue.tryPush(usb.usbPacket(bytes,++us).input));
        consumeNotes();
    };
    usbKey(96);
    for(int i=0;i<10;i++) {
        const uint8_t chord[]={0x80,0x80,0xb0,64,127,0x81,0x90,60,96,
                               0x82,0x90,64,96,0x83,0x90,67,96};
        assert(radio.receive(chord,sizeof(chord),++us));
        consumeNotes();
        assert(keyboard.externalHeldCount()==4 && keyboard.externalSustainDown());
        const auto session=radio.session();
        // Queue one more attack and lose the session before dispatch.
        assert(radio.receive(chord,sizeof(chord),++us));
        radio.link(false);
        assert(keyboard.releaseExternalInput(bleId,session)==3);
        learn.disconnectSource(bleId);
        radio.link(true);
        consumeNotes();
        assert(!keyboard.externalSustainDown() && keyboard.externalHeldCount()==1);
        assert(learn.masterLocked() && !io.acceptsInputIdentity(InputSource::Ble,session));
    }
    usbKey(0);
    assert(!keyboard.externalHeldCount() && !keyboard.heldCount());
    puts("Ten BLE reconnects with sustain, chord and held USB note: PASS");
}
