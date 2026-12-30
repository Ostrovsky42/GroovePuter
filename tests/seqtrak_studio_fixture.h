#pragma once
#include "src/midi/pattern_route_view.h"
#include "src/midi/seqtrak/reader.h"
#include "src/ui/ui_core.h"
#include <vector>

namespace {
using namespace seqtrak;


struct StudioDevice {
  unsigned writes{};
  Assembler assembler{0};
  seqtrak::Frame response{};
  std::vector<std::array<uint8_t, 8>> notesByPart[3];
  uint8_t project{1};

  StudioDevice() {
    notesByPart[0].push_back({0, 60, 0, 60, 100, 64, 0, 120});
    notesByPart[1].push_back({0, 60, 0, 64, 90, 64, 0, 120});
    notesByPart[2].push_back({0, 60, 0, 67, 95, 64, 0, 120});
  }

  bool send(Packet packet) {
    if (assembler.consume(packet) != AssembleResult::Complete) return true;
    auto f = assembler.frame();
    if (f.bytes[2] == 0x10) { ++writes; return true; }
    response = f;
    response.bytes[2] = 0x10;
    response.size = 9;
    if (f.bytes[6] == 0x75) {
      const uint8_t p = static_cast<uint8_t>(f.bytes[7] >> 4);
      const uint8_t idx = f.bytes[8];
      if (p < 3 && idx < notesByPart[p].size()) {
        for (auto b : notesByPart[p][idx]) response.bytes[response.size++] = b;
      }
    } else if (f.bytes[6] == 1 && f.bytes[8] == 0x15) {
      response.bytes[response.size++] = project;
    } else if (f.bytes[8] == 0x16) {
      response.bytes[response.size++] = 0;
      response.bytes[response.size++] = 16;
    } else {
      response.bytes[response.size++] = 0;
    }
    response.bytes[response.size++] = 0xf7;
    return true;
  }

  void deliver(Reader& r, unsigned t, unsigned gen) {
    if (!response.size) return;
    for (unsigned i = 0; i < response.size; i += 3) {
      unsigned n = response.size - i;
      Packet p{};
      p.bytes[0] = n > 3 ? 4 : 4 + n;
      for (unsigned j = 0; j < 3 && j < n; ++j) p.bytes[j + 1] = response.bytes[i + j];
      r.receive(p, t, gen);
    }
    response = {};
  }
};

UIEvent makeKey(char k, bool alt = false, bool ctrl = false, bool meta = false) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.key = k;
  e.alt = alt;
  e.ctrl = ctrl;
  e.meta = meta;
  return e;
}

UIEvent makeScan(KeyScanCode sc, bool alt = false, bool ctrl = false, bool meta = false) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.scancode = sc;
  e.alt = alt;
  e.ctrl = ctrl;
  e.meta = meta;
  return e;
}

}  // namespace
