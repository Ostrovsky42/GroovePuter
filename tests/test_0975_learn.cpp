#include "src/midi/midi_learn.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using LiveLearn::State;
int main() {
    State s;
    s.load();
    int level[2][5] = {{84,32,65,91,60},{22,32,65,91,60}};
    int writes=0;
    auto read=[&](int t,int p){return level[t][p];};
    auto apply=[&](int t,int p,int v){level[t][p]=v; ++writes;};
    auto cc=[&](int id,int v,int ch=0,int gen=2,int cable=0,int source=1,unsigned stamp=200){
        s.receive(source,gen,cable,ch,id,v,stamp,read,apply);
    };
    const int knobs[]={74,71,73,72,20,21,22,23,24,25,26,27};
    for(int k:knobs) cc(k,65);
    cc(7,127);
    assert(!writes);
    s.arm(0,100);
    for(int k:{1,64,80,81,94,120,121,122,123,124,125,126,127}) cc(k,1);
    cc(71,27,0,2,0,1,99);
    assert(s.waiting() && s.binding(0).cc==255);
    cc(74,25);
    assert(!s.waiting() && !writes && s.binding(0).cc==74);
    cc(74,84,1); cc(74,85,1); cc(74,84,0,2,1);
    cc(74,65); assert(!writes && s.direction(0)==1);
    cc(74,86); assert(level[0][0]==86);
    cc(74,88); assert(level[0][0]==88);
    level[0][0]=20; cc(74,89); assert(level[0][0]==20 && s.direction(0)==-1);
    s.arm(1,100); cc(74,12); assert(s.confirming());
    s.cancel(); assert(s.binding(0).cc==74 && s.binding(1).cc==255);
    s.arm(1,100); cc(74,12); s.confirm();
    assert(s.binding(0).cc==255 && s.binding(1).cc==74);
    s.arm(1,100,4); cc(23,87); s.cancel();
    assert(s.binding(1).param==1 && s.binding(1).cc==74);
    s.clear(1);
    s.setGroove(true);
    for(unsigned i=0;i<4;++i) assert(s.binding(i).cc==knobs[i]);
    s.setTarget(1); cc(74,22); cc(74,30); assert(level[1][0]==30);
    s.setTarget(0);
    s.setGroove(false); assert(s.binding(1).cc==255);
    s.arm(3,10,4); cc(23,127);
    assert(s.confirming() && s.masterLocked());
    cc(23,60); cc(23,127); assert(level[0][4]==60);
    s.confirm(); assert(!s.masterLocked());
    cc(23,0); assert(level[0][4]==60);
    cc(23,59); cc(23,127,0,2,0,1,20300);
    assert(level[0][4]>59 && level[0][4]<75);
    const int current=level[0][4];
    cc(23,0,0,3); cc(23,127,0,3); assert(s.masterLocked() && level[0][4]==current);
    State restart;
    restart.load(); assert(restart.masterLocked() && restart.binding(3).cc==23);
    restart.arm(3,12); restart.disconnect(); assert(!restart.waiting());
    // Profile switches and source changes revoke hardware consent.
    s.arm(0,5,4);
    cc(7,127,0,3);
    assert(s.confirming() && s.masterLocked());
    s.confirm();
    assert(s.binding(3).cc==255 && s.binding(0).cc==7);
    cc(7,current,0,3);
    cc(7,127,1,3,0,1,25000);
    cc(7,127,0,3,1,1,25000);
    assert(level[0][4]==current);
    cc(7,127,0,3,0,1,25000);
    assert(level[0][4]==current+4);
    s.selectProjectProfile(1);
    assert(s.masterLocked() && s.groove());
    s.selectProjectProfile(0);
    assert(!s.groove() && s.binding(0).cc==7 && s.masterLocked());
    s.arm(1,0xffffffe0u);
    cc(20,32,0,3,0,1,0xffffffd0u); assert(s.waiting());
    cc(20,32,0,3,0,1,0x10u); assert(!s.waiting());
    assert(s.binding(1).cc==20 && s.binding(1).param==1);
    s.selectProjectProfile(99);
    assert(s.binding(0).cc==255 && s.binding(1).cc==255 && s.masterLocked());
    s.selectProjectProfile(0);
    assert(s.binding(0).cc==7 && s.binding(1).cc==20);
    auto f=std::fopen(std::getenv("GROOVEPUTER_LEARN_PATH"),"wb");
    assert(f); std::fputs("bad",f); std::fclose(f);
    State damaged; damaged.load(); assert(damaged.masterLocked() && damaged.binding(3).cc==255);
    assert(setenv("GROOVEPUTER_LEARN_PATH","/dev/null/not-a-file",1)==0);
    damaged.setGroove(true);
    assert(std::strcmp(damaged.prompt(),"UNSAVED")==0);
    std::puts("MIDI Learn: PASS");
}
