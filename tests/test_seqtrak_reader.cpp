#include "src/midi/seqtrak/simulator.h"
#include <cassert>
#include <cstdio>
using namespace seqtrak;

int main() {
  std::printf("Reader %zu bytes\n", sizeof(Reader));
  Reader reader({true, false, false, true, 0});
  SimulatedDevice device;
  Assembler request(0);
  Frame reply{};
  auto send = [&](const Packet& packet) {
    if (request.consume(packet) == AssembleResult::Complete) {
      assert(request.frame().bytes[2] == 0x30);
      reply = device.reply(request.frame());
    }
    return true;
  };
  assert(reader.request(0));
  for (unsigned t = 0; t < 300 && reader.status() == SessionState::Reading; ++t) {
    reader.service(t, 1, true, true, true, send);
    if (!reply.size) continue;
    for (unsigned i = 0; i < reply.size; i += 3) {
      const unsigned n = reply.size - i;
      Packet p{};
      p.bytes[0] = n > 3 ? 4 : 4 + n;
      for (unsigned j = 0; j < 3 && j < n; ++j) p.bytes[j + 1] = reply.bytes[i + j];
      reader.receive(p, t, 1);
    }
    reply = {};
  }
  const auto* snapshot = reader.view();
  assert(snapshot && snapshot->count == 5 && snapshot->raw[1] == device.notes[0][1]);
  assert(reader.diagnostics().sent == 16 && reader.diagnostics().received == 16);
  // Exercise all three parts through the same Reader and USB packet path.
  for (uint8_t part = 0; part < 3; ++part) {
    Reader multi({true, true, true, true, 0});
    Assembler requests(0);
    Frame pending{};
    auto wire = [&](const Packet& packet) {
      if (requests.consume(packet) == AssembleResult::Complete)
        pending = device.reply(requests.frame());
      return true;
    };
    assert(multi.request(part));
    for (unsigned t = 0; t < 300 && multi.status() == SessionState::Reading; ++t) {
      multi.service(t, 1, true, true, true, wire);
      if (!pending.size) continue;
      for (unsigned i = 0; i < pending.size; i += 3) {
        const unsigned n = pending.size - i;
        Packet packet{};
        packet.bytes[0] = n > 3 ? 4 : 4 + n;
        for (unsigned j = 0; j < 3 && j < n; ++j) packet.bytes[j + 1] = pending.bytes[i + j];
        multi.receive(packet, t, 1);
      }
      pending = {};
    }
    const Snapshot* actual = multi.view();
    assert(actual && actual->localPart == part && actual->globalPart == 7 + part);
    assert(actual->raw[1] == device.notes[part][1]);
  }
  reader.service(400, 2, false, false, true, send);
  assert(!reader.view() && reader.status() == SessionState::Stale);
  assert(snapshot->count == 5);
  reader.close();
  reader.service(401, 2, false, false, true, send);
  assert(!reader.engaged() && reader.status() == SessionState::Idle);
  assert(reader.request(1));
  reader.service(402, 3, true, true, true, send);
  assert(reader.status() == SessionState::Unsupported);
  assert(reader.request(0));
  for (unsigned t = 500; t <= 1250; ++t) reader.service(t, 3, true, true, true, send);
  assert(reader.status() == SessionState::Timeout && !reader.view());
  assert(reader.request(0));
  reader.service(1251, 3, true, true, true, send);
  assert(!reader.partial());
  reader.service(2001, 3, true, true, true, send);
  assert(reader.partial());
  reader.invalidate();
  reader.service(2002, 3, true, true, true, send);
  assert(!reader.partial() && !reader.view() && reader.status() == SessionState::Stale);
}
