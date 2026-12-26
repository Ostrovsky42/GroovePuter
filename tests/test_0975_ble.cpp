#define main runBaselineInputDispatcher
#include "test_c9_midi_input_dispatcher.cpp"
#undef main
#include "src/midi/ble_midi_input.h"
#include "src/midi/midi_learn.h"

int main() {
    const uint8_t data[] = {0xbf,0xfe,0x90,60,100,0xff,0xb0,74,65,
        0x80,71,65,73,65,72,65,0x81,0xf8,0x82,0x90,60,0};
    const uint8_t usb[][4] = {{9,144,60,100},{11,176,74,65},{11,176,71,65},
        {11,176,73,65},{11,176,72,65},{9,144,60,0}};
    auto io = readyUsbInput();
    MidiInputParser parser;
    parser.reset({InputSource::Usb,io.usbInputGeneration()});
    unsigned count=0;
    const auto compare=[&](const MidiInputEvent& e){
        assert(count < 6);
        const auto expected=parser.usbPacket(usb[count++],123);
        assert(expected.hasInput && e.kind==expected.input.kind && e.id.key==expected.input.id.key);
        assert(e.id.channel==expected.input.id.channel && e.velocity==expected.input.velocity);
        assert(e.id.source==InputSource::Ble && e.id.generation==3 && e.atMicros==123);
    };
    assert(decodeBleMidi(data,sizeof(data),3,123,compare) && count==6);
    assert(!decodeBleMidi(data,sizeof(data)-1,3,123,compare) && count==6);
    assert(!decodeBleMidi(nullptr,0,3,123,compare));
    const uint8_t sync[]={0x80,0x80,0xf8,0x81,0xfa,0x82,0xfc};
    assert(decodeBleMidi(sync,sizeof(sync),3,123,compare) && count==6);

    BleMidiInbox ble;
    MusicalEventRouter router;
    CaptureSink notes;
    assert(router.addSink(notes));
    ExternalNoteQueue ext;
    MidiInputQueue q;
    MidiInputDispatcher dispatch(router,io);
    dispatch.setPerformSink(&ext);
    MidiInputRoutingConfig config;
    config.enabled=config.multi=true;
    config.routes[0][0]=RouteA;
    config.routes[1][0]=RouteB;
    assert(dispatch.setConfig(config));
    const uint8_t press[]={0x80,0x80,0x90,60,100};
    assert(!ble.receive(press,sizeof(press),1));
    ble.link(true);
    assert(q.tryPush(parser.usbPacket(usb[0],1).input));
    assert(ble.receive(press,sizeof(press),1));
    ble.drain(io,q);
    assert(dispatch.service(q)==2 && notes.events.size()==2);
    assert(notes.events[0].target==MusicalEventTarget::SynthA);
    assert(notes.events[1].target==MusicalEventTarget::SynthB);
    auto old=ble.session();
    assert(ble.receive(press,sizeof(press),1));
    ble.link(false); ble.link(true);
    ble.drain(io,q);
    assert(!io.acceptsInputIdentity(InputSource::Ble, old));
    assert(!dispatch.service(q) && notes.events.size()==3);
    assert(notes.events.back().target==MusicalEventTarget::SynthB &&
           notes.events.back().type==MusicalEventType::NoteOff);
    assert(q.tryPush(parser.usbPacket(usb[5],2).input));
    dispatch.service(q);
    assert(notes.events.size()==4 && notes.events.back().target==MusicalEventTarget::SynthA);

    // COMPUTER: no USB note/CC echo, independent BLE notes and controls.
    io.setRoutes({false,false,true,true});
    parser.reset({InputSource::Usb,io.usbInputGeneration()});
    for (auto& packet:usb) assert(q.tryPush(parser.usbPacket(packet,123).input));
    assert(ble.receive(data,sizeof(data),123));
    ble.drain(io,q);
    assert(dispatch.service(q)==12 && notes.events.size()==6);
    ExternalNoteQueue::Event e{};
    LiveLearn::State learn;
    learn.load();
    learn.setGroove(true,3);
    int writes=0;
    auto read=[](int,int){return 65;};
    auto apply=[&](int,int,int v){assert(v==65);++writes;};
    for (int i=0;i<4;++i) {
        assert(ext.pop(e) && e.input.source==3 && e.controller==usb[1+i][2]);
        assert(learn.receive(e.input.source,e.input.generation,0,0,e.controller,e.velocity,123,read,apply));
    }
    assert(!ext.pop(e) && writes==4);
    assert(!learn.receive(3,ble.session(),0,0,7,127,150,read,apply));
    learn.arm(3,155,LiveLearn::kMaster);
    assert(learn.receive(3,ble.session(),0,0,7,127,160,read,apply));
    assert(learn.confirming() && learn.masterLocked());
    learn.confirm();
    assert(!learn.masterLocked());
    assert(!learn.receive(1,8,0,0,7,127,170,read,apply));
    assert(!learn.masterLocked() && writes==4);
    learn.disconnectSource(1);
    assert(!learn.masterLocked());
    learn.disconnectSource(3);
    assert(learn.masterLocked() && !learn.waiting() && writes==4);
    learn.setGroove(false);
    learn.setGroove(true,1);
    assert(learn.at(0).source==1 && learn.at(3).source==3 && learn.at(3).param==LiveLearn::kMaster);
    learn.setGroove(false);
    learn.setGroove(true,3);
    assert(learn.at(0).source==3);
    LiveLearn::State restored;
    restored.load();
    assert(restored.masterLocked() && restored.at(3).source==3 && restored.at(0).source==3);
    assert(!restored.receive(1,8,0,0,7,127,200,read,apply));
    restored.arm(0,210);
    assert(restored.receive(3,ble.session(),0,0,18,65,215,read,apply));
    assert(!restored.waiting() && restored.binding(0).cc==18 && restored.binding(0).source==3);
    assert(restored.receive(3,ble.session(),0,0,18,5,216,read,apply));
    assert(restored.direction(0)==1);
    assert(!restored.receive(1,8,0,0,35,5,217,read,apply));
    restored.disconnectSource(1);
    assert(restored.direction(0)==1); // USB traffic cannot disturb BLE pickup
    restored.arm(1,220);
    restored.disconnectSource(3);
    assert(!restored.waiting() && restored.direction(0)==0);
    // Malformed packets and a full radio ring invalidate BLE owners, even if
    // the lost write contained a Note Off. Old packets never re-trigger.
    assert(ble.receive(press,sizeof(press),200));
    ble.drain(io,q); dispatch.service(q);
    assert(ble.receive(data,sizeof(data)-1,210));
    ble.drain(io,q); dispatch.service(q);
    assert(ble.malformed==1 && notes.events.size()==8);
    for(unsigned i=0;i<BleMidiInbox::kCapacity;++i) assert(ble.receive(press,sizeof(press),220));
    assert(!ble.receive(press,sizeof(press),221));
    ble.drain(io,q); ble.drain(io,q);
    assert(ble.drops==1 && !dispatch.service(q) && notes.events.size()==8);
}
