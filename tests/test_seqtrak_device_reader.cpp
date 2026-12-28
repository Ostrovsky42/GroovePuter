#include "src/midi/seqtrak/reader.h"
#include <cassert>
#include <cstdio>
using namespace seqtrak;
struct Fake {
  Assembler rx{0};
  Frame response{};
  std::array<uint8_t,8> note{{0,60,0,60,100,64,0,120}};
  unsigned changes{}, writePackets{}, statusReads{};
  std::array<uint8_t, 8> addition{};
  bool removed{};
  uint8_t project{}, slot{}, steps{16}, playing{};
  bool writing{}, corruptVerify{}, silent{}, foreignFirst{};
  Frame foreign{};  // delivered as its own SysEx before the answer
  // Frame bookkeeping on the wire: every started frame must close, and none may
  // start while another is still open (that is a cut frame left without its EOX).
  unsigned starts{}, completes{}, orphans{};
  bool send(Packet p) {
    if (p.bytes[0] == 4 && p.bytes[1] == 0xf0) {
      ++starts;
      if (rx.inProgress()) ++orphans;
    }
    if (p.bytes[0] == 4 && p.bytes[1] == 0xf0 && p.bytes[3] == 0x10) writing = true;
    if (writing) ++writePackets;
    if (rx.consume(p) != AssembleResult::Complete) return true;
    ++completes;
    const Frame f = rx.frame();
    if (f.bytes[2] == 0x30 && f.bytes[6] == 1 && f.bytes[7] == 0x10 && f.bytes[8] == 0x20) ++statusReads;
    if (f.bytes[2] == 0x10) {
      if (f.bytes[6] == 0x72) {
        assert(f.size == 18 && !addition[4]);
        for (unsigned i = 0; i < 8; ++i) addition[i] = f.bytes[9+i];
      } else if (f.bytes[6] == 0x74) {
        assert(f.size == 10 && !removed && f.bytes[8] == 0);
        removed = true;
      } else if (f.bytes[6] == 0x30) {
        assert(f.size == 12 && (f.bytes[7] == 0x57 || f.bytes[7] == 0x5a) && f.bytes[8] == 0x16);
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
      if (f.bytes[8] == 1 && addition[4]) {
        for (auto b : addition) response.bytes[response.size++] = b;
      } else if (f.bytes[8] == 0 && !removed) {
        auto replyNote=note;
        if (changes && corruptVerify) ++replyNote[5];
        for (auto b:replyNote) response.bytes[response.size++]=b;
      }
    } else if (f.bytes[8] == 0x16 || f.bytes[8] == 0x18) {
      response.bytes[response.size++]=steps / 128; response.bytes[response.size++]=steps % 128;
    } else if (f.bytes[6] == 0x30 && f.bytes[8] == 0x0f)
      response.bytes[response.size++]=slot;
    else if (f.bytes[6] == 1 && f.bytes[8] == 0x15)
      response.bytes[response.size++]=project;
    else if (f.bytes[6] == 1 && f.bytes[7] == 0x10 && f.bytes[8] == 0x20)
      response.bytes[response.size++]=playing;
    else response.bytes[response.size++]=0;
    response.bytes[response.size++]=0xf7;
    if (foreignFirst && f.bytes[6] == 1 && f.bytes[7] == 0x10 && f.bytes[8] == 0x20) {
      // A parameter notification for another address arrives before the answer.
      foreign = Frame{};
      const uint8_t notice[] = {0xf0,0x43,0x10,0x7f,0x1c,0x0c,0x01,0x10,0x21,0x01,0xf7};
      for (uint8_t b : notice) foreign.bytes[foreign.size++] = b;
    }
    if (silent) response={};
    return true;
  }
  static void sendFrame(Reader& r, const Frame& f, unsigned t, unsigned generation = 1) {
    for (unsigned i=0;i<f.size;i+=3) {
      const unsigned n=f.size-i;
      Packet p{}; p.bytes[0]=n>3 ? 4 : 4+n;
      for (unsigned j=0;j<3 && j<n;++j) p.bytes[j+1]=f.bytes[i+j];
      if (r.engaged()) r.receive(p,t,generation);  // the USB dispatcher drops SysEx when not engaged
    }
  }
  void deliver(Reader& r, unsigned t) {
    if (foreign.size) { sendFrame(r, foreign, t); foreign = Frame{}; }
    if (!response.size) return;
    sendFrame(r, response, t);
    response={};
  }
};
// Cut the cable after each USB packet, including requests during preflight
// and readback. A complete outgoing message can still have a missing reply.
static void testEditDisconnects() {
  unsigned cuts = 0;
  for (const auto field : {DeviceField::Gate, DeviceField::Pitch, DeviceField::Velocity,
                           DeviceField::Move, DeviceField::Add, DeviceField::Delete,
                           DeviceField::Length}) {
    for (unsigned cut = 1; ; ++cut) {
      Reader r({true, false, false, true, 0}, 0xfffffffu);
      Fake peer;
      const auto original = peer.note;
      unsigned now = 0, packets = 0;
      auto send = [&](Packet p) { ++packets; return peer.send(p); };
      assert(r.request(0));
      while (!r.view() && now < 500) {
        r.service(now, 1, true, true, true, send);
        peer.deliver(r, now++);
      }
      assert(r.view());
      const auto revision = r.view()->revision;
      const int delta = field == DeviceField::Add ? 4 : field == DeviceField::Length ? 32 : 1;
      assert(r.applyEdit(revision, field == DeviceField::Add ? 1 : 0, field, delta));
      packets = 0;
      while (!r.editFinished() && now < 3000) {
        r.service(now, 1, true, true, true, send);
        if (packets == cut) break;
        peer.deliver(r, now++);
      }
      if (packets < cut) {
        assert(r.editSucceeded() && peer.changes == 1);
        break;
      }
      ++cuts;
      const auto late = peer.response;
      peer.response = {};
      r.service(++now, 1, false, false, true, send);
      assert(!r.view() && !r.editSucceeded() && r.editFinished());
      assert(r.editUnknown() == (peer.writePackets != 0));
      const unsigned written = peer.writePackets;
      peer.rx.reset();
      peer.writing = false;
      r.service(++now, 2, true, true, true, send);
      assert(!r.applyEdit(revision, 0, DeviceField::Gate, 1));
      auto read = [&] {
        assert(r.request(0));
        for (unsigned i = 0; i < 500 && r.status() == SessionState::Reading; ++i) {
          r.service(++now, 2, true, true, true, send);
          if (!peer.response.size) continue;
          // A queued answer from the previous USB session cannot complete a pull.
          Fake::sendFrame(r, late, now, 1);
          if (peer.response.bytes[6] == 0x75 && peer.response.size == 18) {
            auto stale = peer.response;
            ++stale.bytes[13];  // same event address but a different velocity
            Fake::sendFrame(r, stale, now, 1);
          }
          Fake::sendFrame(r, peer.response, now, 2);
          peer.response = {};
        }
      };
      if (r.editUnknown()) {
        peer.slot = 1;
        read();
        assert(!r.view() && r.editUnknown());
        peer.slot = 0;
      }
      read();
      const auto* view = r.view();
      assert(view && view->usbGeneration == 2 && !r.editUnknown() && !r.editSucceeded());
      assert(view->count == 1u + bool(peer.addition[4]) - peer.removed);
      if (!peer.removed) assert(view->raw[0] == peer.note);
      if (field == DeviceField::Add || field == DeviceField::Length) assert(peer.note == original);
      assert(view->steps == peer.steps);
      if (peer.addition[4]) {
        assert(view->raw[1] == peer.addition);
        std::array<uint8_t, 8> out{};
        assert(DeviceEdit::previewDetailed(*view, view->count, DeviceField::Add, 4, out) ==
               PreviewError::SamePitchOverlap);
      }
      assert(peer.writePackets == written && peer.changes <= 1);
    }
  }
  std::printf("SEQTRAK disconnected after %u synth TX packet boundaries PASS\n", cuts);
}

int main() {
  testEditDisconnects();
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
      r.serviceStopped(now,1,true,true,true,missed,!missed,false,send);
      if (missed) assert(sent==before);
      d.deliver(r,now);
    }
    assert(r.view() && !d.changes);
    const auto revision = r.view()->revision;
    const auto before=sent;
    r.serviceStopped(now++,1,true,true,true,true,false,false,send);
    assert(r.view() && r.view()->revision==revision && sent==before);
    r.serviceStopped(now++,1,true,true,true,false,true,false,send);
    assert(r.applyEdit(revision,0,DeviceField::Gate,1));
    r.serviceStopped(now++,1,true,true,true,true,false,false,send);
    assert(sent==before);
    r.serviceStopped(now++,1,true,true,true,false,false,false,send);
    assert(!r.view() && !d.changes && r.editFinished() && !r.editSucceeded());
    assert(r.request(0));
    r.serviceStopped(now,1,true,true,true,true,false,false,send);
    r.serviceStopped(now+100,1,true,true,true,true,false,false,send);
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
  // SEQTRAK playing: the read stops Stale with the reason, nothing is polled
  // until the screen watches, then one status read about every second.
  {
    Reader r({true,true,true,true,0,false,true}, 0);
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    d.playing = 1;
    assert(r.request(0));
    for (; now<1500 && r.status()==SessionState::Reading;) step();
    assert(r.status()==SessionState::Stale && r.devicePlaying() && !r.probeLost());
    unsigned quiet = d.statusReads;
    for (unsigned end=now+3000; now<end;) step();
    assert(d.statusReads==quiet);
    r.setStatusWatch(true);
    unsigned base = d.statusReads;
    for (unsigned end=now+10000; now<end;) step();
    const unsigned polls = d.statusReads - base;
    assert(polls >= 8 && polls <= 11); // about once a second, never a storm
    assert(r.devicePlaying() && r.status()==SessionState::Stale && !r.takeDeviceStopped());
    // The device stops: the next poll reports it once, and a normal read follows.
    d.playing = 0;
    bool stopped = false;
    for (unsigned end=now+2500; now<end && !stopped;) { step(); stopped = r.takeDeviceStopped(); }
    assert(stopped && !r.devicePlaying() && !r.takeDeviceStopped());
    r.setStatusWatch(false);
    assert(r.request(0));
    for (unsigned end=now+5000; now<end && !r.view();) step();
    assert(r.view() && r.status()==SessionState::Ready);
    // A read in progress or a clean Ready state is never polled.
    r.setStatusWatch(true);
    quiet = d.statusReads;
    for (unsigned end=now+3000; now<end;) step();
    assert(d.statusReads==quiet);
    r.setStatusWatch(false);
  }
  // No answer: the poll backs off (about 0.75 s, 3.5 s, 8.25 s), shows the fallback,
  // and recovers once the device answers again.
  {
    Reader r({true,true,true,true,0,false,true}, 0);
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    d.playing = 1;
    assert(r.request(0));
    for (; now<1500 && r.status()==SessionState::Reading;) step();
    d.silent = true;
    r.setStatusWatch(true);
    const unsigned base = d.statusReads;
    for (unsigned end=now+10000; now<end;) step();
    const unsigned tries = d.statusReads - base;
    assert(tries >= 2 && tries <= 4);
    assert(r.probeLost() && r.devicePlaying());
    d.silent = false;
    for (unsigned end=now+12000; now<end && r.probeLost();) step();
    assert(!r.probeLost() && r.devicePlaying());
    r.setStatusWatch(false);
  }
  // A foreign SysEx before the status answer is not a failure.
  {
    Reader r({true,true,true,true,0,false,true}, 0);
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    d.playing = 1;
    assert(r.request(0));
    for (; now<1500 && r.status()==SessionState::Reading;) step();
    d.foreignFirst = true;
    r.setStatusWatch(true);
    const unsigned base = d.statusReads;
    for (unsigned end=now+4000; now<end;) step();
    assert(d.statusReads - base >= 3);
    assert(!r.probeLost() && r.devicePlaying());
    d.foreignFirst = false;
    r.setStatusWatch(false);
  }
  // R pressed while the probe frame is only partly sent: the frame is closed
  // with its EOX, the read runs, and the probe is not counted as a failure.
  {
    Reader r({true,true,true,true,0,false,true}, 0);
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    d.playing = 1;
    assert(r.request(0));
    for (; now<1500 && r.status()==SessionState::Reading;) step();
    r.setStatusWatch(true);
    for (unsigned end=now+3000; now<end && !r.partial();) step();
    assert(r.partial() && !r.probeLost());
    r.setStatusWatch(false);  // no new probe; the cut one is still in flight
    assert(r.request(0));
    for (unsigned end=now+4000; now<end && r.status()==SessionState::Reading;) step();
    assert(r.status()==SessionState::Stale && !r.probeLost());
    // The cut probe frame closed with its EOX (cancel, not reset): the read's first
    // frame never started while it was open, and every started frame completed.
    assert(d.orphans == 0 && d.starts == d.completes);
    assert(!d.rx.inProgress());
  }
  // The status value is checked for any non-zero reply, not only 1.
  {
    Reader r({true,true,true,true,0,false,true}, 0);
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    d.playing = 2;
    assert(r.request(0));
    for (; now<1500 && r.status()==SessionState::Reading;) step();
    assert(r.status()==SessionState::Stale && r.devicePlaying());
  }
  // A stop seen but not yet taken is dropped by a read command, so it cannot
  // start a late re-read.
  {
    Reader r({true,true,true,true,0,false,true}, 0);
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    d.playing = 1;
    assert(r.request(0));
    for (; now<1500 && r.status()==SessionState::Reading;) step();
    r.setStatusWatch(true);
    d.playing = 0;
    for (unsigned end=now+5000; now<end && r.devicePlaying();) step();
    assert(!r.devicePlaying());
    assert(r.request(0));
    step();
    assert(!r.takeDeviceStopped());
    r.setStatusWatch(false);
  }
  // While a probe waits, a write is refused (it needs a Ready view) and the
  // probe keeps running without damage.
  {
    Reader r({true,true,true,true,0,false,true}, 0);
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    d.playing = 1;
    assert(r.request(0));
    for (; now<1500 && r.status()==SessionState::Reading;) step();
    r.setStatusWatch(true);
    for (unsigned end=now+3000; now<end && !r.partial();) step();
    assert(!r.applyEdit(0, 0, DeviceField::Gate, 1));
    const unsigned base = d.statusReads;
    for (unsigned end=now+3000; now<end;) step();
    assert(d.statusReads - base >= 2 && !r.probeLost());
    r.setStatusWatch(false);
  }
  // A drum edit is refused while a status probe waits for its answer.
  {
    Reader r({true,true,true,true,0,false,true}, 0);
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    d.playing = 1;
    assert(r.request(0));
    for (; now<1500 && r.status()==SessionState::Reading;) step();
    r.setStatusWatch(true);
    // Run until the probe is sent and waits, holding its answer back.
    for (unsigned end=now+3000; now<end && !(r.engaged() && !r.partial() && !r.sysexTransferActive());) {
      r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); ++now;
    }
    assert(r.engaged() && !r.partial());
    DrumEditRequest req{};
    req.usbGeneration=1; req.lane=0; req.slot=0; req.steps=16; req.step=0;
    req.op=DrumEditOp::Add; req.note=60; req.velocity=100;
    assert(!r.applyDrumEdit(req));  // refused: the probe owns the answer
    step();  // the held answer arrives
    for (unsigned end=now+2000; now<end && r.engaged();) step();
    assert(!r.probeLost() && r.devicePlaying());
    r.setStatusWatch(false);
  }
  // A stop that is seen survives a transient "not permitted" tick (the timeline
  // seqlock can miss for a few milliseconds); the UI still gets it.
  {
    Reader r({true,true,true,true,0,false,true}, 0);
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    d.playing = 1;
    assert(r.request(0));
    for (; now<1500 && r.status()==SessionState::Reading;) step();
    r.setStatusWatch(true);
    d.playing = 0;
    for (unsigned end=now+5000; now<end && r.devicePlaying();) step();
    assert(!r.devicePlaying());
    r.service(now++,1,true,false,true,[&](Packet p){return d.send(p);});  // not permitted, once
    assert(r.takeDeviceStopped());
    assert(!r.takeDeviceStopped());
    r.setStatusWatch(false);
  }
  // A one-tick timeline miss (not permitted once) keeps STOP SEQTRAK and the stop
  // watch; polling goes on, and the stop still reaches the UI for the re-read.
  {
    Reader r({true,true,true,true,0,false,true}, 0);
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    d.playing = 1;
    assert(r.request(0));
    for (; now<1500 && r.status()==SessionState::Reading;) step();
    r.setStatusWatch(true);
    assert(r.devicePlaying());
    r.service(now++,1,true,false,true,[&](Packet p){return d.send(p);});  // the one miss
    assert(r.devicePlaying() && r.status()==SessionState::Stale);
    const unsigned base = d.statusReads;
    for (unsigned end=now+3000; now<end;) step();
    assert(d.statusReads - base >= 2 && r.devicePlaying());
    d.playing = 0;
    for (unsigned end=now+5000; now<end && r.devicePlaying();) step();
    assert(!r.devicePlaying() && r.takeDeviceStopped());
    r.setStatusWatch(false);
    assert(r.request(0));
    for (unsigned end=now+5000; now<end && !r.view();) step();
    assert(r.view() && r.status()==SessionState::Ready);
  }
  // The Cardputer's own transport plays: its notice wins at once.
  {
    Reader r({true,true,true,true,0,false,true}, 0);
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    d.playing = 1;
    assert(r.request(0));
    for (; now<1500 && r.status()==SessionState::Reading;) step();
    assert(r.devicePlaying());
    r.service(now++,1,true,false,true,[&](Packet p){return d.send(p);},true);
    assert(!r.devicePlaying() && r.status()==SessionState::Stale);
  }
  // Not permitted for longer than the debounce (250 ms) is a real loss.
  {
    Reader r({true,true,true,true,0,false,true}, 0);
    Fake d; unsigned now=0;
    auto step=[&](){r.service(now,1,true,true,true,[&](Packet p){return d.send(p);}); d.deliver(r,now++);};
    d.playing = 1;
    assert(r.request(0));
    for (; now<1500 && r.status()==SessionState::Reading;) step();
    for (unsigned end=now+200; now<end;) { r.service(now,1,true,false,true,[&](Packet p){return d.send(p);}); ++now; }
    assert(r.devicePlaying());
    for (unsigned end=now+100; now<end;) { r.service(now,1,true,false,true,[&](Packet p){return d.send(p);}); ++now; }
    assert(!r.devicePlaying());
  }
  std::puts("hardware reader simulation PASS");
}
