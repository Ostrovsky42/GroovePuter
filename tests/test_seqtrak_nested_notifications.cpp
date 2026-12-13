#include "src/midi/seqtrak/reader.h"
#include <cassert>
#include <cstdio>
using namespace seqtrak;
struct Fake {
  Assembler rx{0};
  Frame response{};
  std::array<uint8_t,8> note{{0,60,0,60,100,64,0,120}};
  unsigned changes{}, writePackets{};
  uint8_t project{};
  bool writing{}, corruptVerify{};
  bool send(Packet p) {
    if (p.bytes[0] == 4 && p.bytes[1] == 0xf0 && p.bytes[3] == 0x10) writing = true;
    if (writing) ++writePackets;
    if (rx.consume(p) != AssembleResult::Complete) return true;
    const Frame f = rx.frame();
    if (f.bytes[2] == 0x10) {
      assert(f.size == 18 && f.bytes[6] == 0x73);
      for (int i=0; i<8; ++i) note[i]=f.bytes[9+i];
      ++changes;
      writing=false;
      return true;
    }
    assert(f.bytes[2] == 0x30);
    response = f; response.bytes[2] = 0x10; response.size = 9;
    if (f.bytes[6] == 0x75) {
      if (f.bytes[8] == 0) {
        auto replyNote=note;
        if (changes && corruptVerify) ++replyNote[5];
        for (auto b:replyNote) response.bytes[response.size++]=b;
      }
    } else if (f.bytes[8] == 0x16) {
      response.bytes[response.size++]=0; response.bytes[response.size++]=16;
    } else if (f.bytes[6] == 1 && f.bytes[8] == 0x15)
      response.bytes[response.size++]=project;
    else response.bytes[response.size++]=0;
    response.bytes[response.size++]=0xf7;
    return true;
  }
  void deliver(Reader& r, unsigned t) {
    if (!response.size) return;
    for (unsigned i=0;i<response.size;i+=3) {
      const unsigned n=response.size-i;
      Packet p{}; p.bytes[0]=n>3 ? 4 : 4+n;
      for (unsigned j=0;j<3 && j<n;++j) p.bytes[j+1]=response.bytes[i+j];
      r.receive(p,t,1);
    }
    response={};
  }
};
int main(){
for(int m=0;m<3;++m){
Reader r({true,true,true,true,0},0x1ffu); Fake d; unsigned now=0, statuses=0;Frame f{};bool injected=false;
auto step=[&](){
r.service(now,1,true,true,true,[&](Packet p){return d.send(p);});
if(d.response.size==18) f=d.response;
bool status=d.response.size==11 && d.response.bytes[8]==0x20;
d.deliver(r,now++);
if(status && ++statuses==5){
 injected=true;d.note[3]=77;f.bytes[12]=77;
 if(m==0){f.bytes[11]=1;d.note[2]=1;d.response=f;d.deliver(r,now++);}
 else if(m==1){f.bytes[6]=0x73;d.response=f;d.deliver(r,now++);}
 else for(unsigned i=0;i<15;i+=3)r.receive(Packet{{4,f.bytes[i],f.bytes[i+1],f.bytes[i+2]}},now,1);
}
if(m==2&&injected){injected=false; r.receive(Packet{{4,0xf0,0x43,0x10}},now,1);r.receive(Packet{{4,0x7f,0x1c,0x0c}},now,1);r.receive(Packet{{4,1,0x10,0x20}},now,1);r.receive(Packet{{6,0,0xf7,0}},now,1);}
};
assert(r.request(0));while(r.status()==SessionState::Reading)step();
assert(r.applyEdit(r.view()->revision,0,DeviceField::Gate,1));
while(!r.editFinished()&&now<70000)step();
assert(d.changes==0 && !r.editSucceeded() && d.note[3]==77);
}}
