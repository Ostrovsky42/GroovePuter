#include "../src/midi/seqtrak/device_edit.h"
#include "../src/midi/seqtrak/simulator.h"
#include <cassert>
#include <cstdio>

using namespace seqtrak;
struct Bench {
  SimulatedDevice device;
  Session session;
  DeviceEdit edit{session};
  uint32_t now{0xfffffff0u};
  uint8_t part;
  Assembler rx{0};
  unsigned projects{}, packets{}, events{};
  explicit Bench(uint8_t p = 0) : part(p) {
    device.project = 5;
    device.notes[p][1][7] = 121;
    assert(session.snapshot(device.pull(session, part)));
  }
  const Snapshot& base() const {
    const auto* s = session.snapshot(session.published());
    assert(s);
    return *s;
  }
  void begin(DeviceField field = DeviceField::Gate) {
    assert(edit.start(base(), 1, field, 1, now));
    edit.reset();
    assert(edit.state() == DeviceState::Checking);
  }
  void read(bool race = false) {
    now += 2;
    const auto q = edit.poll(now);
    assert(q.send && q.frame.bytes[2] == 0x30 && edit.waiting());
    PacketList packetsOut;
    assert(packetizeRead(q.frame, 0, packetsOut));
    assert(!edit.poll(now).send);
    const Address a{q.frame.bytes[6], q.frame.bytes[7], q.frame.bytes[8]};
    if (a == projectAddress()) ++projects;
    if (a.high == 0x75 && a.low == 1 && ++events == 2 && race)
      ++device.notes[part][1][4];
    edit.onFrame(device.reply(q.frame), device.generation, now);
    assert(!edit.waiting());
  }
  void check(bool race = false) {
    unsigned remaining = 150;
    while (edit.state() == DeviceState::Checking) {
      assert(remaining--);
      read(race);
    }
  }
  void send(unsigned count = 6) {
    assert(edit.state() == DeviceState::Sending && projects >= 2);
    Packet p{}, again{};
    assert(!edit.nextPacket(now, p));
    assert(!edit.acceptPacket(now));
    for (unsigned i = 0; i < count; ++i) {
      now += 2;
      assert(edit.nextPacket(now, p));
      assert(edit.nextPacket(now, again) && p.bytes == again.bytes);
      assert(p.bytes[0] == (i == 5 ? 7 : 4));
      assert(rx.consume(p) == (i == 5 ? AssembleResult::Complete : AssembleResult::None));
      ++packets;
      assert(edit.acceptPacket(now));
      assert(edit.partial() == (i < 5));
      assert(!edit.acceptPacket(now));
    }
    if (count != 6) return;
    assert(edit.state() == DeviceState::Verifying && !edit.nextPacket(now, p));
    const auto& f = rx.frame();
    assert(f.size == 18 && f.bytes[6] == 0x73 && f.bytes[7] == part * 16 && f.bytes[8] == 1);
    // A device echo is not evidence of persistence.
    edit.onFrame(f, device.generation, now);
    assert(edit.state() == DeviceState::Verifying);
  }
  void apply() {
    for (unsigned i = 0; i < 8; ++i) device.notes[part][1][i] = rx.frame().bytes[9 + i];
  }
  void verify() {
    unsigned remaining = 150;
    while (edit.state() == DeviceState::Verifying) {
      assert(remaining--);
      read();
    }
  }
  void failed(DeviceState expected) {
    assert(edit.state() == expected && !edit.active() && !session.snapshot(session.published()));
    Packet p{};
    assert(!edit.nextPacket(now, p) && !edit.poll(now).send);
    // Both slots must be available after cancellation or mismatch.
    assert(session.snapshot(device.pull(session, part)));
    assert(session.snapshot(device.pull(session, part)));
  }
};

int main() {
  for (unsigned part = 0; part < 4; ++part) {
    Bench b(part);
    assert(b.edit.start(b.base(), 0, DeviceField::Length, 32, b.now, 60));
    b.check();
    assert(b.edit.state() == DeviceState::Sending);
    for (unsigned i = 0; i < 4; ++i) {
      Packet p{};
      b.now += 2;
      assert(b.edit.nextPacket(b.now, p));
      assert(b.rx.consume(p) == (i == 3 ? AssembleResult::Complete : AssembleResult::None));
      assert(b.edit.acceptPacket(b.now));
    }
    const Frame f = b.rx.frame();
    assert(f.size == 12 && f.bytes[6] == 0x30 && f.bytes[7] == 0x57 + part &&
           f.bytes[8] == 0x18 && f.bytes[9] == 0 && f.bytes[10] == 32);
    b.device.steps = 32;
    b.verify();
    assert(b.edit.state() == DeviceState::Verified);
    assert(b.session.snapshot(b.session.published())->steps == 32);
  }
  for (unsigned sent = 0; sent <= 4; ++sent) {
    Bench b(3);
    assert(b.edit.start(b.base(), 0, DeviceField::Length, 128, b.now, 60));
    b.check();
    for (unsigned i = 0; i < sent; ++i) {
      Packet p{}; b.now += 2;
      assert(b.edit.nextPacket(b.now, p));
      b.rx.consume(p);
      assert(b.edit.acceptPacket(b.now));
    }
    b.edit.fail();
    b.failed(sent ? DeviceState::Unknown : DeviceState::Stale);
  }
  {
    Bench b(3);
    assert(b.edit.start(b.base(), 0, DeviceField::Length, 32, b.now, 60));
    b.check();
    for (unsigned i = 0; i < 4; ++i) {
      Packet p{}; b.now += 2;
      assert(b.edit.nextPacket(b.now, p)); b.rx.consume(p); assert(b.edit.acceptPacket(b.now));
    }
    b.device.steps = 32;
    ++b.device.notes[3][0][4];
    b.verify();
    b.failed(DeviceState::Unknown);
  }
  // Sampler partial transmissions never retry and report the correct outcome.
  for (unsigned accepted = 0; accepted <= 6; ++accepted) {
    Bench b(3);
    b.begin();
    b.check();
    b.send(accepted);
    b.edit.fail();
    b.failed(accepted ? DeviceState::Unknown : DeviceState::Stale);
  }
  {
    Bench b(3);
    b.begin();
    b.check();
    b.send();
    b.apply();
    ++b.device.notes[3][1][5];
    b.verify();
    b.failed(DeviceState::Unknown);
  }
  // Sampler synthetic peer: replacement requires full pre/post readback.
  for (auto field : {DeviceField::Gate, DeviceField::Pitch, DeviceField::Velocity}) {
    Bench b(3);
    b.begin(field);
    b.check();
    b.send();
    b.apply();
    b.verify();
    assert(b.edit.state() == DeviceState::Verified);
  }
  for (unsigned op : {0x72,0x74}) {
    Bench b;
    b.begin();
    b.check();
    Frame notification{};
    notification.bytes={0xf0,0x43,0x10,0x7f,0x1c,0x0c,uint8_t(op),0,0,0xf7};
    notification.size=10;
    b.edit.onFrame(notification,b.device.generation,b.now);
    assert(!b.edit.active() && !b.packets);
  }
  for (unsigned part=0; part<4; ++part) {
    for (int mode=0; mode<5; ++mode) {
      Bench b(part);
      auto& notes=b.device.notes[part];
      auto& count=b.device.count[part];
      if (mode>=3) {
        count=mode==3 ? 0 : 1;
        assert(b.session.release(b.session.published()));
        assert(b.session.snapshot(b.device.pull(b.session,part)));
      }
      const auto field=mode==0 ? DeviceField::Move : mode==2 || mode==4 ? DeviceField::Delete : DeviceField::Add;
      assert(b.edit.start(b.base(),0,field,field==DeviceField::Move?120:1,b.now,60));
      b.check();
      assert(b.edit.state()==DeviceState::Sending);
      for (int i=0;i<(field==DeviceField::Delete?4:6);++i) {
        Packet packet{};
        b.now+=2;
        assert(b.edit.nextPacket(b.now,packet));
        b.rx.consume(packet);
        assert(b.edit.acceptPacket(b.now));
      }
      const auto& frame=b.rx.frame();
      assert(frame.bytes[7]==part*16 && frame.bytes[8]==0);
      if (field==DeviceField::Delete) {
        assert(frame.size==10 && frame.bytes[6]==0x74 && frame.bytes[9]==0xf7);
        for (int i=1;i<count;i++) notes[i-1]=notes[i];
        --count;
      } else {
        assert(frame.size==18 && frame.bytes[6]==(mode==0?0x73:0x72));
        assert(frame.bytes[9]*128+frame.bytes[10]==(mode==3?60:180));
        const int target=mode==0 ? 0 : count++;
        for (int j=0;j<8;++j) notes[target][j]=frame.bytes[9+j];
        std::swap(notes[0],notes[count-1]);
      }
      b.edit.onFrame(frame,b.device.generation,b.now);
      b.verify();
      assert(b.edit.state()==DeviceState::Verified);
    }
  }
  std::printf("sizeof(DeviceEdit)=%zu\n", sizeof(DeviceEdit));
  {
    Bench b;
    b.begin();
    while (b.events < 2) b.read();
    b.device.notes[0][1][3] = 77;
    b.now += 3000;
    assert(!b.edit.poll(b.now).send);
    assert(b.edit.state() == DeviceState::Stale);
    assert(b.packets == 0);
  }
  {
    Bench b;
    Snapshot s = b.base();
    std::array<uint8_t,8> out{};
    auto preview = [&](DeviceField field, int delta) {
      return DeviceEdit::preview(s,1,field,delta,out,0);
    };
    s.raw[1][4]=0;
    assert(!preview(DeviceField::Gate,1));
    s.raw[1][4]=1;
    assert(!preview(DeviceField::Velocity,-1));
    assert(preview(DeviceField::Velocity,1) && out[4]==2 && out[5]==s.raw[1][5]);
    s.raw[1][4]=127;
    assert(!preview(DeviceField::Velocity,1));
    s.raw[1][3]=0;
    assert(!preview(DeviceField::Pitch,-1));
    assert(preview(DeviceField::Pitch,1) && out[3]==1 && out[5]==s.raw[1][5]);
    s.raw[1][3]=127;
    assert(!preview(DeviceField::Pitch,1));
    s.raw[1][6]=0; s.raw[1][7]=1;
    assert(!preview(DeviceField::Gate,-1));
    assert(preview(DeviceField::Gate,1) && out[6]==0 && out[7]==121 && out[5]==s.raw[1][5]);
  }
  // The preflight freshness deadline is wrap-safe and exclusive at 3000 ms.
  for (const uint32_t gap : {2999u, 3000u}) {
    Bench b;
    b.now = 0xfffffc00u;
    b.begin();
    while (b.events < 2) b.read();
    const uint32_t start = b.now - 2; // the full check completed one request earlier
    b.now = start + gap;
    assert(b.now < start);
    const auto q = b.edit.poll(b.now);
    if (gap == 2999) {
      assert(q.send && b.edit.state() == DeviceState::Checking);
    } else {
      assert(!q.send && b.edit.state() == DeviceState::Stale);
    }
  }
  for (uint8_t part = 0; part < 3; ++part) {
    Bench b(part);
    for (auto field : {DeviceField::Gate, DeviceField::Pitch, DeviceField::Velocity}) {
      const auto old = b.session.published();
      auto expected = b.device.notes;
      auto& n = expected[part][1];
      if (field == DeviceField::Gate) { n[6] = 1; n[7] = 113; }
      else ++n[field == DeviceField::Pitch ? 3 : 4];
      SimulatedDevice::Note draft{};
      assert(DeviceEdit::preview(b.base(), 1, field, 1, draft) && draft == n);
      b.begin(field);
      b.check();
      b.send();
      b.apply();
      b.verify();
      assert(b.edit.state() == DeviceState::Verified && !b.session.snapshot(old));
      assert(b.device.notes == expected && b.base().raw[1] == n && b.base().project == 5);
      assert(b.packets == 6 && b.projects == 5 && b.events == 3);
      b.projects = b.packets = b.events = 0;
    }
  }
  for (unsigned conflict = 0; conflict < 6; ++conflict) {
    Bench b;
    b.begin();
    if (conflict == 0) ++b.device.project;
    if (conflict == 1) ++b.device.notes[0][4][5];
    if (conflict == 2) ++b.device.slot;
    if (conflict == 3) ++b.device.generation;
    if (conflict == 4) b.device.playing = 1;
    b.check(conflict == 5);
    assert(b.packets == 0);
    b.device.playing = 0;
    b.failed(DeviceState::Stale);
  }
  for (unsigned conflict = 0; conflict < 4; ++conflict) {
    Bench b;
    b.begin();
    while (b.events < 2) b.read();
    if (conflict == 0) ++b.device.project;
    if (conflict == 1) ++b.device.slot;
    if (conflict == 2) b.device.playing = 1;
    if (conflict == 3) b.device.mode = 0;
    b.check();
    b.device.playing = 0;
    b.failed(DeviceState::Stale);
    b.edit.reset();
    assert(b.edit.state() == DeviceState::Idle);
  }
  for (unsigned accepted = 0; accepted <= 6; ++accepted) {
    Bench b;
    b.begin();
    b.check();
    b.send(accepted);
    b.edit.fail();
    b.failed(accepted ? DeviceState::Unknown : DeviceState::Stale);
  }
  for (unsigned fault = 0; fault < 5; ++fault) {
    Bench b;
    b.begin();
    b.check();
    b.send();
    if (fault) b.apply();
    if (fault == 1) ++b.device.project;
    if (fault == 2) std::swap(b.device.notes[0][0], b.device.notes[0][2]);
    if (fault == 3) ++b.device.notes[0][1][5];
    if (fault == 4) {
      assert(b.edit.poll(b.now += 2).send);
      assert(!b.edit.poll(b.now += Session::kTimeoutMs).send);
    }
    b.verify();
    b.failed(DeviceState::Unknown);
  }
  for (unsigned accepted = 0; accepted < 2; ++accepted) {
    Bench b;
    b.begin();
    b.check();
    b.send(accepted);
    Packet p{};
    assert(!b.edit.nextPacket(b.now + 50, p));
    b.failed(accepted ? DeviceState::Unknown : DeviceState::Stale);
  }
  Bench b;
  const Snapshot copy = b.base();
  assert(!b.edit.start(copy, 1, DeviceField::Pitch, 1, b.now));
  assert(!b.edit.start(b.base(), 1, DeviceField::Pitch, 0, b.now));
  assert(!b.edit.start(b.base(), 1, DeviceField::Pitch, -4, b.now)); // same-pitch collision
  assert(!b.edit.start(b.base(), 1, DeviceField::Velocity, INT32_MAX, b.now));
  assert(!b.edit.start(b.base(), 1, DeviceField::Gate, INT32_MIN, b.now));
  assert(!b.edit.start(b.base(), 5, DeviceField::Gate, 1, b.now));
  b.begin();
  assert(b.edit.poll(b.now += 2).send);
  assert(!b.edit.poll(b.now += Session::kTimeoutMs).send);
  b.failed(DeviceState::Stale);
}
