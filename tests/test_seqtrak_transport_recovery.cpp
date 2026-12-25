#include "src/midi/seqtrak/reader.h"
#include <cassert>
#include <cstdio>

using namespace seqtrak;

int main() {
  {
    Reader r({true, true, true, true, 0}, 0x3ffffu);
    auto send = [](const Packet&) { return true; };
    assert(r.requestDrum(0));
    for (unsigned t = 0; t < 4; ++t) r.service(t, 1, true, true, true, send);
    r.receive(Packet{{4, 0xf0, 0x43, 0x10}}, 4, 1);
    r.service(750, 1, true, true, true, send);
    assert(r.status() == SessionState::Timeout);
    assert(r.engaged());
    r.service(1500, 1, true, true, true, send);
    assert(!r.sysexTransferActive());
  }
  {
    Reader r({true, true, true, true, 0}, 0x3ffffu);
    auto send = [](const Packet&) { return true; };
    r.service(0, 1, true, true, true, send);
    assert(r.requestDrum(0));
    for (unsigned t = 1; t <= 4; ++t) r.service(t, 2, true, true, true, send);
    r.receive(Packet{{4, 0x01, 0x02, 0x03}}, 5, 1);
    r.service(6, 2, true, true, true, send);
    assert(r.status() == SessionState::Reading);
    assert(r.diagnostics().invalid == 0);
  }
  {
    Reader r({true, true, true, true, 0}, 0x3ffffu);
    unsigned count = 0;
    auto send = [&](const Packet&) { ++count; return true; };
    assert(r.request(0));
    r.service(0, 1, true, true, true, send);
    assert(r.partial() && count == 1);
    assert(r.request(1));
    for (unsigned t = 2; t < 1200; t += 2) {
      r.service(t, 1, true, true, true, send);
      if (count >= 5 && r.status() == SessionState::Reading) break;
    }
    assert(count >= 5 && r.status() == SessionState::Reading);
    assert(!r.wireLocked());
  }
  Reader reader({true, true, true, true, 0}, 0x3ffffu);
  assert(reader.requestDrum(0));
  unsigned accepted = 0;
  for (unsigned now = 0; now <= 100; now += 2) {
    reader.service(now, 1, true, true, true, [&](const Packet&) {
      return accepted++ == 0;
    });
    if (reader.status() == SessionState::TransportError) break;
  }
  assert(reader.status() == SessionState::TransportError);
  assert(reader.partial());
  assert(!reader.wireLocked());

  // An ordinary message is waiting behind this unfinished read. The
  // dispatcher reports idle=false until the pending message is sent, while
  // partial() deliberately blocks it. The EOX must therefore have priority.
  bool terminated = false;
  reader.service(102, 1, true, true, false, [&](const Packet& packet) {
    assert((packet.bytes == std::array<uint8_t, 4>{5, 0xf7, 0, 0}));
    terminated = true;
    return true;
  });
  assert(terminated);
  assert(!reader.partial());
  assert(!reader.wireLocked());
  std::puts("SEQTRAK partial read recovery PASS");
}
