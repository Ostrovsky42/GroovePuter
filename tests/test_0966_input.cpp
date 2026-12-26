#define main baselineMain
#include "test_c9_midi_input_dispatcher.cpp"
#undef main
int main() {
    MusicalEventRouter router;
    auto io=readyUsbInput();
    MidiInputParser parser;
    parser.reset({InputSource::Usb,io.usbInputGeneration()});
    ExternalNoteQueue ext;
    MidiInputQueue q;
    MidiInputDispatcher dispatcher(router,io);
    dispatcher.setPerformSink(&ext);
    dispatcher.setConfig({true,MidiInputChannelMode::Single,0,MidiInputTarget::SynthA});
    CaptureSink notes;
    assert(router.addSink(notes));
    const uint8_t capture[][4] = {
        {9,144,60,100},{11,176,74,65},{11,176,71,65},
        {11,176,73,65},{11,176,72,65},{8,128,60,0}};
    for (auto& packet : capture) assert(q.tryPush(parser.usbPacket(packet,100).input));
    assert(dispatcher.service(q)==6);
    assert(notes.events.size()==2 && notes.events.back().type==MusicalEventType::NoteOff);
    ExternalNoteQueue::Event ccEvent{};
    for (int n=0;n<4;n++) assert(ext.pop(ccEvent) && ccEvent.controlChange && ccEvent.velocity==65);
    assert(!ext.pop(ccEvent));
    const uint8_t knobs[][2] = {{74,94},{71,46},{73,18},{72,81},{20,83},{21,68},
                                {22,105},{23,91},{24,81},{25,32},{26,99},{27,58}};
    for (const auto& k : knobs) {
        const uint8_t packet[]={11,176,k[0],k[1]};
        assert(q.tryPush(parser.usbPacket(packet,110).input));
    }
    assert(dispatcher.service(q)==12);
    bool seen[128]={};
    while(ext.pop(ccEvent)) {
        assert(ccEvent.controlChange && !seen[ccEvent.controller]);
        for (const auto& k : knobs)
            if (ccEvent.controller==k[0]) seen[k[0]]=ccEvent.velocity==k[1];
    }
    for (const auto& k : knobs) assert(seen[k[0]]);
    assert(notes.events.size()==2);
    for (int cc : {74,71,73,72,20,21,22,23,24,25,26,27,7,80,81}) {
        for(int ch : {0,1}) {
            uint8_t packet[]={11,uint8_t(176+ch),uint8_t(cc),65};
            assert(q.tryPush(parser.usbPacket(packet,12345).input));
            dispatcher.service(q);
            ExternalNoteQueue::Event e{};
            if(ch || cc>=80) {assert(!ext.pop(e));continue;}
            assert(ext.pop(e) && e.controlChange && e.controller==cc && e.velocity==65);
            assert(e.stampUs==12345);
        }
    }
}
