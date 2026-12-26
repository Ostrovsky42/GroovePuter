// P3 TAKE writes the stab against the occupied steps of the bass, including ties.
#include "arduino_compat.h"
#include "src/generation/idiom/genre_idiom.h"

#include <cassert>
#include <cstdio>
#include <cstring>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GenreIdiom;
namespace cells = genre_lab::cells;

void checkReplies(int recipe) {
  Request r{};
  r.generativeMode = 10;
  r.recipe = recipe;
  r.realizationDepth = 2;
  r.phraseBars = 4;
  r.barOrdinal = 0;
  r.hasKeptBass = r.kickFromKept = true;
  r.keptBassMask = 0x3f27;  // held bass covers the stab on step 8 (zero-based)
  r.keptKickMask = 0x1111;
  r.press = 5;
  IdeaPlan plan{};
  SynthPattern a{}, b{};
  a.steps[2].note = 37;
  const auto saved = a;
  auto render = [&] {
    writeOstinato(r, plan, a, b);
    assert(!std::memcmp(&a, &saved, sizeof a));
    return cells::onsetMask(b);
  };

  // A four-bar Melody B can also have a retained kit and bass.
  assert(render() == 0x8000);
  r.takeReply = true;
  // The same figure visits an anticipation, an offbeat and a sparse return.
  assert(render() == 0x8080);
  assert(b.steps[8].note < 0);
  const auto opening = b;
  r.barOrdinal = 2;
  assert(render() == 0x8080);
  assert(!std::memcmp(&b, &opening, sizeof b));
  r.barOrdinal = 0;
  r.press += 11;
  assert(render() == 0x8000);
  r.press += 11;
  assert(render() == 0x8040);
  assert(b.steps[7].note < 0);  // a pickup lasts one step even with room to ring
  r.press = 5;

  r.keptKickMask |= 0x0080;
  assert(render() == 0x8000);
  r.keptKickMask = 0x1111;
  r.keptBassMask = 0xffff;
  assert(!render());
  r.keptBassMask = 0x3f27;
  plan.protectedLeadSilence[0] = 0x00ff;
  assert(render() == 0x8000);
  plan.protectedLeadSilence[0] = 0xffff;
  assert(!render());
  plan.protectedLeadSilence[0] = 0;
  r.barFunction = GroovePuterRhythm::BarFunction::Break;
  assert(render() == 0x8000);
  r.barFunction = GroovePuterRhythm::BarFunction::Statement;
  r.draftReroll = true;
  assert(render() == 0x8000);
  r.draftReroll = false;
  r.barOrdinal = 3;
  const auto close = render();
  r.press += 11;
  assert(render() == close);
  r.press = 5;
  r.barOrdinal = 0;
  for (int bars : {1, 2, 8}) {
    r.phraseBars = bars;
    assert(render() == 0x8000);
  }
  r.phraseBars = 4;
  r.barOrdinal = kNoBarOrdinal;
  assert(render() == 0x8000);
  r.barOrdinal = 0;
  r.liveliness = 2;
  assert(render() == 0x8000);
  r.liveliness = 1;

  // The restored attack reads its own chord and cannot tie into the bass.
  StepChords chords{};
  chords.valid = true;
  for (int step = 0; step < 16; ++step) {
    Request chord{};
    chord.rootPitchClass = step < 8 ? 5 : 0;
    chords.steps[step] = cells::tonicChord(chord);
  }
  r.chords = &chords;
  assert(render() == 0x8080);
  assert(b.steps[7].note % 12 == chords.steps[7].thirdPc);
  assert(b.steps[8].note < 0);
  assert(b.steps[15].note % 12 == chords.steps[15].seventhPc);
}
}  // namespace

int main() {
  checkReplies(0);
  checkReplies(23);
  std::puts("Techno P3 TAKE: pickup, rest, return, protected bass and harmony passed");
}
