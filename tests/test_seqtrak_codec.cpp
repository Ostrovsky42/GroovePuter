#include "../src/midi/seqtrak/codec.h"
#include <cassert>
#include <initializer_list>
using namespace seqtrak;
static Frame frame(std::initializer_list<uint8_t> bytes) {
  Frame f{};
  for (auto b : bytes) f.bytes[f.size++] = b;
  return f;
}
static Packet packet(std::initializer_list<uint8_t> bytes) {
  Packet p{};
  std::size_t i = 0;
  for (auto b : bytes) p.bytes[i++] = b;
  return p;
}
int main() {
  // Exhaust the 21-bit address space. A valid read with the change prefix
  // must never pass the USB packetizer.
  unsigned accepted = 0;
  for (unsigned n = 0; n < (1u << 21); ++n) {
    Frame read{};
    const Address addr{uint8_t(n >> 14), uint8_t((n >> 7) & 127), uint8_t(n & 127)};
    if (!encodeRead(addr, read)) continue;
    ++accepted;
    PacketList tx{};
    assert(packetizeRead(read, 0, tx));
    read.bytes[2] = 0x10;
    assert(!packetizeRead(read, 0, tx) && tx.size == 0);
  }
  assert(accepted == 3 + 11 * 7 + 4 * 128 + 7 * (128 + 1));
  assert(!validReadAddress(drumTypeAddress(0x10)));
  assert(!validReadAddress(drumStepAddress(0x40, 0)));
  assert(!validReadAddress(drumStepAddress(6, 128)));
  Address a{};
  assert(eventAddress(0, 0, a));
  assert((a == Address{0x75, 0, 0}));
  assert(!eventAddress(0, 128, a));
  assert(eventAddress(3, 0, a) && (a == Address{0x75, 0x30, 0}));
  assert(eventAddress(3, 127, a) && (a == Address{0x75, 0x30, 127}));
  assert(!eventAddress(4, 0, a));
  Frame samplerRequest{};
  assert(encodeRead({0x75, 0x30, 0}, samplerRequest));
  assert(samplerRequest.size == 10 && samplerRequest.bytes[6] == 0x75 && samplerRequest.bytes[7] == 0x30);
  assert(eventAddress(1, 15, a) && (a == Address{0x75, 0x10, 15}));
  assert(eventAddress(2, 127, a) && (a == Address{0x75, 0x20, 127}));
  assert(slotAddress(7, a) && (a == Address{0x30, 0x57, 0x0f}));
  assert(stepsAddress(7, 5, a) && (a == Address{0x30, 0x57, 0x20}));
  assert(!stepsAddress(7, 6, a) && !slotAddress(11, a));
  assert(slotAddress(10, a) && (a == Address{0x30, 0x5a, 0x0f}));
  assert(eventAddress(0, 0, a));
  Frame req{};
  assert(encodeRead(a, req));
  Frame expected = frame({0xf0, 0x43, 0x30, 0x7f, 0x1c, 0x0c, 0x75, 0, 0, 0xf7});
  assert(req.size == expected.size && req.bytes == expected.bytes);
  PacketList packets{};
  assert(packetizeRead(req, 0, packets));
  assert(packets.size == 4);
  assert(packets.packets[0].bytes == packet({4, 0xf0, 0x43, 0x30}).bytes);
  assert(packets.packets[1].bytes == packet({4, 0x7f, 0x1c, 0x0c}).bytes);
  assert(packets.packets[2].bytes == packet({4, 0x75, 0, 0}).bytes);
  assert(packets.packets[3].bytes == packet({5, 0xf7, 0, 0}).bytes);
  Frame note = frame({0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c, 0x75, 0, 0, 0, 0x3c, 0, 0x3c, 0x64, 0x40,
                      0, 0x78, 0xf7});
  Reply reply = decodeReply(note, a);
  assert(reply.kind == ReplyKind::Note && reply.size == 8 && reply.data[7] == 0x78);
  Frame end = frame({0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c, 0x75, 0, 0, 0xf7});
  assert(decodeReply(end, a).kind == ReplyKind::End);
  Frame bad = note;
  bad.bytes[8] = 1;
  assert(decodeReply(bad, a).kind == ReplyKind::Foreign);
  bad = note;
  bad.bytes[2] = 0x30;
  assert(decodeReply(bad, a).kind == ReplyKind::Foreign);
  bad = note;
  bad.bytes[11] = 1;
  assert(decodeReply(bad, a).kind == ReplyKind::Unsupported);
  bad = note;
  bad.bytes[16] = 128;
  assert(decodeReply(bad, a).kind == ReplyKind::Unsupported);
  bad = note;
  bad.bytes[17] = 0;
  bad.bytes[18] = 0xf7;
  ++bad.size;
  assert(decodeReply(bad, a).kind == ReplyKind::Unsupported);
  bad = note;
  --bad.size;
  assert(decodeReply(bad, a).kind == ReplyKind::Error);
  Frame status = frame({0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c, 1, 0x10, 0x20, 0, 0xf7});
  assert(decodeReply(status, statusAddress()).kind == ReplyKind::Value);
  // Any 7-bit status value is a reply; non-zero means the transport runs.
  Frame status2 = frame({0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c, 1, 0x10, 0x20, 2, 0xf7});
  assert(decodeReply(status2, statusAddress()).kind == ReplyKind::Value);
  Frame steps = frame({0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c, 0x30, 0x57, 0x16, 1, 0, 0xf7});
  assert(stepsAddress(7, 0, a));
  assert(decodeReply(steps, a).kind == ReplyKind::Value);
  steps.bytes[10] = 1;
  assert(decodeReply(steps, a).kind == ReplyKind::Unsupported);
  Assembler rx(0);
  assert(rx.consume(packet({5, 0xf7, 0, 0})) == AssembleResult::None);
  assert(rx.consume(packet({0x14, 0xf0, 0x43, 0x10})) == AssembleResult::None);
  assert(rx.consume(packet({4, 0xf0, 0x43, 0x10})) == AssembleResult::None);
  assert(rx.consume(packet({0x0f, 0xf8, 0, 0})) == AssembleResult::None);
  assert(rx.consume(packet({4, 0x7f, 0x1c, 0x0c})) == AssembleResult::None);
  assert(rx.consume(packet({4, 0x75, 0, 0})) == AssembleResult::None);
  assert(rx.consume(packet({5, 0xf7, 0, 0})) == AssembleResult::Complete);
  assert(rx.frame().size == end.size && rx.frame().bytes == end.bytes);
  assert(rx.consume(packet({4, 0xf0, 1, 2})) == AssembleResult::None);
  for (int i = 0; i < 9; ++i) assert(rx.consume(packet({4, 1, 2, 3})) == AssembleResult::None);
  assert(rx.consume(packet({4, 1, 2, 3})) == AssembleResult::Overflow);
  assert(rx.consume(packet({7, 0xf0, 1, 0xf7})) == AssembleResult::None);
  assert(rx.frame().size == 0);
  assert(rx.consume(packet({5, 0xf7, 0, 0})) == AssembleResult::None);
  assert(rx.consume(packet({4, 0xf0, 1, 2})) == AssembleResult::None);
  assert(rx.consume(packet({6, 3, 0xf7, 0})) == AssembleResult::Complete);
  assert(rx.frame().size == 5);
  assert(rx.consume(packet({4, 0xf0, 1, 2})) == AssembleResult::None);
  assert(rx.consume(packet({4, 0xf0, 0x43, 0x10})) == AssembleResult::None);
  assert(rx.consume(packet({7, 3, 4, 0xf7})) == AssembleResult::Complete);
  assert(rx.frame().size == 6 && rx.frame().bytes[1] == 0x43);
  assert(rx.consume(packet({4, 0xf0, 1, 0xf8})) == AssembleResult::None);
  assert(rx.consume(packet({6, 2, 0xf7, 0})) == AssembleResult::Complete);
  assert(rx.frame().size == 4);
  assert(rx.consume(packet({4, 0xf0, 1, 2})) == AssembleResult::None);
  rx.reset();
  assert(rx.consume(packet({6, 3, 0xf7, 0})) == AssembleResult::Malformed);
  // Strict edit mode rejects a nested F0 while ordinary reading recovers.
  Assembler strict(0);
  strict.setRejectNested(true);
  assert(strict.consume(packet({4,0xf0,1,2})) == AssembleResult::None);
  assert(strict.consume(packet({4,0xf0,0x43,0x10})) == AssembleResult::Malformed);
  strict.setRejectNested(false);
  assert(strict.consume(packet({4,0xf0,0x43,0x10})) == AssembleResult::None);
  assert(strict.consume(packet({7,3,4,0xf7})) == AssembleResult::Complete);
  assert(!packetizeRead(note, 0, packets));
  assert(!encodeRead({0x73, 0, 0}, req));
}
