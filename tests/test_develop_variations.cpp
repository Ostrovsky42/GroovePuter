#include <cassert>
#include <cstdio>
#include <cstring>
#include "src/phrase/melody_bar_vary.h"

namespace {
using namespace MelodyBarVary;
using namespace GroovePuterRhythm;
constexpr uint16_t bar = PhraseRuntime::kTicksPerBar;
constexpr uint16_t sub = PhraseRuntime::kSubticksPerTick;

void add(Buffer& b, uint16_t tick, uint8_t pitch, uint16_t ticks = 12) {
  b.events[b.count++] = {tick, static_cast<uint16_t>(ticks * sub), pitch,
                         87, 83, PhraseRuntime::kEventAccent, 2, 31};
}

void same(const Buffer& got, const Buffer& want) {
  assert(std::memcmp(&got, &want, sizeof(Buffer)) == 0);
}

void testShift() {
  // An unordered chord, microtiming and both neighbours survive the move.
  Buffer b;
  b.lengthTicks = bar * 3;
  add(b, bar + 49, 60, 20);
  add(b, bar - 24, 52, 36);
  add(b, bar + 49, 64);
  add(b, bar + 24, 55);
  add(b, bar * 2, 71);
  add(b, bar * 2 - 24, 62, 30);
  Buffer want = b;
  want.events[0].startTick -= 24;
  want.events[2].startTick -= 24;
  // +24 cannot move into a held note; +49 cannot then cross +24.
  same(varyBar(b, 1, ShiftEarlier, 0, kScaleMajor), b);
  b.events[3].durationSubticks = sub;
  want.events[3].durationSubticks = sub;
  same(varyBar(b, 1, ShiftEarlier, 0, kScaleMajor), want);
  want = b;
  for (int i : {0, 2, 3}) want.events[i].startTick += 24;
  same(varyBar(b, 1, ShiftLater, 0, kScaleMajor), want);
  for (int i : {0, 2, 3}) want.events[i].startTick += 24;
  same(varyBar(b, 1, ShiftLaterTwo, 0, kScaleMajor), want);
  same(varyBar(want, 1, ShiftEarlierTwo, 0, kScaleMajor), b);
  same(varyBar(b, 1, ShiftEarlierTwo, 0, kScaleMajor), b);

  Buffer beat;
  add(beat, 0, 50);
  add(beat, 48, 55);
  add(beat, 312, 57, 25);
  add(beat, 360, 59, 24);
  want = beat;
  want.events[1].startTick += 24;
  same(varyBar(beat, 0, ShiftLater, 0, kScaleMajor, true), want);
  want.events[0].startTick += 24;
  same(varyBar(beat, 0, ShiftLater, 0, kScaleMajor), want);
  want = beat;
  want.events[1].startTick += 48;
  same(varyBar(beat, 0, ShiftLaterTwo, 0, kScaleMajor, true), want);
  // The longest member pins a whole chord, even one subtick over the edge.
  Buffer chord;
  add(chord, 336, 48, 10);
  add(chord, 336, 55, 24);
  chord.events[1].durationSubticks++;
  same(varyBar(chord, 0, ShiftLater, 0, kScaleMajor), chord);

  Buffer tied;
  tied.lengthTicks = 3 * bar;
  add(tied, bar - 12, 60, 24);
  add(tied, bar + 24, 60);
  add(tied, 2 * bar - 24, 64, 36);
  const Buffer sync = varyBar(tied, 1, Syncopate, 0, kScaleMajor);
  assert(sync.events[1].startTick >= bar + 12);
  assert(sync.events[2].startTick == 2 * bar - 24);
  assert(sync.events[2].durationSubticks == 36 * sub);
  Buffer one;
  add(one, 0, 60);
  same(varyBar(one, 0, Syncopate, 0, kScaleMinor, true), one);
}

void testReverse() {
  Buffer b;
  b.lengthTicks = 2 * bar;
  add(b, 97, 64);
  add(b, bar, 72);
  add(b, 13, 62);
  add(b, 13, 69);
  add(b, 97, 71);
  Buffer want = b;
  std::swap(want.events[0].note, want.events[2].note);
  std::swap(want.events[3].note, want.events[4].note);
  same(varyBar(b, 0, Retrograde, 2, kScaleMajor), want);
  --b.count;
  same(varyBar(b, 0, Retrograde, 2, kScaleMajor), b);

  Buffer clash;
  add(clash, 0, 60, 48);
  add(clash, 24, 62);
  add(clash, 72, 62);
  same(varyBar(clash, 0, Retrograde, 0, kScaleMajor), clash);
}

void testArticulation() {
  Buffer b;
  b.lengthTicks = 2 * bar;
  add(b, 12, 50, 32);
  add(b, 12, 57, 8);
  add(b, 96, 52, 12);
  add(b, bar - 6, 55, 12);
  add(b, bar + 48, 50);
  Buffer want = b;
  want.events[0].durationSubticks = 12 * sub;
  want.events[1].durationSubticks = 4 * sub;
  want.events[2].durationSubticks = 6 * sub;
  same(varyBar(b, 0, Staccato, 0, kScaleMajor), want);
  want = b;
  want.events[0].durationSubticks = want.events[1].durationSubticks = 84 * sub;
  want.events[2].durationSubticks = (bar - 6 - 96) * sub;
  same(varyBar(b, 0, Legato, 0, kScaleMajor), want);
  b.events[2].durationSubticks = 1;
  assert(varyBar(b, 0, Staccato, 0, kScaleMajor).events[2].durationSubticks == 1);
  assert(varyBar(b, 1, Legato, 0, kScaleMajor).events[4].durationSubticks == (bar - 48) * sub);
}

void testCapacity() {
  Buffer b;
  b.lengthTicks = 8 * bar;
  for (unsigned i = 0; i < PhraseRuntime::kMaxSynthEvents; ++i)
    add(b, 7 * bar + 2 * i, 48 + i % 16, 2);
  const Buffer moved = varyBar(b, 7, ShiftLater, 0, kScaleMinor);
  for (unsigned i = 0; i < b.count; ++i)
    assert(moved.events[i].startTick == b.events[i].startTick + 24);
  same(varyBar(moved, 7, ShiftEarlier, 0, kScaleMinor), b);
  same(varyBar(b, 8, ShiftEarlier, 0, kScaleMinor), b);
  ++b.count;
  same(varyBar(b, 7, ShiftEarlier, 0, kScaleMinor), b);
  assert(!barHasEvents(b, 7));
}
}  // namespace

int main() {
  testShift();
  testReverse();
  testArticulation();
  testCapacity();
  std::puts("DEVELOP timing, chords, articulation and capacity PASS");
}
