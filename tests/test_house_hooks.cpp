#include "arduino_compat.h"
#include "src/generation/idiom/genre_idiom.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <set>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GenreIdiom;
namespace cells = GenreIdiom::genre_lab::cells;

SynthPattern phraseBar(Request r, int bar, int depth, uint16_t silence = 0) {
  r.realizationDepth = depth;
  r.barOrdinal = bar;
  r.phraseBars = 4;
  IdeaPlan plan{};
  plan.protectedLeadSilence[bar] = silence;
  SynthPattern bass{}, lead{};
  writePairedGroove(r, depth, bass, lead, &plan);
  assert(!(cells::onsetMask(bass) & cells::onsetMask(lead)));
  for (uint8_t s = 0; s < 16; ++s) {
    const int pitch = lead.steps[s].note;
    if (pitch < 0) continue;
    assert(!(silence & (1u << s)));
    assert(pitch >= 60 && pitch <= 79);
    assert(r.chords->steps[s].chordPcs & (1u << (pitch % 12)));
  }
  return lead;
}

void checkHooks(int key, int scale) {
  Request r{};
  r.generativeMode = 9;
  r.rootPitchClass = key;
  r.scale = scale;
  StepChords chords{};
  chords.valid = true;
  r.chords = &chords;
  for (auto& chord : chords.steps) chord = cells::tonicChord(r);
  for (int recipe : {0, 22}) {
    r.recipe = recipe;
    std::set<int> calls;
    unsigned replies = 0, openEnds = 0;
    for (r.press = 0; r.press < 26; ++r.press) {
      auto p2 = phraseBar(r, 0, 1);
      auto p3 = phraseBar(r, 0, 2);
      const auto returned = phraseBar(r, 2, 2);
      assert(!memcmp(&p3, &returned, sizeof p3));
      const auto a = cells::onsetMask(p2), b = cells::onsetMask(p3);
      assert(__builtin_popcount(a) == 2 && __builtin_popcount(b) == 3);
      const int call = p2.steps[__builtin_ctz(a)].note;
      const int tail = p2.steps[31 - __builtin_clz(a)].note;
      const int peak = p3.steps[__builtin_ctz(b & (b-1))].note;
      assert(call == p3.steps[__builtin_ctz(b)].note);
      assert(tail == p3.steps[31 - __builtin_clz(b)].note);
      assert(recipe == 0 ? call < tail : call > tail);
      assert(peak > call && peak > tail && peak - call <= 9 && peak - tail <= 9);
      calls.insert(call);
      // The second bar mirrors the opening interval where the plan allows
      // two or more notes. A deliberately short answer need not grow.
      const auto reply = phraseBar(r, 1, 2);
      const auto notes = cells::onsetMask(reply);
      if (__builtin_popcount(notes) >= 2) {
        const int start = reply.steps[__builtin_ctz(notes)].note;
        const int finish = reply.steps[31 - __builtin_clz(notes)].note;
        assert((finish - start) * (tail - call) < 0);
        ++replies;
      }
      const auto end = phraseBar(r, 3, 2);
      const auto close = cells::onsetMask(end);
      assert(close && !(close & 0x8000u));
      assert(end.steps[31 - __builtin_clz(close)].note % 12 == key);
      auto take = r;
      take.kickFromKept = take.draftReroll = true;
      take.keptKickMask = 0x1111;
      const auto alt = phraseBar(take, 3, 2);
      const auto altNotes = cells::onsetMask(alt);
      assert(altNotes);
      const auto last = 31 - __builtin_clz(altNotes);
      const auto pc = alt.steps[last].note % 12;
      assert(pc == key || pc == chords.steps[last].fifthPc);
      openEnds += pc != key;
      assert(!cells::onsetMask(phraseBar(r, 2, 2, 0xffff)));
    }
    assert(calls.size() >= 2 && replies >= 13 && openEnds > 0 && openEnds < 26);
  }

  // A new chord can lie between the call and its lift. Each projected note
  // belongs to its own chord, even on a one-note chord or after a kept bass.
  auto next = r;
  next.rootPitchClass = (key + 7) % 12;
  for (int i = 8; i < 16; ++i) chords.steps[i] = cells::tonicChord(next);
  for (int recipe : {0, 22}) for (r.press = 0; r.press < 13; ++r.press) {
    r.recipe = recipe;
    const auto generated = phraseBar(r, 0, 2);
    assert(__builtin_popcount(cells::onsetMask(generated)) == 3);
    auto kept = r;
    kept.hasKeptBass = true;
    kept.keptBassMask = 0x0102;
    const auto reply = phraseBar(kept, 0, 2, 0x5000);
    assert(!(cells::onsetMask(reply) & kept.keptBassMask));
  }
  for (auto& chord : chords.steps) chord.chordPcs = 1u << chord.rootPc;
  phraseBar(r, 0, 2);
}
} // namespace

int main() {
  for (int key = 0; key < 12; ++key)
    for (int scale : {GroovePuterRhythm::kScaleMajor, GroovePuterRhythm::kScaleMinor})
      checkHooks(key, scale);
  std::puts("House hooks: 24 keys, contrary calls, compact lifts, reprise, cadence and rests passed");
}
