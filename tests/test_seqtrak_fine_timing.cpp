// SEQTRAK fine timing and gate steps: Move is a total in Yamaha ticks (120 per
// 1/16 cell); Gate is a multiple of the step passed in. Refusals leave the
// snapshot unchanged. Pure model test, no UI.
#include "src/midi/seqtrak/edit.h"
#include <cstdio>
#include <cstring>

namespace {
int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

seqtrak::Snapshot snapshot(uint8_t count, uint16_t steps, int time, int gate = 120) {
  seqtrak::Snapshot s{};
  s.globalPart = 7;
  s.localPart = 0;
  s.slot = 0;
  s.mode = 1;
  s.steps = steps;
  s.count = count;
  s.usbGeneration = 1;
  s.raw[0] = {uint8_t(time / 128), uint8_t(time % 128), 0, 60, 100, 64,
              uint8_t(gate / 128), uint8_t(gate % 128)};
  return s;
}
seqtrak::EditContext context(uint16_t steps = 16) {
  return {true, true, true, true, 55, 1, 7, 0, 0, 1, steps, 1, 16383, 0};
}
int timeOf(const std::array<uint8_t, 8>& b) { return b[0] * 128 + b[1]; }
int gateOf(const std::array<uint8_t, 8>& b) { return b[6] * 128 + b[7]; }
seqtrak::PreviewError move(const seqtrak::Snapshot& s, int delta, std::array<uint8_t, 8>& out,
                           uint16_t steps = 16) {
  return seqtrak::EditTransaction::previewDetailed(s, 0, seqtrak::EditField::Move, delta,
                                                   context(steps), true, out);
}
seqtrak::PreviewError gate(const seqtrak::Snapshot& s, int delta, uint16_t step,
                           std::array<uint8_t, 8>& out) {
  return seqtrak::EditTransaction::previewDetailed(s, 0, seqtrak::EditField::Gate, delta,
                                                   context(), true, out, {}, step);
}
}  // namespace

int main() {
  using namespace seqtrak;
  // Forward and back by 1, 10 and 120 ticks.
  for (int delta : {1, 10, 120, -1, -10, -120}) {
    const auto s = snapshot(1, 16, 600);
    std::array<uint8_t, 8> out{};
    CHECK(move(s, delta, out) == PreviewError::Ok);
    CHECK(timeOf(out) == 600 + delta);
    CHECK(gateOf(out) == 120);  // moving keeps the duration
    CHECK(out[3] == 60 && out[4] == 100);
  }
  // Mixed step across the cell border: 115 + 10 is 125 (cell 1, one tick past).
  {
    const auto s = snapshot(1, 16, 115);
    std::array<uint8_t, 8> out{};
    CHECK(move(s, 10, out) == PreviewError::Ok && timeOf(out) == 125);
  }
  // Loop start: a note may not go below tick 0.
  {
    std::array<uint8_t, 8> out{};
    CHECK(move(snapshot(1, 16, 0), -1, out) != PreviewError::Ok);  // time -1 is refused
    CHECK(move(snapshot(1, 16, 10), -10, out) == PreviewError::Ok && timeOf(out) == 0);
    CHECK(move(snapshot(1, 16, 10), -11, out) != PreviewError::Ok);
  }
  // Loop end: the note must end inside the cycle (16 steps = 1920 ticks).
  {
    std::array<uint8_t, 8> out{};
    CHECK(move(snapshot(1, 16, 1799), 1, out) == PreviewError::Ok);  // ends at 1920
    CHECK(move(snapshot(1, 16, 1799), 2, out) == PreviewError::EndOfCycle);
    CHECK(move(snapshot(1, 16, 1800), 120, out) != PreviewError::Ok);
    CHECK(move(snapshot(1, 16, 1800), -1, out) == PreviewError::Ok);
  }
  // Same-pitch overlap is refused; the other note's span is in ticks too.
  {
    auto s = snapshot(2, 16, 60);
    s.raw[1] = {1, 72, 0, 60, 100, 64, 0, 120};  // same pitch, time 200
    std::array<uint8_t, 8> out{};
    CHECK(move(s, 10, out) == PreviewError::Ok);           // 70..190, clear of 200
    CHECK(move(s, 100, out) == PreviewError::SamePitchOverlap);  // 160..280 overlaps
  }
  // Gate: the step passed in is the tick size of one unit.
  {
    const auto s = snapshot(1, 16, 600, 120);
    std::array<uint8_t, 8> out{};
    CHECK(gate(s, 1, 1, out) == PreviewError::Ok && gateOf(out) == 121);
    CHECK(gate(s, 1, 10, out) == PreviewError::Ok && gateOf(out) == 130);
    CHECK(gate(s, 1, 120, out) == PreviewError::Ok && gateOf(out) == 240);
    CHECK(gate(s, -1, 10, out) == PreviewError::Ok && gateOf(out) == 110);
    CHECK(gate(s, -1, 1, out) == PreviewError::Ok && timeOf(out) == 600);
  }
  // A refused edit leaves the snapshot exactly as it was.
  {
    const auto s = snapshot(1, 16, 1801);
    const auto before = s.raw[0];
    std::array<uint8_t, 8> out{};
    CHECK(move(s, 1, out) == PreviewError::EndOfCycle);
    CHECK(s.raw[0] == before && s.count == 1);
  }
  if (failures) { std::fprintf(stderr, "%d failures\n", failures); return 1; }
  std::puts("SEQTRAK fine timing PASS");
  return 0;
}
