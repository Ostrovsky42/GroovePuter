#include "arduino_compat.h"
#include "src/generation/idiom/lead_register.h"
#include <cassert>
#include <cstring>

SerialMock Serial;
SDMock SD;

int main() {
  using namespace GenreIdiom::lead_register;
  SynthPattern line{};
  line.steps[3].note = 70;
  line.steps[3].accent = true;
  line.steps[4].note = 70;
  line.steps[4].slide = true;
  line.steps[5].note = -2;
  line.steps[13].note = 72; // the old internal voice would descend by ten
  const auto original = line;
  assert(fit(line, 53));
  assert(line.steps[13].note - line.steps[3].note == 2);
  for (int s = 0; s < 16; ++s) {
    auto note = line.steps[s];
    if (note.note >= 0) {
      assert(note.note <= 71 && note.note >= 53);
      assert(note.note % 12 == original.steps[s].note % 12);
      note.note = original.steps[s].note;
    }
    assert(!std::memcmp(&note, &original.steps[s], sizeof note));
  }
  assert(!fit(line, 53));
  assert(line.steps[3].note == line.steps[4].note);
  assert(edges(line).first == line.steps[3].note && edges(line).last == line.steps[13].note);

  // A closing answer may move down to lead into a kept low opening.
  SynthPattern ending{};
  ending.steps[8].note = 67;
  ending.steps[14].note = 70;
  assert(fit(ending, 48, 60, 52));
  assert(std::abs(ending.steps[14].note - 52) <= 12);
  assert(ending.steps[14].note - ending.steps[8].note == 3);
  // Moving the same answer must not create a new octave jump on entry.
  ending.steps[8].note = 67;
  ending.steps[14].note = 70;
  assert(!fit(ending, 48, 71, 52));
  SynthPattern empty{};
  assert(!fit(empty, 53, 71, 48));
  assert(edges(empty).first < 0 && edges(empty).last < 0);
  // A wide motif cannot be squeezed into the corridor without changing
  // its intended intervals. Leave it intact rather than clipping its top.
  SynthPattern wide{};
  wide.steps[0].note = 54;
  wide.steps[7].note = 78;
  assert(!fit(wide, 53));
  assert(wide.steps[7].note - wide.steps[0].note == 24);

  // Moving the entire line would put the first note below the floor.
  // Resolve only the independent last attack, including its tied tail.
  for (int pitch : {67, 72}) {
    SynthPattern close{};
    close.steps[0].note = 48;
    close.steps[3].note = 57;
    close.steps[7].note = 60;
    close.steps[13].note = close.steps[14].note = pitch;
    close.steps[14].slide = true;
    const auto before = close;
    assert(fit(close, 48, 50, 51) == LowerEnd);
    assert(close.steps[0].note == 48 && close.steps[3].note == 57 && close.steps[7].note == 60);
    assert(close.steps[13].note == pitch - 12 && close.steps[14].note == pitch - 12);
    assert(close.steps[14].slide && lastAttack(close) == 13);
    close = before;
    close.steps[13].slide = true;
    assert(!fit(close, 48, 50, 51));
  }

  // A silent fourth bar makes bar 1 the actual next attack of the loop.
  Edges loop[4] = {{65, 69}, {67, 67}, {}, {}};
  SynthPattern pickup{};
  pickup.steps[4].note = 70;
  pickup.steps[13].note = 72;
  assert(fitBetween(pickup, 53, loop, 2) == Lower);
  assert(pickup.steps[4].note == 58 && pickup.steps[13].note == 60);
  // Dropping an Electro figure a whole octave would worsen the entry.
  SynthPattern returnBar{};
  returnBar.steps[1].note = returnBar.steps[9].note = 65;
  returnBar.steps[5].note = 74;
  loop[1] = {68, 68};
  assert(!fitBetween(returnBar, 48, loop, 2));
  assert(returnBar.steps[1].note == 65);
}
