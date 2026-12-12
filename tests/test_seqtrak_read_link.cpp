#include "src/midi/seqtrak/read_link.h"
#include <cassert>
using namespace seqtrak;
int main() {
  Frame f{};
  assert(encodeRead(statusAddress(), f));
  ReadLink link;
  PacketList expected;
  assert(packetizeRead(f, 0, expected));
  for (unsigned fail = 0; fail < 4; ++fail) {
    assert(link.enqueue(f, UINT32_MAX - 3));
    assert(!link.enqueue(f, 0));
    unsigned sent = 0;
    bool failed = false;
    for (unsigned i = 0; i < 5; ++i) {
      assert(link.service(i, [&](const Packet& p) {
        assert(p.bytes == expected.packets[sent].bytes);
        if (fail == sent && !failed) {
          failed = true;
          return false;
        }
        ++sent;
        return true;
      }));
    }
    assert(sent == 4 && !link.busy());
  }
  assert(link.diagnostics().sent == 4 && link.diagnostics().rejected == 4);
  assert(link.enqueue(f, 0));
  assert(link.service(1, [](Packet) { return true; }));
  assert(link.partial());
  link.cancel();
  assert(link.service(2, [](Packet p) { return p.bytes[0] == 5 && p.bytes[1] == 247; }));
  assert(!link.busy());
  assert(link.enqueue(f, 0));
  assert(!link.service(50, [](Packet) {
    assert(false);
    return false;
  }));
  assert(!link.busy());
  f.bytes[2] = 0x10;
  assert(!link.enqueue(f, 0));
  for (unsigned i = 0; i < 4; ++i) {
    assert(link.receive({{15, 248, 0, 0}}, i) == AssembleResult::None);
    auto result = link.receive(expected.packets[i], i);
    assert(result == (i == 3 ? AssembleResult::Complete : AssembleResult::None));
  }
  assert(link.diagnostics().received == 1);
}
