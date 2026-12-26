#include "arduino_compat.h"
#include "src/generation/idiom/genre_idiom.h"
#include "hook_checks.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <set>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GenreIdiom;
namespace cells = GenreIdiom::genre_lab::cells;
using house_test::developsCall;
using house_test::isM2Lift;
using house_test::validLead;

// Exercise the piano figure explicitly, independently of the order of G.
void checkM2Figure() {
  Request r{};
  r.generativeMode = 9;
  r.scale = GroovePuterRhythm::kScaleMajor;
  r.phraseBars = 4;
  const GrooveIdea piano{0, 0, 0, 0};
  const auto play = [&](int bar, int depth) {
    auto request = r;
    request.barOrdinal = bar;
    request.realizationDepth = depth;
    const auto part = grooveBar(piano, bar, 4, depth, r.liveliness);
    SynthPattern lead{};
    groove_detail::writeHook(request, piano, part, part.answer, 0, 0, lead);
    assert(validLead(request, lead, part.bass));
    return lead;
  };
  const auto p2 = play(0, 1);
  const auto lift = play(0, 2);
  const auto reprise = play(2, 2);
  assert(!memcmp(&lift, &reprise, sizeof lift));
  assert(lift.steps[1].note == 67 && lift.steps[7].note == 72 && lift.steps[11].note == 71);
  assert(lift.steps[1].velocity == 86 && lift.steps[7].velocity == 80 && lift.steps[11].velocity == 72);
  assert(developsCall(p2, lift) && isM2Lift(p2, lift, r.recipe));

  const auto bass = grooveBar(piano, 0, 4, 2, r.liveliness).bass;
  auto dip = lift;
  dip.steps[7].note = 64;
  assert(validLead(r, dip, bass) && developsCall(p2, dip));
  assert(!isM2Lift(p2, dip, r.recipe));

  auto outsideChord = lift;
  outsideChord.steps[7].note = 65;  // F is in the scale, outside Cmaj7.
  assert(!validLead(r, outsideChord, bass));
  assert(!validLead(r, SynthPattern{}, bass));  // mandatory reply

  auto sameRhythm = p2;
  sameRhythm.steps[1].velocity = 100;
  assert(!developsCall(p2, sameRhythm));
  sameRhythm.steps[1].note = 64;
  assert(validLead(r, sameRhythm, grooveBar(piano, 0, 4, 1, r.liveliness).bass));
  assert(developsCall(p2, sameRhythm));

  auto held = lift;
  held.steps[2] = held.steps[1];
  held.steps[2].slide = true;
  assert(cells::onsetMask(held) == cells::onsetMask(lift));
  assert(validLead(r, held, bass));
  assert(developsCall(lift, held));
  assert(!validLead(r, held, bass, 1u << 2));

  auto tied = lift;
  tied.steps[2].note = -2;
  assert(validLead(r, tied, bass));
  assert(!validLead(r, tied, bass, 1u << 2));
  assert(developsCall(lift, tied));
  assert(!developsCall(held, tied));  // two encodings of the same grid duration
  tied.steps[2] = SynthStep{};
  tied.steps[3].note = -2;
  assert(!developsCall(lift, tied));  // a TIE cannot carry a note across a rest
}

SynthPattern phraseBar(Request r, int bar, int depth, uint16_t silence = 0) {
  r.realizationDepth = depth;
  r.barOrdinal = bar;
  r.phraseBars = 4;
  IdeaPlan plan{};
  plan.protectedLeadSilence[bar] = silence;
  SynthPattern bass{}, lead{};
  writePairedGroove(r, depth, bass, lead, &plan);
  assert(validLead(r, lead, r.hasKeptBass ? r.keptBassMask : cells::onsetMask(bass), silence));
  return lead;
}

// Advance by the complete bass/answer/ending/accent cycle. Different
// contours must be possible on the very same accompaniment and harmony.
void checkAlternateCalls(int recipe) {
  Request r{};
  r.generativeMode = 9;
  r.recipe = recipe;
  r.scale = GroovePuterRhythm::kScaleMajor;
  r.phraseBars = 4;
  r.barOrdinal = 0;
  SynthPattern reference[2]{};
  bool arch = false, dip = false, walk = false;
  std::set<int> intervals;
  for (r.press = 0; r.press < 52 * 13; r.press += 52) {
    for (uint8_t depth : {1, 2}) {
      r.realizationDepth = depth;
      SynthPattern bass{}, lead{};
      writePairedGroove(r, depth, bass, lead, nullptr);
      if (!r.press) reference[depth - 1] = bass;
      assert(!memcmp(&bass, &reference[depth - 1], sizeof bass));
      assert(validLead(r, lead, cells::onsetMask(bass)));
      const auto reprise = phraseBar(r, 2, depth);
      assert(!memcmp(&lead, &reprise, sizeof lead));
      const unsigned mask = cells::onsetMask(lead);
      assert(__builtin_popcount(mask) == depth + 1);
      const int first = lead.steps[__builtin_ctz(mask)].note;
      const int last = lead.steps[31 - __builtin_clz(mask)].note;
      if (depth == 1) {
        intervals.insert(last - first);
        continue;
      }
      const int middle = lead.steps[__builtin_ctz(mask & (mask - 1))].note;
      arch |= middle > first && middle > last;
      dip |= middle < first && middle < last;
      walk |= (middle - first) * (last - middle) > 0 &&
              std::abs(middle - first) <= 5 && std::abs(last - middle) <= 5;
    }
  }
  assert(arch && dip && walk);
  assert(intervals.size() >= 3 && *intervals.begin() < 0 && *intervals.rbegin() > 0);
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
    unsigned m2Replies = 0, openEnds = 0;
    for (r.press = 0; r.press < 26; ++r.press) {
      auto p2 = phraseBar(r, 0, 1);
      auto p3 = phraseBar(r, 0, 2);
      const auto returned = phraseBar(r, 2, 2);
      assert(developsCall(p2, p3));
      const auto a = cells::onsetMask(p2), b = cells::onsetMask(p3);
      const int call = p2.steps[__builtin_ctz(a)].note;
      calls.insert(call);
      // The old lift, contrary reply and exact return must remain reachable
      // together. Other replies may be short or use another contour.
      const auto reply = phraseBar(r, 1, 2);
      const auto notes = cells::onsetMask(reply);
      if (isM2Lift(p2, p3, recipe) && !memcmp(&p3, &returned, sizeof p3) &&
          __builtin_popcount(notes) >= 2) {
        const int tail = p3.steps[31 - __builtin_clz(b)].note;
        const int start = reply.steps[__builtin_ctz(notes)].note;
        const int finish = reply.steps[31 - __builtin_clz(notes)].note;
        m2Replies += (finish - start) * (tail - call) < 0;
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
    assert(calls.size() >= 2 && m2Replies && openEnds > 0 && openEnds < 26);
  }

  // A new chord can lie between the call and its lift. Each projected note
  // belongs to its own chord, even on a one-note chord or after a kept bass.
  auto next = r;
  next.rootPitchClass = (key + 7) % 12;
  for (int i = 8; i < 16; ++i) chords.steps[i] = cells::tonicChord(next);
  for (int recipe : {0, 22}) for (r.press = 0; r.press < 13; ++r.press) {
    r.recipe = recipe;
    const auto generated = phraseBar(r, 0, 2);
    const auto notes = cells::onsetMask(generated);
    assert((notes & 0xffu) && (notes & 0xff00u));
    const auto pair = phraseBar(r, 0, 1);
    const int first = __builtin_ctz(notes);
    assert(pair.steps[first].note == generated.steps[first].note);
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
  checkM2Figure();
  checkAlternateCalls(0);
  checkAlternateCalls(22);
  for (int key = 0; key < 12; ++key)
    for (int scale : {GroovePuterRhythm::kScaleMajor, GroovePuterRhythm::kScaleMinor})
      checkHooks(key, scale);
  std::puts("House hooks: 24 keys, contrary calls, compact lifts, reprise, cadence and rests passed");
}
