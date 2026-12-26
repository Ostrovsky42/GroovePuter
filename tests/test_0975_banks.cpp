#include "src/midi/midi_learn.h"
#include <cassert>
int main(){
 using namespace LiveLearn;
 State s;
 s.load(); s.setGroove(true);
 int levels[24]={}; int n=0;
 auto cc=[&](int id,int v){
 s.receive(1,1,0,0,id,v,100000,[&](int,int p){return levels[p];},
 [&](int,int p,int val){levels[p]=val;++n;});};
 cc(23,127); assert(!n && s.masterLocked());
 cc(24,0);cc(24,81);assert(s.bank()==1 && levels[5]==81);
 cc(20,0);cc(20,83);assert(s.bank()==2 && levels[9]==83);
 cc(26,0);cc(26,99);assert(levels[7]==99);
 cc(74,0);cc(74,94);assert(levels[0]==94 && s.bank()==0);
 s.setGroove(false);s.setBank(3);s.arm(0,1);cc(74,1);cc(74,0);cc(74,99);
 assert(levels[12]==99);
 s.setBank(4);s.arm(0,1);cc(74,1);cc(74,0);cc(74,48);assert(levels[16]==48);
 State r;r.load();assert(r.bank()==4 && r.binding(0).cc==74);
 assert(thirds(42)==0 && thirds(43)==1 && thirds(84)==1 && thirds(85)==2);
}
