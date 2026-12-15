#include "src/midi/seqtrak/reader.h"
#include <cassert>
#include <cstdio>
using namespace seqtrak;
struct Fake {
  Assembler rx{0};
  Frame response{};
  std::array<uint8_t,8> note{{0,60,0,60,100,64,0,120}};
  unsigned changes{}, writePackets{};
  uint8_t project{}, slot{}, steps{16};
  bool writing{}, corruptVerify{};
  bool send(Packet p) {
    if (p.bytes[0] == 4 && p.bytes[1] == 0xf0 && p.bytes[3] == 0x10) writing = true;
    if (writing) ++writePackets;
    if (rx.consume(p) != AssembleResult::Complete) return true;
    const Frame f = rx.frame();
    if (f.bytes[2] == 0x10) {
      if (f.bytes[6] == 0x30) {
        assert(f.size == 12 && f.bytes[7] == 0x5a && f.bytes[8] == 0x16);
        steps = uint8_t(f.bytes[9]*128 + f.bytes[10]);
      } else {
        assert(f.size == 18 && f.bytes[6] == 0x73);
        for (int i=0; i<8; ++i) note[i]=f.bytes[9+i];
      }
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
      response.bytes[response.size++]=steps / 128; response.bytes[response.size++]=steps % 128;
    } else if (f.bytes[6] == 0x30 && f.bytes[8] == 0x0f)
      response.bytes[response.size++]=slot;
    else if (f.bytes[6] == 1 && f.bytes[8] == 0x15)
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
int main() {
  // Sampler command 8 is distinct from close and every mutation stays denied.
  {
    Reader r({true,true,true,true,0,false,true}, 0x3ffffu);
    Fake d;
    unsigned now=0;
    assert(r.request(3));
    for (; now < 1500 && !r.view(); ++now) {
      r.service(now,1,true,true,true,[&](Packet p){ return d.send(p); });
      d.deliver(r,now);
    }
    assert(r.view() && r.view()->localPart == 3 && r.view()->globalPart == 10);
    for (unsigned field=0; field<6; ++field)
      assert(!r.applyEdit(r.view()->revision,0,DeviceField(field),1));
    assert(d.writePackets == 0);
  }
  // Each sampler permission grants exactly one field, independently of synth bits.
  for (unsigned allowed=0; allowed<6; ++allowed) {
    Reader r({true,true,true,true,0,false,true}, 1u << (18 + allowed));
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    assert(r.request(3));
    for (; now<1500 && !r.view();) step();
    assert(r.view() && r.view()->localPart == 3);
    for (unsigned field=0; field<6; ++field)
      if (field != allowed) assert(!r.applyEdit(r.view()->revision,0,DeviceField(field),1));
    assert(r.applyEdit(r.view()->revision,0,DeviceField(allowed),1));
  }
  // End-to-end sampler gate change, verification and exactly one change frame.
  {
    Reader r({true,true,true,true,0,false,true}, 0xffffffu);
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    assert(r.request(3));
    for (; now<1500 && !r.view();) step();
    assert(r.view() && r.view()->localPart == 3);
    assert(r.applyEdit(r.view()->revision,0,DeviceField::Gate,1));
    for (; now<5000 && !r.editFinished();) step();
    assert(r.editSucceeded() && r.view() && r.view()->raw[0][7] == 112);
    assert(d.changes == 1 && d.writePackets == 6);
  }
  {
    Reader r({true,true,true,true,0,false,true}, 0xfffffffu);
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    assert(r.request(3));
    for (; now<1500 && !r.view();) step();
    assert(r.view() && r.view()->steps == 16);
    assert(r.applyEdit(r.view()->revision, 0, DeviceField::Length, 128, 0));
    for (; now<5000 && !r.editFinished();) step();
    assert(r.editSucceeded() && r.view() && r.view()->steps == 128);
    assert(d.changes == 1 && d.writePackets == 4);
  }
  // The audio task sometimes publishes while the dispatcher samples it.
  // A missed read must neither send nor discard an otherwise stable snapshot.
  {
    Reader r({true,true,true,true,0},0x3ffffu);
    Fake d;
    unsigned sent=0;
    auto send=[&](Packet p){ ++sent; return d.send(p); };
    assert(r.request(0));
    unsigned now=0;
    for (;now<500 && !r.view();++now) {
      const auto before=sent;
      const bool missed=now%3==0;
      r.serviceStopped(now,1,true,true,true,missed,!missed,send);
      if (missed) assert(sent==before);
      d.deliver(r,now);
    }
    assert(r.view() && !d.changes);
    const auto revision = r.view()->revision;
    const auto before=sent;
    r.serviceStopped(now++,1,true,true,true,true,false,send);
    assert(r.view() && r.view()->revision==revision && sent==before);
    r.serviceStopped(now++,1,true,true,true,false,true,send);
    assert(r.applyEdit(revision,0,DeviceField::Gate,1));
    r.serviceStopped(now++,1,true,true,true,true,false,send);
    assert(sent==before);
    r.serviceStopped(now++,1,true,true,true,false,false,send);
    assert(!r.view() && !d.changes && r.editFinished() && !r.editSucceeded());
    assert(r.request(0));
    r.serviceStopped(now,1,true,true,true,true,false,send);
    r.serviceStopped(now+100,1,true,true,true,true,false,send);
    assert(!r.view() && r.status()!=SessionState::Reading && sent==before);
  }
  // A noisy endpoint must not hold a manual retry in the quiet period forever.
  {
    Reader r({true,true,true,true,0});
    Fake d;
    unsigned t=0;
    auto send=[&](Packet p){ return d.send(p); };
    assert(r.request(0));
    while (t < 800 && r.status()==SessionState::Reading)
      r.service(t++,1,true,true,true,send);
    assert(r.status()==SessionState::Timeout);
    d.response={};
    assert(r.request(0));
    for (unsigned i=0;i<1200 && !r.view();++i) {
      if (i<Session::kTimeoutMs && i%5==0) {
        d.response.bytes={0xf0,0x43,0x10,0x7f,0x1c,0x0c,0x30,0x58,0x0f,0,0xf7};
        d.response.size=11;
        d.deliver(r,t);
      }
      r.service(t,1,true,true,true,send);
      d.deliver(r,t++);
    }
    assert(r.view() && !d.changes);
    for (int slot : {0,1}) {
      d.response.bytes={0xf0,0x43,0x10,0x7f,0x1c,0x0c,0x30,0x57,0x0f,uint8_t(slot),0xf7};
      d.response.size=11;
      d.deliver(r,t++);
      assert(r.takeRefresh()==(slot!=0));
    }
  }
  // Every part/field permission is independent and defaults to denied.
  for (unsigned part=0; part<3; ++part) for (unsigned allowed=0; allowed<6; ++allowed) {
    Reader r({true,true,true,true,0},1u << (9*(allowed/3)+part*3+allowed%3));
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    assert(r.request(part));
    while (r.status()==SessionState::Reading && now<500) step();
    assert(r.view());
    for (unsigned field=0;field<6;++field) {
      if (field!=allowed)
        assert(!r.applyEdit(r.view()->revision,0,DeviceField(field),1));
    }
    assert(r.applyEdit(r.view()->revision,0,DeviceField(allowed),1));
  }
  // No flag means no edits. Permissions on another part grant nothing here.
  for (unsigned part=0; part<3; ++part) for (unsigned maskCase=0;maskCase<13;++maskCase) {
    unsigned other = (part + 1 + (maskCase > 6 ? 1 : 0)) % 3;
    uint32_t mask = maskCase == 0 ? 0 : 1u << (9*(((maskCase-1)%6)/3)+other*3+(maskCase-1)%3);
    Reader r({true,true,true,true,0},mask); Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    assert(r.request(part));
    while (r.status()==SessionState::Reading && now<500) step();
    assert(r.view());
    for(unsigned field=0;field<6;++field)
      assert(!r.applyEdit(r.view()->revision,0,DeviceField(field),1));
    assert(d.changes==0);
  }
  Reader reader({true,false,false,true,0},0x1ffu);
  Fake device;
  assert(reader.request(0));
  unsigned t=0;
  while (reader.status()==SessionState::Reading && t<500) {
    reader.service(t,1,true,true,true,[&](Packet p){return device.send(p);});
    device.deliver(reader,t++);
  }
  assert(reader.view() && reader.view()->count==1);
  assert(reader.applyEdit(reader.view()->revision,0,DeviceField::Gate,1));
  while (!reader.editFinished() && t<2000) {
    reader.service(t,1,true,true,true,[&](Packet p){return device.send(p);});
    device.deliver(reader,t++);
  }
  assert(reader.editSucceeded() && device.changes==1);
  assert(reader.view() && reader.view()->raw[0][6]==1 && reader.view()->raw[0][7]==112);
  assert(reader.applyEdit(reader.view()->revision,0,DeviceField::Gate,1));
  reader.cancelEdit();
  reader.service(t++,1,true,true,true,[&](Packet packet){return device.send(packet);});
  assert(reader.editFinished() && !reader.editSucceeded() && !reader.editUnknown());
  // Every USB fragment is rejected once, then retried in place.
  {
    Reader r({true,false,false,true,0},0x1ffu); Fake d; unsigned now=0;
    bool rejected[6]{};
    auto step=[&](){
      r.service(now,1,true,true,true,[&](Packet p){
        const bool isWrite=d.writing || (p.bytes[0]==4 && p.bytes[1]==0xf0 && p.bytes[3]==0x10);
        if (isWrite && d.writePackets<6 && !rejected[d.writePackets]) {
          rejected[d.writePackets]=true; return false;
        }
        return d.send(p);
      });
      d.deliver(r,now++);
    };
    assert(r.request(0));
    while (r.status()==SessionState::Reading && now<500) step();
    assert(r.view() && r.applyEdit(r.view()->revision,0,DeviceField::Gate,1));
    while (!r.editFinished() && now<3000) step();
    assert(r.editSucceeded() && d.changes==1 && d.writePackets==6);
    for(bool seen:rejected) assert(seen);
  }
  // Disconnect after each accepted write fragment. No implicit resend is allowed.
  for (unsigned cut=0; cut<6; ++cut) {
    Reader interrupted({true,false,false,true,0},0x1ffu);
    Fake target;
    assert(interrupted.request(0));
    unsigned now=0;
    auto service = [&](bool connected) {
      interrupted.service(now,1,connected,true,true,[&](Packet packet){return target.send(packet);});
      target.deliver(interrupted,now++);
    };
    while (interrupted.status()==SessionState::Reading && now<500) service(true);
    assert(interrupted.view());
    assert(interrupted.applyEdit(interrupted.view()->revision,0,DeviceField::Gate,1));
    // cut=0 interrupts while checking, the rest after accepted fragments.
    if (cut) while (target.writePackets<cut && now<2000) service(true);
    else service(true);
    interrupted.invalidate();
    assert(interrupted.partial() == (cut > 0));
    assert(interrupted.editFinished() && !interrupted.editSucceeded());
    assert(interrupted.editUnknown()==(cut>0));
    const auto sent=target.writePackets;
    for (int i=0;i<100;++i) service(false);
    assert(target.writePackets==sent);
  }
  // A timeout before any read packet is accepted must not lock the USB wire.
  {
    Reader r({true,false,false,true,0},0x1ffu); Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    assert(r.request(0));
    while (r.status()==SessionState::Reading && now<500) step();
    assert(r.view() && r.applyEdit(r.view()->revision,0,DeviceField::Gate,1));
    for (unsigned i=0;i<55;++i)
      r.service(now++,1,true,true,false,[&](Packet){assert(false);return false;});
    assert(!r.partial());
  }
  // Default policy denies all edits.
  {
    Reader r({true,false,false,true,0}); Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    assert(r.request(0));
    while (r.status()==SessionState::Reading && now<500) step();
    assert(r.view() && !r.applyEdit(r.view()->revision,0,DeviceField::Gate,1));
  }
  // Direct close before dispatcher accepts APPLY is a completed cancellation.
  {
    Reader r({true,false,false,true,0},0x1ffu); Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    assert(r.request(0));
    while (r.status()==SessionState::Reading && now<500) step();
    assert(r.view() && r.applyEdit(r.view()->revision,0,DeviceField::Gate,1));
    r.close(); step();
    assert(r.editFinished() && !r.editSucceeded() && !r.editUnknown() && d.changes==0);
  }
  // Closing before dispatcher accepts APPLY is a completed cancellation.
  {
    Reader r({true,false,false,true,0},0x1ffu); Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    assert(r.request(0));
    while (r.status()==SessionState::Reading && now<500) step();
    assert(r.view() && r.applyEdit(r.view()->revision,0,DeviceField::Gate,1));
    r.cancelEdit(); r.close(); step();
    assert(r.editFinished() && !r.editSucceeded() && !r.editUnknown());
    assert(d.changes==0 && d.writePackets==0);
  }
  // Cancel posted before the dispatcher accepted APPLY.
  {
    Reader r({true,false,false,true,0},0x1ffu); Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    assert(r.request(0));
    while (r.status()==SessionState::Reading && now<500) step();
    assert(r.view() && r.applyEdit(r.view()->revision,0,DeviceField::Gate,1));
    r.cancelEdit(); step();
    assert(r.editFinished() && !r.editSucceeded() && !r.editUnknown());
  }
  // Nested input SysEx during a partial write is UNKNOWN and keeps USB blocked.
  {
    Reader r({true,false,false,true,0},0x1ffu); Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    assert(r.request(0));
    while (r.status()==SessionState::Reading && now<500) step();
    assert(r.view() && r.applyEdit(r.view()->revision,0,DeviceField::Gate,1));
    while (d.writePackets<1 && now<2000) step();
    assert(d.writePackets==1);
    r.receive(Packet{{4,0xf0,0x43,0x10}},now++,1);
    r.receive(Packet{{4,0xf0,0x43,0x10}},now++,1);
    step();
    assert(r.editFinished() && r.editUnknown() && r.partial());
    assert(d.writePackets==1);
  }
  // RX corruption after the first TX packet must keep the wire locked until detach.
  {
    Reader r({true,false,false,true,0},0x1ffu); Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    assert(r.request(0));
    while (r.status()==SessionState::Reading && now<500) step();
    assert(r.view() && r.applyEdit(r.view()->revision,0,DeviceField::Gate,1));
    while (d.writePackets<1 && now<2000) step();
    assert(d.writePackets==1);
    r.receive(Packet{{4,1,2,3}},now++,1);
    r.close();
    step();
    assert(r.editFinished() && r.editUnknown() && r.partial());
    r.cancelEdit(); step();
    assert(r.editFinished() && r.editUnknown() && r.partial());
    if (r.engaged()) r.service(now++,1,false,false,true,[&](Packet p){return d.send(p);});
    assert(!r.partial());
  }
  // An unsolicited PLAY after final STOP must cancel before 0x73.
  {
    Reader r({true,false,false,true,0},0x1ffu); Fake d; unsigned now=0, statuses=0;
    auto step=[&](){
      r.service(now,1,true,true,true,[&](Packet p){return d.send(p);});
      const bool status = d.response.size==11 && d.response.bytes[8]==0x20;
      Frame reply=d.response;
      d.deliver(r,now++);
      if (status && ++statuses==5) {
        d.response=reply; d.response.bytes[9]=1; d.deliver(r,now++);
        d.project=1;
      }
    };
    assert(r.request(0));
    while (r.status()==SessionState::Reading && now<500) step();
    assert(r.view() && r.applyEdit(r.view()->revision,0,DeviceField::Gate,1));
    while (!r.editFinished() && now<4000) step();
    assert(statuses==5 && d.changes==0 && r.editFinished() && !r.editSucceeded());
  }
  // VERIFIED must survive Start in the same RX batch as the final response.
  {
    Reader r({true,false,false,true,0},0x1ffu); Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    assert(r.request(0));
    while (r.status()==SessionState::Reading && now<500) step();
    assert(r.view() && r.applyEdit(r.view()->revision,0,DeviceField::Gate,1));
    unsigned finalSteps=0;
    while (now<4000 && !r.editFinished()) {
      r.service(now,1,true,true,true,[&](Packet p){return d.send(p);});
      bool isSteps = d.changes && d.response.size && d.response.bytes[8]==0x16;
      d.deliver(r,now++);
      if (isSteps && ++finalSteps==2) { r.invalidate(); break; }
    }
    assert(finalSteps==2 && r.editFinished() && r.editSucceeded());
  }
  // If verification fails, a concurrent Start must retain UNKNOWN.
  {
    Reader r({true,false,false,true,0},0x1ffu); Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    assert(r.request(0));
    while (r.status()==SessionState::Reading && now<500) step();
    assert(r.view() && r.applyEdit(r.view()->revision,0,DeviceField::Gate,1));
    d.corruptVerify=true;
    while (!d.changes && now<2000) step();
    assert(d.changes==1);
    while (!r.editFinished() && now<4000) {
      r.service(now,1,true,true,true,[&](Packet p){return d.send(p);});
      const bool mismatched = d.response.size == 18 && d.response.bytes[6] == 0x75;
      d.deliver(r,now++);
      if (mismatched) r.invalidate();
      if (!r.engaged()) break;
    }
    assert(r.editFinished() && r.editUnknown());
    assert(!r.request(2)); // Wrong part must never resolve UNKNOWN.
    assert(r.request(0));
    d.corruptVerify = false;
    d.project = 1; // Same part and pattern in a different project.
    for (unsigned end = now + 2500; now < end; ) step();
    assert(r.editUnknown() && !r.view());
    d.project = 0;
    d.slot = 1;
    assert(r.request(0));
    for (unsigned end = now + 2500; now < end; ) step();
    assert(r.editUnknown() && !r.view());
    d.slot = 0;
    assert(r.request(0));
    for (unsigned end = now + 2500; now < end && r.editUnknown(); ) step();
    assert(!r.editUnknown() && r.view() && r.view()->project == 0 && r.view()->slot == 0);
  }
  std::puts("hardware reader simulation PASS");
}
