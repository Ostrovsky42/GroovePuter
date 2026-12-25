// Local Melody fine timing (pure phrase functions): move by ticks, length by
// ticks, nearest-grid snap. Edges, overlap, occupied tick, chord, reorder.
#include "src/phrase/runtime_phrase_timing.h"
#include <cstdio>
#include <cstring>

namespace {
int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)
using namespace RuntimePhraseTiming;

// Event fields: startTick, durationSubticks, note, velocity, probability, flags, fx, fxParam.
Buffer phrase(std::initializer_list<Event> events) {
  Buffer b{};
  b.lengthTicks = PhraseRuntime::kTicksPerBar;  // 384 = one bar of 16 cells
  b.count = 0;
  for (const auto& e : events) b.events[b.count++] = e;
  return b;
}
void addNoteAt(Buffer& b, uint16_t start, uint16_t durTicks, uint8_t pitch) {
  b.events[b.count++] = Event{start, uint16_t(durTicks * kSub), pitch, 100, 100, 0, 0, 0};
}
Event note(uint16_t start, uint16_t durTicks, uint8_t pitch) {
  return Event{start, uint16_t(durTicks * kSub), pitch, 100, 100, 0, 0, 0};
}
}  // namespace

int main() {
  // 1. Move by 2 (fine), 1 (ctrl), 24 (one cell), forward and back; duration kept.
  for (int d : {2, 1, 24, -2, -1, -24}) {
    Buffer b = phrase({note(100, 12, 60)});
    uint16_t idx = 0;
    CHECK(moveByTicks(b, 0, d, idx) == Result::Changed);
    CHECK(b.events[idx].startTick == 100 + d);
    CHECK(b.events[idx].durationSubticks == 12 * kSub);
    CHECK(idx == 0);
  }
  // 2. Tick 0 and the melody end refuse; the phrase is unchanged afterwards.
  {
    Buffer b = phrase({note(0, 12, 60)});
    const Buffer before = b;
    uint16_t idx = 0;
    CHECK(moveByTicks(b, 0, -1, idx) == Result::AtStart);
    CHECK(std::memcmp(&b, &before, sizeof(b)) == 0);
    Buffer e = phrase({note(372, 12, 60)});  // ends at 384 exactly
    CHECK(moveByTicks(e, 0, 0, idx) == Result::NoChange);
    CHECK(moveByTicks(e, 0, 1, idx) == Result::AtEnd);
    CHECK(moveByTicks(e, 0, -1, idx) == Result::Changed);
  }
  // 3. Reorder: moving past another note keeps the same note as the target.
  {
    Buffer b = phrase({note(100, 6, 60), note(124, 6, 62)});
    uint16_t idx = 0;
    CHECK(moveByTicks(b, 0, 30, idx) == Result::Changed);  // 130 > 124
    CHECK(idx == 1 && b.events[1].note == 60 && b.events[1].startTick == 130);
    CHECK(b.events[0].note == 62 && b.events[0].startTick == 124);
  }
  // 4. A different pitch may share the target tick (a chord); the moved note keeps
  //    its pitch and the sort is stable. Same pitch on the same tick is an overlap.
  {
    Buffer b = phrase({note(100, 6, 60), note(102, 6, 64)});
    uint16_t idx = 0;
    CHECK(moveByTicks(b, 0, 2, idx) == Result::Changed);  // 60 joins 64 on tick 102
    CHECK(b.events[idx].note == 60 && b.events[idx].startTick == 102);
    CHECK(b.events[1 - idx].note == 64 && b.events[1 - idx].startTick == 102);
    CHECK(moveByTicks(b, idx, -2, idx) == Result::Changed);  // and back to 100
    CHECK(b.events[idx].note == 60 && b.events[idx].startTick == 100);
    Buffer same = phrase({note(100, 6, 60), note(102, 6, 60)});
    CHECK(moveByTicks(same, 0, 2, idx) == Result::Overlap);
  }
  // 4b. Two-tick steps pass a neighbour: the same note stays the target each step.
  {
    Buffer b = phrase({note(96, 6, 67), note(120, 6, 60)});
    uint16_t idx = 0;
    for (int step = 0; step < 16; ++step) {
      const uint16_t before = b.events[idx].startTick;
      CHECK(moveByTicks(b, idx, 2, idx) == Result::Changed);
      CHECK(b.events[idx].note == 67);
      CHECK(b.events[idx].startTick == before + 2);
    }
    CHECK(b.events[idx].startTick == 128);
    for (int step = 0; step < 16; ++step) {
      CHECK(moveByTicks(b, idx, -2, idx) == Result::Changed);
      CHECK(b.events[idx].note == 67);
    }
    CHECK(b.events[idx].startTick == 96);
  }
  // 4c. A full cell (kMaxChordVoices notes on one tick) refuses another voice.
  {
    Buffer full{};
    full.lengthTicks = PhraseRuntime::kTicksPerBar;
    for (uint16_t i = 0; i < 16; ++i) addNoteAt(full, 100, 6, uint8_t(40 + i));
    addNoteAt(full, 90, 6, 90);
    uint16_t idx = 0;
    int moving = -1;
    for (uint16_t i = 0; i < full.count; ++i) if (full.events[i].note == 90) moving = i;
    CHECK(moving >= 0);
    CHECK(moveByTicks(full, uint16_t(moving), 10, idx) == Result::ChordFull);
  }
  // 5. Same-pitch overlap is refused; a different pitch may overlap (chord).
  {
    Buffer b = phrase({note(100, 12, 60), note(110, 12, 60)});  // same pitch, 110 starts inside
    uint16_t idx = 0;
    CHECK(moveByTicks(b, 0, 1, idx) == Result::Overlap);
    Buffer c = phrase({note(100, 12, 60), note(111, 12, 64)});  // different pitch
    CHECK(moveByTicks(c, 0, 2, idx) == Result::Changed);  // 102..114 overlaps 111 (other pitch)
  }
  // 6. Chord: moving one chord voice leaves the other voices unchanged.
  {
    Buffer b = phrase({note(96, 24, 60), note(96, 24, 64), note(96, 24, 67)});
    uint16_t idx = 0;
    CHECK(moveByTicks(b, 1, 1, idx) == Result::Changed);
    // The other voices keep their start; the moved voice is re-sorted after them.
    CHECK(b.events[0].startTick == 96 && b.events[1].startTick == 96);
    CHECK(idx == 2 && b.events[idx].note == 64 && b.events[idx].startTick == 97);
  }
  // 7. Length by ticks: +1, -1 (one tick is 16 subticks), +24; TooShort; AtEnd; overlap.
  {
    Buffer b = phrase({note(100, 12, 60)});
    uint16_t idx = 0;
    CHECK(lengthByTicks(b, 0, 1, idx) == Result::Changed && b.events[0].durationSubticks == 13 * kSub);
    CHECK(lengthByTicks(b, 0, -1, idx) == Result::Changed && b.events[0].durationSubticks == 12 * kSub);
    CHECK(lengthByTicks(b, 0, 24, idx) == Result::Changed && b.events[0].durationSubticks == 36 * kSub);
    CHECK(lengthByTicks(b, 0, -36, idx) == Result::TooShort);
    CHECK(b.events[0].startTick == 100);
    Buffer e = phrase({note(370, 8, 60)});  // ends at 378
    CHECK(lengthByTicks(e, 0, 5, idx) == Result::Changed);  // ends at 383
    CHECK(lengthByTicks(e, 0, 2, idx) == Result::AtEnd);    // would end at 385
    Buffer o = phrase({note(100, 12, 60), note(120, 6, 60)});
    CHECK(lengthByTicks(o, 0, 9, idx) == Result::Overlap);
  }
  // 8. Snap to the nearest 1/16 grid line (24 ticks), ties go later.
  {
    Buffer b = phrase({note(37, 6, 60)});
    uint16_t idx = 0;
    CHECK(snapToGrid(b, 0, idx) == Result::Changed && b.events[0].startTick == 48);
    Buffer c = phrase({note(35, 6, 60)});
    CHECK(snapToGrid(c, 0, idx) == Result::Changed && c.events[0].startTick == 24);
    Buffer d = phrase({note(48, 6, 60)});
    CHECK(snapToGrid(d, 0, idx) == Result::NoChange);
  }
  if (failures) { std::fprintf(stderr, "%d failures\n", failures); return 1; }
  std::puts("local melody phrase timing PASS");
  return 0;
}
