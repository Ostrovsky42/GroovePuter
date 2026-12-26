#include "src/performance/knob_automation.h"
#include <cassert>
using namespace KnobMotion;
int main(){
    Recorder r; uint8_t params[]={0,1,2,4};
    r.arm(1,0,params,15);
    r.advance(2);assert(!r.recording());
    r.advance(96);assert(r.recording());
    r.manual(0,0,5,96);r.manual(0,0,10,96);r.manual(0,0,100,106);
    r.manual(0,4,30,110);
    r.advance(192);
    assert(r.take.count==2 && r.take.at(0,5)==55 && r.take.at(3,5)<0);
    auto wire=r.take.encode(); Take copy;assert(copy.decode(wire));assert(copy.at(0,5)==55);
    assert(!copy.decode(wire+"x"));
    r.arm(4,0,params,15);r.advance(288);r.advance(384);
    for(int n=0;n<260;n++){r.manual(0,0,((n&1)?100:0),384+n);}
    assert(r.full && r.take.count==2);
    r.clear();assert(!r.take.count);r.undo();assert(r.take.count==2);
    r.arm(1,0,params,1);r.cancel();assert(!r.recording() && !r.armed);
}
