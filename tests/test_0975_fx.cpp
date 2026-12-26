#include "src/state/fx_bank.h"
#include <cassert>
int main(){
    FxBank::Bank b;
    FxBank::Patch p{{127,12,34,56,78,90},7};
    b.store(0,p);assert(b.rename(0,"HALL ONE"));
    assert(!b.rename(0,"TOO LONG TO FIT"));
    b.copy(0,7);
    auto wire=b.encode();FxBank::Bank c;
    assert(c.decode(wire));assert(c.slots[7].patch.v[3]==56 && c.slots[7].patch.flags==7);
    assert(std::string(c.slots[7].name)=="HALL ONE");
    assert(!c.decode(wire+"1") && !c.slots[7].used);
    assert(c.decode("") && !c.slots[0].used);
}
