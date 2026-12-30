#include "seqtrak_drum_fixture.h"
#include <cstdio>
using namespace seqtrak;
static void notifyHit(Reader& r, unsigned lane, uint32_t now) {
  r.receive(Packet{{4,0xf0,0x43,0x10}},now,1);
  r.receive(Packet{{4,0x7f,0x1c,0x0c}},now,1);
  r.receive(Packet{{4,0x70,static_cast<uint8_t>(0x20+lane),0}},now,1);
  r.receive(Packet{{6,0,0xf7,0}},now,1);
}
int main() {
  Reader reader({true,true,true,true,0},0x3ffffu);
  assert(!reader.requestDrum(7) && !reader.requestDrum(255));
  for (unsigned lane=0;lane<7;++lane) {
    DrumPeer peer{};
    peer.lane=lane;
    peer.length=lane==6 ? 128 : lane==1 ? 13 : 16;
    peer.empty=lane==2;
    assert(reader.requestDrum(lane) && !reader.request(0));
    peer.finish(reader);
    const auto* s=reader.drumView();
    assert(!reader.view() && s && s->globalPart==lane && s->isDrum());
    assert(s->steps==peer.length && s->count==s->steps && s->project==2 && s->slot==1);
    assert(peer.requests==peer.length+12 && peer.types==2 && peer.steps==peer.length);
    assert(!s->hit(1) && !s->hit(128));
    assert(s->hit(0)==!peer.empty && s->hit(peer.length-1)==!peer.empty);
    if (!peer.empty) {
      const auto& n=s->raw[peer.length-1];
      assert(n[0]==60 && n[1]==100 && n[2]==2 && n[3]==58 && n[4]*128+n[5]==240);
    }
    for (unsigned op=0;op<6;++op) assert(!reader.applyEdit(s->revision,0,DeviceField(op),1));
    notifyHit(reader,(lane+1)%7,peer.now);
    assert(!reader.takeRefresh());
    notifyHit(reader,lane,peer.now);
    assert(reader.takeRefresh());
    reader.close();
    peer.pump(reader);
    assert(!reader.drumView());
  }
  {
    Reader pending({true,true,true,true,0});
    DrumPeer peer{};
    assert(pending.requestDrum(0));
    for (unsigned i=0;i<200 && peer.steps<2;++i) peer.pump(pending);
    assert(peer.steps==2);
    notifyHit(pending,1,peer.now);
    assert(pending.status()==SessionState::Reading);
    notifyHit(pending,0,peer.now);
    assert(pending.status()==SessionState::Stale && !pending.drumView());
  }
  using F=DrumPeer::Fault;
  for (auto fault : {F::Silence,F::Type,F::Retyped,F::Project,F::Slot,F::Length,F::Malformed,F::Play}) {
    Reader r({true,true,true,true,0});
    DrumPeer p{};
    p.fault=fault;
    assert(r.requestDrum(0));
    p.finish(r);
    assert(!r.drumView() && !r.view());
    const auto expected=fault==F::Silence ? SessionState::Timeout :
        fault==F::Type || fault==F::Malformed ? SessionState::Unsupported : SessionState::Stale;
    assert(r.status()==expected);
    if (fault==F::Type || fault==F::Play) assert(!p.steps);
  }
  Reader r({true,true,true,true,0});
  DrumPeer p{};
  assert(r.requestDrum(0));
  for (unsigned i=0;i<200 && !p.steps;++i) p.pump(r);
  assert(p.steps==1);
  p.pump(r,false);
  assert(!r.drumView() && r.status()==SessionState::Stale);
  std::puts("SEQTRAK drums: 7 lanes, exact rests, context, no writes PASS");
}
