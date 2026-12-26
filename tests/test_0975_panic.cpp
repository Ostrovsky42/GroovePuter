#define main originalDispatcherMain
#include "test_c9_midi_input_dispatcher.cpp"
#undef main
#include "src/input/global_panic.h"
int main() {
    MusicalEventRouter router; CaptureSink sink; assert(router.addSink(sink));
    auto io=readyUsbInput();
    MidiInputQueue queue; MidiInputParser p;
    p.reset({InputSource::Usb,io.usbInputGeneration()});
    MidiInputDispatcher d(router,io); assert(d.setConfig({true,MidiInputChannelMode::Single,0,MidiInputTarget::SynthA}));
    for(int i=0;i<100;i++) {
        uint8_t raw[]={9,144,60,100};assert(queue.tryPush(p.usbPacket(raw,10).input));
        d.service(queue);
        assert(queue.tryPush(p.usbPacket(raw,20).input));
        GlobalPanic::request();
        assert(GlobalPanic::drain(queue,d)); assert(!GlobalPanic::drain(queue,d));
        assert(!d.service(queue) && sink.events.back().type==MusicalEventType::NoteOff);
    }
    assert(sink.events.size()==200);
    ExternalNoteQueue ext;
    ext.externalNoteOn(60,100);
    ext.externalControlChange(74,100,PerformanceInputIdentity{1,1,0,74,0});
    GlobalPanic::request();
    assert(GlobalPanic::drain(queue,d));
    ext.externalNoteOn(62,100);
    ExternalNoteQueue::Event e{};
    int fresh=0;
    while(ext.pop(e)) if(GlobalPanic::current(e.panicEpoch)){++fresh;assert(e.note==62);}
    assert(fresh==1);
}
