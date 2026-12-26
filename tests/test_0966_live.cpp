#include "src/generation/idiom/genre_idiom.h"
#include "src/input/live_parameter.h"
#include "src/midi/midi_input_parser.h"
#include <cassert>
SerialMock Serial;
SDMock SD;
int main(){
    using namespace GroovePuterMidi;
    MiniAcid engine(44100.f,nullptr);
    engine.init();
    GenreIdiom::Request req{};
    GenreIdiom::IdiomLevel level{};
    int variants=0;
    for(unsigned i=0;i<32;i++){
        req.deckSeed=1975;req.press=i;req.salt=13+i;req.level=1;
        GroovePuterState::liveChaos=0;
        const auto original=GenreIdiom::ideaPlanFor(req,level);
        GroovePuterState::liveChaos=100;
        const auto varied=GenreIdiom::ideaPlanFor(req,level);
        assert(varied.interactionShape==original.interactionShape);
        assert(varied.idea==GenreIdiom::ideaPlanFor(req,level).idea);
        variants+=varied.idea!=original.idea;
        req.level=0;
        assert(GenreIdiom::ideaPlanFor(req,level).idea==original.idea);
    }
    assert(variants>0);
    GroovePuterState::liveChaos=0;
    puts("Generator Chaos, fixed seed, protected shape and P1: PASS");
    engine.setSynthEngine(0,"TB303");
    engine.set303ParameterNormalized(TB303ParamId::Cutoff,84.f/127,0);
    auto& s=LiveLearn::state();
    MusicalEventRouter router;
    MidiIoState io;
    io.setRoutes({true,false,false,false});
    io.requestUsbRole(UsbRole::Host); io.boot(); io.usbAttached(); io.usbReady(true,false);
    MidiInputParser parser; parser.reset({InputSource::Usb,io.usbInputGeneration()});
    MidiInputQueue q; ExternalNoteQueue sink; MidiInputDispatcher d(router,io);
    d.setPerformSink(&sink);
    d.setConfig({true,MidiInputChannelMode::Single,0,MidiInputTarget::SynthA});
    uint32_t stamp=1;
    auto send=[&](uint8_t cc,uint8_t value){
        uint8_t bytes[]={11,176,cc,value};
        assert(q.tryPush(parser.usbPacket(bytes,stamp+=25000).input));
        d.service(q);
        ExternalNoteQueue::Event e{};
        assert(sink.pop(e)); LiveLearn::deliver(engine,e);
    };
    auto filter=[&]{return LiveLearn::readParameter(engine,0,0);};
    assert(filter()==84);
    float vol=engine.mainVolume();
    s.arm(0,1); send(74,65); send(74,66); assert(filter()==84);
    send(74,84); send(74,85); assert(filter()==85);
    send(7,127); send(23,0); assert(engine.mainVolume()==vol);
    s.setParam(3,4); s.arm(3,1); send(23,127); assert(s.confirming()); s.confirm();
    send(23,LiveLearn::readParameter(engine,0,4)); send(23,127);
    assert(!LiveLearn::applyLiveParameter(engine,{0,4},127,LiveLearn::ChangeOrigin::Automation));
    assert(engine.mainVolume()>vol && engine.persistedMasterVolume()==vol);
    auto& r=KnobMotion::recorder();
    uint8_t targets[]={0,1,2,4};
    r.arm(1,0,targets,15);
    ProjectTransportBlockSnapshot pos{};pos.valid=pos.playing=true;
    LiveLearn::serviceMotion(engine,pos);
    assert(r.recording());
    send(74,85);send(74,30);
    pos.phaseQ16=32768;LiveLearn::serviceMotion(engine,pos);send(74,90);
    pos.phaseQ16=0;pos.barCounter=1;LiveLearn::serviceMotion(engine,pos);
    assert(r.take.count==2 && filter()==30);
    pos.phaseQ16=16384;LiveLearn::serviceMotion(engine,pos);assert(filter()==60);
    r.cancel();
    engine.setSynthEngine(0,"WAVEMORPH");
    assert(LiveLearn::readParameter(engine,0,2)==-1);
    auto& scenes = engine.sceneManager();
    scenes.currentScene().learnProfile=255;
    const auto legacy=scenes.dumpCurrentScene();
    assert(legacy.find("learnProfile")==std::string::npos);
    scenes.currentScene().learnProfile=1;
    scenes.currentScene().knobMotion=r.take.encode();
    const auto saved=scenes.dumpCurrentScene();
    scenes.currentScene().learnProfile=0;
    assert(scenes.loadScene(saved));
    assert(scenes.currentScene().knobMotion==r.take.encode());
    assert(scenes.currentScene().learnProfile==1);
    assert(scenes.loadScene(legacy));
    assert(scenes.currentScene().learnProfile==255);
    assert(scenes.loadSceneJson(saved));
    assert(scenes.currentScene().learnProfile==1);
    puts("CC USB -> SYN A, pickup, master and engine switch: PASS");
}
